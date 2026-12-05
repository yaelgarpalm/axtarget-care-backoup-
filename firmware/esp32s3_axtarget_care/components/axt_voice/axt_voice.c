/*
 * Detector de voz.
 *
 * Tarea propia en el núcleo 1 (el núcleo 0 queda para LVGL y la red), lee el
 * micrófono en bloques de 0,2 s y analiza ventanas de 1,024 s con 50 % de
 * solape. Nunca bloquea a la detección de caídas ni a la interfaz.
 */
#include "axt_voice.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "axt_audio.h"
#include "axt_mfcc.h"
#include "axt_model.h"
#include "axt_vote.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define VOICE_CLASS_NOISE 0
#define VOICE_CLASS_SPEECH 1
#define VOICE_CLASS_HELP 2

#define CHUNK 3200                 /* 0,2 s */
#define WINDOW AXT_MFCC_WINDOW     /* 16384 muestras */
#define HELP_COOLDOWN_MS 8000
#define MIN_RMS 220                /* umbral absoluto de voz */
#define DEFAULT_THRESHOLD 75       /* % */

static const char *TAG = "axt_voice";

extern const uint8_t axt_voice_demo_model[];
extern const size_t axt_voice_demo_model_len;

static int16_t s_buf[WINDOW]; /* muestras ordenadas de más antigua a más reciente */
static size_t s_fill;
static axt_model_t s_model;
static bool s_model_loaded;
static bool s_demo;
static axt_vote_t s_vote;
static volatile bool s_enabled;
static volatile bool s_running;
static volatile uint8_t s_threshold = DEFAULT_THRESHOLD;
static uint16_t s_noise_floor = 120;
static uint32_t s_last_help_ms;
static uint32_t s_help_events;
static uint32_t s_windows;
static axt_voice_status_t s_status;
static SemaphoreHandle_t s_status_mutex;
static axt_voice_cb_t s_callback;
static TaskHandle_t s_task;
static uint8_t *s_file_buffer;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static esp_err_t load_model_file(void)
{
    FILE *f = fopen("/spiffs/voice_model.bin", "rb");
    if (f == NULL) return ESP_ERR_NOT_FOUND;
    if (s_file_buffer == NULL) {
        s_file_buffer = malloc(16384);
        if (s_file_buffer == NULL) {
            fclose(f);
            return ESP_ERR_NO_MEM;
        }
    }
    size_t n = fread(s_file_buffer, 1, 16384, f);
    fclose(f);
    axt_model_t parsed;
    if (!axt_model_parse(s_file_buffer, n, &parsed)) {
        ESP_LOGE(TAG, "voice_model.bin inválido (%u bytes)", (unsigned)n);
        return ESP_ERR_INVALID_SIZE;
    }
    if (parsed.n_in != AXT_MFCC_FEATURES || parsed.n_out != 3) {
        ESP_LOGE(TAG, "dimensiones incompatibles: %u entradas, %u salidas", parsed.n_in, parsed.n_out);
        return ESP_ERR_INVALID_SIZE;
    }
    s_model = parsed;
    s_model_loaded = true;
    s_demo = false;
    ESP_LOGI(TAG, "modelo cargado de SPIFFS (%u bytes)", (unsigned)n);
    return ESP_OK;
}

esp_err_t axt_voice_reload_model(void)
{
    esp_err_t err = load_model_file();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "sin modelo en SPIFFS; se usa el de demostración");
        if (!axt_model_parse(axt_voice_demo_model, axt_voice_demo_model_len, &s_model)) {
            s_model_loaded = false;
            return ESP_ERR_INVALID_SIZE;
        }
        s_model_loaded = true;
        s_demo = true;
    }
    return ESP_OK;
}

esp_err_t axt_voice_init(axt_voice_cb_t callback)
{
    s_callback = callback;
    s_status_mutex = xSemaphoreCreateMutex();
    if (s_status_mutex == NULL) return ESP_ERR_NO_MEM;
    axt_vote_reset(&s_vote);
    esp_err_t err = axt_voice_reload_model();
    if (s_demo) {
        ESP_LOGW(TAG, "modelo de DEMOSTRACIÓN activo: no validado con voces reales");
    }
    s_status.model_loaded = s_model_loaded;
    s_status.demo_model = s_demo;
    return err;
}

static void analyze_window(void)
{
    float features[AXT_MFCC_FEATURES];
    axt_mfcc_features(s_buf, features);

    /* Energía de la ventana para el VAD. */
    uint64_t acc = 0;
    for (size_t i = 0; i < WINDOW; i += 4) {
        int32_t v = s_buf[i];
        acc += (uint32_t)(v * v);
    }
    const uint16_t rms = (uint16_t)sqrtf((float)acc / (float)(WINDOW / 4));

    if (rms < s_noise_floor) {
        s_noise_floor = (uint16_t)((s_noise_floor * 15 + rms) / 16);
    }
    const uint16_t speech_level = (uint16_t)(s_noise_floor * 2 + 60);
    const bool speech = rms > MIN_RMS && rms > speech_level;

    uint8_t cls = AXT_VOICE_NOISE;
    uint16_t conf = 0;

    if (s_model_loaded && speech) {
        float probs[8] = {0};
        if (axt_model_forward(&s_model, features, probs)) {
            int best = 0;
            for (int i = 1; i < s_model.n_out; i++) {
                if (probs[i] > probs[best]) best = i;
            }
            conf = (uint16_t)(probs[best] * 1000.0f);
            const uint16_t threshold = (uint16_t)(s_threshold * 10);
            if (best == VOICE_CLASS_HELP) {
                if (conf >= threshold) {
                    const uint32_t t = now_ms();
                    if (axt_vote_push(&s_vote, VOICE_CLASS_HELP, conf, VOICE_CLASS_HELP, threshold)) {
                        if (s_last_help_ms == 0 || (t - s_last_help_ms) > HELP_COOLDOWN_MS) {
                            s_last_help_ms = t;
                            s_help_events++;
                            cls = AXT_VOICE_HELP;
                            ESP_LOGI(TAG, "solicitud de ayuda detectada (confianza %u%%)", conf / 10);
                            if (s_callback) s_callback(AXT_VOICE_HELP, conf);
                        }
                    }
                } else {
                    cls = AXT_VOICE_UNKNOWN;
                }
            } else if (best == VOICE_CLASS_SPEECH) {
                cls = AXT_VOICE_SPEECH;
            } else {
                cls = AXT_VOICE_NOISE;
            }
        }
    } else if (speech) {
        /* Sin modelo: solo se informa actividad de voz, nunca se alerta. */
        cls = AXT_VOICE_SPEECH;
    }

    s_windows++;
    if (xSemaphoreTake(s_status_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        s_status.cls = cls;
        s_status.confidence = conf;
        s_status.rms = rms;
        s_status.windows = s_windows;
        s_status.help_events = s_help_events;
        s_status.model_loaded = s_model_loaded;
        s_status.demo_model = s_demo;
        xSemaphoreGive(s_status_mutex);
    }
}

static void voice_task(void *arg)
{
    (void)arg;
    static int16_t chunk[CHUNK];
    ESP_LOGI(TAG, "tarea de voz iniciada (umbral %u%%)", s_threshold);

    while (true) {
        size_t got = axt_audio_read(chunk, CHUNK, 500);
        if (got == 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        /* Si el bloque no cabe, se descartan las muestras más antiguas. */
        if (s_fill + got > WINDOW) {
            const size_t drop = s_fill + got - WINDOW;
            memmove(s_buf, s_buf + drop, (s_fill - drop) * sizeof(int16_t));
            s_fill -= drop;
        }
        memcpy(s_buf + s_fill, chunk, got * sizeof(int16_t));
        s_fill += got;

        if (s_enabled && s_fill == WINDOW) {
            analyze_window();
            /* Solape del 50 %: la mitad más reciente pasa a ser el inicio. */
            memmove(s_buf, s_buf + WINDOW / 2, (WINDOW / 2) * sizeof(int16_t));
            s_fill = WINDOW / 2;
        }
    }
}

esp_err_t axt_voice_start(void)
{
    if (s_running) return ESP_OK;
    if (s_task != NULL) {
        s_running = true;
        return ESP_OK;
    }
    BaseType_t ok = xTaskCreatePinnedToCore(voice_task, "axt_voice", 8192, NULL, 5, &s_task, 1);
    if (ok != pdPASS) return ESP_ERR_NO_MEM;
    s_running = true;
    return ESP_OK;
}

void axt_voice_set_enabled(bool enabled)
{
    s_enabled = enabled;
    if (!enabled) {
        axt_vote_reset(&s_vote);
        if (s_status_mutex && xSemaphoreTake(s_status_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
            s_status.cls = AXT_VOICE_NONE;
            s_status.confidence = 0;
            xSemaphoreGive(s_status_mutex);
        }
    }
}

bool axt_voice_enabled(void) { return s_enabled; }

void axt_voice_set_threshold(uint8_t percent)
{
    s_threshold = percent < 50 ? 50 : (percent > 95 ? 95 : percent);
}

uint8_t axt_voice_threshold(void) { return s_threshold; }

void axt_voice_get_status(axt_voice_status_t *out)
{
    if (out == NULL) return;
    if (s_status_mutex && xSemaphoreTake(s_status_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        *out = s_status;
        xSemaphoreGive(s_status_mutex);
    } else {
        *out = s_status;
    }
}

const char *axt_voice_class_name(uint8_t cls)
{
    switch (cls) {
    case AXT_VOICE_NOISE: return "ruido";
    case AXT_VOICE_SPEECH: return "voz";
    case AXT_VOICE_HELP: return "ayuda";
    case AXT_VOICE_UNKNOWN: return "no reconocido";
    default: return "sin datos";
    }
}
