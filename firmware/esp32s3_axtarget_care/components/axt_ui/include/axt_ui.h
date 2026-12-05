/*
 * Interfaz LVGL de AxTarget Care (412×412, pantalla redonda).
 *
 * Seis pantallas: principal, salud, protección, solicitar ayuda, alerta de
 * caída y configuración. Usa los colores y la tipografía de la app Android
 * (AxTargetDesign.kt) y el logotipo de docs/assets/axtarget-care.svg.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AXT_SCREEN_HOME = 0,
    AXT_SCREEN_HEALTH,
    AXT_SCREEN_PROTECTION,
    AXT_SCREEN_HELP,
    AXT_SCREEN_ALERT,
    AXT_SCREEN_SETTINGS,
} axt_screen_t;

typedef struct {
    int64_t epoch_s;
    int bpm;
    int spo2;
    uint8_t quality;
    bool finger;
    bool sensor_ok;
    uint8_t battery;
    bool ble;
    bool wifi;
    bool monitoring;
    bool fall_enabled;
    bool voice_enabled;
    uint8_t voice_cls;
    uint16_t voice_conf;
    uint32_t fall_count;
    char net_ip[16];
    char fingerprint[20];   /* primeros 19 caracteres de la huella */
} axt_ui_state_t;

typedef struct {
    void (*on_help_request)(void);
    void (*on_alert_cancel)(void);
    void (*on_alert_send_now)(void);
    void (*on_fall_toggle)(bool enabled);
    void (*on_voice_toggle)(bool enabled);
    void (*on_voice_threshold)(uint8_t percent);
    void (*on_brightness)(uint8_t percent);
    void (*on_volume)(uint8_t percent);
    void (*on_tz_offset)(int16_t minutes);
    void (*on_calibrate)(void);
} axt_ui_callbacks_t;

esp_err_t axt_ui_init(const axt_ui_callbacks_t *callbacks);
void axt_ui_update(const axt_ui_state_t *state);
void axt_ui_show_screen(axt_screen_t screen);

void axt_ui_show_alert(void);
void axt_ui_hide_alert(void);
bool axt_ui_alert_visible(void);
/** Segundos restantes de la cuenta regresiva (0 si no hay alerta). */
uint32_t axt_ui_countdown(void);
void axt_ui_set_settings(const void *settings);

#ifdef __cplusplus
}
#endif
