/*
 * AxTarget Care · ESP32-S3-Touch-LCD-1.46
 *
 * Orquestación:
 *   núcleo 0 · LVGL (tarea del driver) y servidor HTTPS
 *   núcleo 1 · sensores, detección de caídas y voz
 *
 * La detección de caídas nunca depende del audio ni de la red: se ejecuta en
 * el bucle principal con prioridad alta y solo publica eventos.
 */
#include <stdio.h>
#include <string.h>

#include "axt_audio.h"
#include "axt_ble.h"
#include "axt_ble_proto.h"
#include "axt_board.h"
#include "axt_display.h"
#include "axt_events.h"
#include "axt_falldet.h"
#include "axt_max30102.h"
#include "axt_net.h"
#include "axt_qmi8658.h"
#include "axt_storage.h"
#include "axt_touch.h"
#include "axt_ui.h"
#include "axt_voice.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define FW_VERSION_MAJOR 1
#define FW_VERSION_MINOR 0
#define FW_VERSION_PATCH 0

static const char *TAG = "axt_app";

static axt_fall_detector_t s_fall;
static volatile bool s_monitoring = true;
static volatile bool s_alert_active;
static uint8_t s_battery;
static uint8_t s_alert_kind;   /* AXT_EVT_FALL o AXT_EVT_VOICE_HELP */
static uint32_t s_alert_event_id;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static uint8_t state_flags(void)
{
    uint8_t f = 0;
    const axt_max_state_t *m = axt_max_state();
    axt_voice_status_t v;
    axt_voice_get_status(&v);
    if (s_monitoring) f |= AXT_STATUS_MONITORING;
    if (axt_settings()->fall_enabled) f |= AXT_STATUS_FALL_ENABLED;
    if (axt_settings()->voice_enabled) f |= AXT_STATUS_VOICE_ENABLED;
    if (m && m->ok) f |= AXT_STATUS_MAX_OK;
    if (axt_qmi_present()) f |= AXT_STATUS_IMU_OK;
    if (axt_ble_secured()) f |= AXT_STATUS_SECURED;
    if (v.model_loaded && !v.demo_model) f |= AXT_STATUS_MODEL_LOADED;
    return f;
}

static void publish_event_ble(const axt_event_t *ev)
{
    axt_event_packet_t p = {
        .type = ev->type,
        .flags = ev->acked ? 1 : 0,
        .id = ev->id,
        .epoch_s = (uint32_t)ev->epoch_s,
        .confidence = ev->confidence,
        .peak_mg = ev->peak_mg,
        .rotation_deg = ev->rotation_deg,
    };
    axt_ble_notify_event(&p);
}

static void push_event(axt_event_type_t type, uint16_t confidence, uint16_t peak, uint8_t rot)
{
    const uint32_t id = axt_events_push(type, confidence, peak, rot);
    axt_event_t ev;
    if (axt_events_get_by_id(id, &ev)) publish_event_ble(&ev);
}

static void alert_cancel(void)
{
    if (!s_alert_active) return;
    s_alert_active = false;
    axt_audio_stop();
    axt_ui_hide_alert();
    push_event(AXT_EVT_FALL_CANCELLED, 1000, 0, 0);
    ESP_LOGI(TAG, "alerta cancelada por el usuario");
}

static void alert_send(void)
{
    if (!s_alert_active) return;
    s_alert_active = false;
    axt_audio_stop();
    axt_ui_hide_alert();
    ESP_LOGW(TAG, "alerta enviada (evento %lu)", (unsigned long)s_alert_event_id);
}

static void start_alert(uint8_t kind, uint16_t confidence, uint16_t peak, uint8_t rot)
{
    s_alert_kind = kind;
    s_alert_active = true;
    s_alert_event_id = axt_events_push((axt_event_type_t)kind, confidence, peak, rot);
    axt_event_t ev;
    if (axt_events_get_by_id(s_alert_event_id, &ev)) publish_event_ble(&ev);

    axt_audio_alert();
    axt_ui_show_alert();
    ESP_LOGW(TAG, "alerta iniciada: tipo %u, confianza %u", kind, confidence);
}

/* ---------- Llamadas de BLE ---------- */

static void ble_command(uint8_t cmd)
{
    switch (cmd) {
    case AXT_CMD_START_MONITORING:
        s_monitoring = true;
        axt_voice_set_enabled(axt_settings()->voice_enabled);
        break;
    case AXT_CMD_STOP_MONITORING:
        s_monitoring = false;
        axt_voice_set_enabled(false);
        break;
    case AXT_CMD_CANCEL_ALERT:
        alert_cancel();
        break;
    case AXT_CMD_CLEAR_EVENTS:
        axt_events_clear();
        break;
    case AXT_CMD_CALIBRATE_IMU:
        axt_qmi_calibrate(200);
        break;
    default:
        ESP_LOGW(TAG, "comando desconocido 0x%02X", cmd);
        break;
    }
}

static void ble_config(const axt_config_packet_t *cfg)
{
    axt_settings_t *st = axt_settings();
    st->brightness = cfg->brightness > 100 ? 100 : cfg->brightness;
    st->volume = cfg->volume > 100 ? 100 : cfg->volume;
    st->voice_enabled = (cfg->flags & 0x01) != 0;
    st->fall_enabled = (cfg->flags & 0x02) != 0;
    st->voice_threshold = cfg->voice_threshold;
    st->tz_offset_min = cfg->tz_offset_min;
    axt_settings_save();

    axt_backlight_set(st->brightness);
    axt_audio_set_volume(st->volume);
    axt_voice_set_threshold(st->voice_threshold);
    axt_voice_set_enabled(st->voice_enabled);
    axt_ui_set_settings(st);
}

static void ble_time(int64_t epoch_s) { axt_time_set(epoch_s); }

static void ble_net(const char *ssid, const char *password)
{
    axt_net_set_credentials(ssid, password);
    axt_net_publish_ble_info();
}

static void ble_ack(uint32_t event_id) { axt_events_ack(event_id); }

/* ---------- Llamadas de la interfaz ---------- */

static void ui_help_request(void)
{
    push_event(AXT_EVT_MANUAL_HELP, 1000, 0, 0);
    axt_audio_confirm();
    ESP_LOGI(TAG, "solicitud de ayuda manual");
}

static void ui_alert_cancel(void) { alert_cancel(); }
static void ui_alert_send(void) { alert_send(); }

static void ui_fall_toggle(bool enabled)
{
    axt_settings()->fall_enabled = enabled;
    axt_settings_save();
    axt_fall_reset(&s_fall);
}

static void ui_voice_toggle(bool enabled)
{
    axt_settings()->voice_enabled = enabled;
    axt_settings_save();
    axt_voice_set_enabled(enabled);
}

static void ui_voice_threshold(uint8_t percent)
{
    axt_settings()->voice_threshold = percent;
    axt_settings_save();
    axt_voice_set_threshold(percent);
}

static void ui_brightness(uint8_t percent)
{
    axt_settings()->brightness = percent;
    axt_settings_save();
}

static void ui_volume(uint8_t percent)
{
    axt_settings()->volume = percent;
    axt_settings_save();
    axt_audio_set_volume(percent);
}

static void ui_tz(int16_t minutes)
{
    axt_settings()->tz_offset_min = minutes;
    axt_settings_save();
}

static void ui_calibrate(void)
{
    ESP_LOGI(TAG, "calibrando giroscopio");
    axt_qmi_calibrate(200);
    axt_audio_confirm();
}

/* ---------- Voz ---------- */

static void voice_event(axt_voice_class_t cls, uint16_t confidence)
{
    if (cls != AXT_VOICE_HELP) return;
    if (s_alert_active) return;
    start_alert(AXT_EVT_VOICE_HELP, confidence, 0, 0);
}

/* ---------- Bucle principal ---------- */

static void fill_ui_state(axt_ui_state_t *st)
{
    const axt_max_state_t *m = axt_max_state();
    axt_voice_status_t v;
    axt_voice_get_status(&v);

    memset(st, 0, sizeof(*st));
    st->epoch_s = axt_time_now();
    st->bpm = (int)m->bpm;
    st->spo2 = (int)m->spo2;
    st->quality = m->quality;
    st->finger = m->finger;
    st->sensor_ok = m->ok;
    st->battery = s_battery;
    st->ble = axt_ble_connected();
    st->wifi = axt_net_connected();
    st->monitoring = s_monitoring && axt_settings()->fall_enabled;
    st->fall_enabled = axt_settings()->fall_enabled;
    st->voice_enabled = axt_settings()->voice_enabled;
    st->voice_cls = v.cls;
    st->voice_conf = v.confidence;
    st->fall_count = axt_settings()->fall_count;
    snprintf(st->net_ip, sizeof(st->net_ip), "%s", axt_net_ip());
    snprintf(st->fingerprint, sizeof(st->fingerprint), "%.19s", axt_net_fingerprint());
}

static void publish_status(void)
{
    if (!axt_ble_connected()) return;
    axt_status_packet_t st = {
        .version_major = FW_VERSION_MAJOR,
        .version_minor = FW_VERSION_MINOR,
        .version_patch = FW_VERSION_PATCH,
        .flags = state_flags(),
        .battery_percent = s_battery,
        .battery_mv = (uint16_t)(axt_battery_voltage() * 1000.0f),
        .device_state = (uint8_t)(s_alert_active ? (s_alert_kind == AXT_EVT_FALL ? AXT_STATE_FALL_ALERT
                                                                               : AXT_STATE_HELP_ALERT)
                                                 : (s_monitoring ? AXT_STATE_MONITORING : AXT_STATE_IDLE)),
        .quality = axt_max_state()->quality,
        .uptime_s = now_ms() / 1000,
        .fall_count = axt_settings()->fall_count,
    };
    axt_ble_notify_status(&st);
}

static void publish_vitals(void)
{
    if (!axt_ble_connected()) return;
    const axt_max_state_t *m = axt_max_state();
    axt_vitals_packet_t v = {
        .bpm = (uint16_t)(m->bpm > 0 ? m->bpm : 0),
        .spo2 = (uint8_t)(m->spo2 > 0 ? m->spo2 : 0),
        .quality = m->quality,
        .flags = (uint8_t)((m->finger ? AXT_VITALS_FINGER : 0) | (m->valid ? AXT_VITALS_VALID : 0)),
        .epoch_s = (uint32_t)axt_time_now(),
    };
    axt_ble_notify_vitals(&v);
}

static void app_task(void *arg)
{
    (void)arg;
    uint32_t last_sensor = 0, last_ui = 0, last_status = 0, last_vitals = 0, last_batt = 0;
    axt_ui_state_t ui_state;

    ESP_LOGI(TAG, "tareas iniciadas");

    while (true) {
        const uint32_t t = now_ms();

        /* Sensores biométricos cada 40 ms. */
        if (t - last_sensor >= 40) {
            last_sensor = t;
            axt_max_poll(t);
        }

        /* Acelerómetro a 50 Hz: ruta crítica, sin esperas. */
        if (axt_settings()->fall_enabled && s_monitoring) {
            axt_imu_sample_t sample;
            if (axt_qmi_read(&sample) == ESP_OK) {
                const axt_fall_result_t r = axt_fall_process_gyro(
                    &s_fall, sample.ax_mg, sample.ay_mg, sample.az_mg, sample.gx_dps, sample.gy_dps,
                    sample.gz_dps, t);
                if (r == AXT_FALL_CAIDA) {
                    axt_settings()->fall_count++;
                    axt_settings_save();
                    axt_ble_set_fall_count(axt_settings()->fall_count);
                    int32_t peak = axt_fall_peak_mg(&s_fall);
                    if (peak > 65535) peak = 65535;
                    const uint8_t rot = (uint8_t)axt_fall_rotation_deg(&s_fall);
                    if (!s_alert_active) start_alert(AXT_EVT_FALL, 1000, (uint16_t)peak, rot);
                }
            }
        }

        /* Batería cada 5 s. */
        if (t - last_batt >= 5000) {
            last_batt = t;
            s_battery = axt_battery_percent();
        }

        if (t - last_status >= 1000) {
            last_status = t;
            publish_status();
        }
        if (t - last_vitals >= 2000) {
            last_vitals = t;
            publish_vitals();
        }

        if (t - last_ui >= 500) {
            last_ui = t;
            fill_ui_state(&ui_state);
            axt_ui_update(&ui_state);
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "AxTarget Care %d.%d.%d · ESP32-S3-Touch-LCD-1.46", FW_VERSION_MAJOR,
             FW_VERSION_MINOR, FW_VERSION_PATCH);

    ESP_ERROR_CHECK(axt_board_init());
    ESP_ERROR_CHECK(axt_storage_init());
    ESP_ERROR_CHECK(axt_events_init());
    ESP_ERROR_CHECK(axt_battery_init());

    int64_t rtc = 0;
    if (axt_rtc_init() == ESP_OK && axt_rtc_read(&rtc) == ESP_OK && rtc > 1700000000) {
        axt_time_set(rtc);
        ESP_LOGI(TAG, "hora del RTC: %lld", (long long)rtc);
    }

    ESP_ERROR_CHECK(axt_touch_init());
    ESP_ERROR_CHECK(axt_display_init());
    axt_backlight_set(axt_settings()->brightness);
    axt_audio_set_volume(axt_settings()->volume);

    if (axt_max_init() != ESP_OK) {
        ESP_LOGW(TAG, "MAX30102 no inicializado; se reintentará en el bucle");
    }
    if (axt_qmi_init() == ESP_OK) {
        axt_qmi_calibrate(150);
    } else {
        ESP_LOGW(TAG, "QMI8658 no responde; la detección de caídas queda inactiva");
    }
    axt_fall_init(&s_fall, NULL);

    if (axt_audio_init() != ESP_OK) ESP_LOGW(TAG, "audio no disponible");
    if (axt_voice_init(voice_event) == ESP_OK) {
        axt_voice_set_threshold(axt_settings()->voice_threshold);
        axt_voice_start();
        axt_voice_set_enabled(axt_settings()->voice_enabled);
    }

    static const axt_ble_callbacks_t ble_cb = {
        .on_command = ble_command,
        .on_ack = ble_ack,
        .on_config = ble_config,
        .on_time = ble_time,
        .on_net_credentials = ble_net,
    };
    ESP_ERROR_CHECK(axt_ble_init(&ble_cb));
    axt_ble_set_fall_count(axt_settings()->fall_count);

    static const axt_ui_callbacks_t ui_cb = {
        .on_help_request = ui_help_request,
        .on_alert_cancel = ui_alert_cancel,
        .on_alert_send_now = ui_alert_send,
        .on_fall_toggle = ui_fall_toggle,
        .on_voice_toggle = ui_voice_toggle,
        .on_voice_threshold = ui_voice_threshold,
        .on_brightness = ui_brightness,
        .on_volume = ui_volume,
        .on_tz_offset = ui_tz,
        .on_calibrate = ui_calibrate,
    };
    ESP_ERROR_CHECK(axt_ui_init(&ui_cb));
    axt_ui_set_settings(axt_settings());

    if (axt_net_init() != ESP_OK) {
        ESP_LOGW(TAG, "red no disponible; el dispositivo sigue funcionando sin conexión");
    }
    axt_net_publish_ble_info();

    xTaskCreatePinnedToCore(app_task, "axt_app", 8192, NULL, 6, NULL, 1);

    /* El RTC sigue corriendo aunque el resto del sistema duerma. */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        axt_rtc_write(axt_time_now());
    }
}
