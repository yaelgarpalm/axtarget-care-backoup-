/*
 * Audio: micrófono I2S1 y tonos por el PCM5101 (I2S0).
 * Pines verificados en el ejemplo oficial de Waveshare.
 */
#include "axt_audio.h"

#include <math.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define MIC_WS 2
#define MIC_SCK 15
#define MIC_SD 39

#define SPK_BCK 48
#define SPK_LRCK 38
#define SPK_DIN 47
#define SPK_RATE 22050

static const char *TAG = "axt_audio";

static i2s_chan_handle_t s_rx;
static i2s_chan_handle_t s_tx;
static SemaphoreHandle_t s_rx_mutex;
static SemaphoreHandle_t s_tx_mutex;
static QueueHandle_t s_tone_queue;
static TaskHandle_t s_tone_task;
static volatile bool s_stop;
static volatile uint8_t s_volume = 70;
static bool s_ready;

static esp_err_t init_mic(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 6;
    chan_cfg.dma_frame_num = 240;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, NULL, &s_rx), TAG, "mic canal");

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AXT_AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = MIC_SCK,
            .ws = MIC_WS,
            .dout = I2S_GPIO_UNUSED,
            .din = MIC_SD,
            .invert_flags = {false, false, false},
        },
    };
    cfg.slot_cfg.slot_mask = I2S_STD_SLOT_RIGHT;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_rx, &cfg), TAG, "mic modo");
    return i2s_channel_enable(s_rx);
}

static esp_err_t init_speaker(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, &s_tx, NULL), TAG, "spk canal");

    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SPK_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = SPK_BCK,
            .ws = SPK_LRCK,
            .dout = SPK_DIN,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {false, false, false},
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &cfg), TAG, "spk modo");
    return i2s_channel_enable(s_tx);
}

/* Tabla de un periodo de seno (64 muestras) para no calcular sen() en tiempo real. */
static int16_t sine_lut[64];
static void build_lut(void)
{
    for (int i = 0; i < 64; i++) {
        sine_lut[i] = (int16_t)lrintf(sinf(2.0f * (float)M_PI * (float)i / 64.0f) * 32000.0f);
    }
}

static void play_block(uint16_t freq_hz, uint16_t ms)
{
    const size_t total = (size_t)SPK_RATE * ms / 1000;
    int16_t buf[256];
    uint32_t phase = 0;
    const uint32_t step = (uint32_t)(((uint64_t)freq_hz << 32) / SPK_RATE);
    const int32_t amp = (int32_t)(s_volume > 100 ? 100 : s_volume) * 327;

    size_t done = 0;
    while (done < total && !s_stop) {
        size_t n = total - done;
        if (n > sizeof(buf) / sizeof(buf[0])) n = sizeof(buf) / sizeof(buf[0]);
        for (size_t i = 0; i < n; i++) {
            buf[i] = (int16_t)((int32_t)sine_lut[(phase >> 26) & 63] * amp / 32768);
            phase += step;
        }
        size_t written = 0;
        if (xSemaphoreTake(s_tx_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            i2s_channel_write(s_tx, buf, n * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
            xSemaphoreGive(s_tx_mutex);
        }
        done += n;
    }
}

static void silence(uint16_t ms)
{
    int16_t zero[128] = {0};
    const size_t total = (size_t)SPK_RATE * ms / 1000;
    size_t done = 0;
    while (done < total && !s_stop) {
        size_t n = total - done;
        if (n > 128) n = 128;
        size_t written = 0;
        if (xSemaphoreTake(s_tx_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            i2s_channel_write(s_tx, zero, n * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
            xSemaphoreGive(s_tx_mutex);
        }
        done += n;
    }
}

static void tone_task(void *arg)
{
    (void)arg;
    axt_tone_t tone;
    while (true) {
        if (xQueueReceive(s_tone_queue, &tone, portMAX_DELAY) != pdTRUE) continue;
        s_stop = false;
        uint32_t played = 0;
        while (!s_stop && (tone.repeats == 0xFFFF || played < tone.repeats)) {
            play_block(tone.freq_hz, tone.on_ms);
            if (s_stop) break;
            silence(tone.off_ms);
            played++;
        }
    }
}

esp_err_t axt_audio_init(void)
{
    if (s_ready) return ESP_OK;
    s_rx_mutex = xSemaphoreCreateMutex();
    s_tx_mutex = xSemaphoreCreateMutex();
    s_tone_queue = xQueueCreate(4, sizeof(axt_tone_t));
    if (!s_rx_mutex || !s_tx_mutex || !s_tone_queue) return ESP_ERR_NO_MEM;

    build_lut();
    esp_err_t err = init_mic();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "micrófono no disponible: %s", esp_err_to_name(err));
    }
    err = init_speaker();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "altavoz no disponible: %s", esp_err_to_name(err));
    }
    BaseType_t ok = xTaskCreatePinnedToCore(tone_task, "axt_tone", 3072, NULL, 4, &s_tone_task, 0);
    if (ok != pdPASS) return ESP_ERR_NO_MEM;
    s_ready = true;
    ESP_LOGI(TAG, "audio listo (mic I2S1 16 kHz, altavoz I2S0 %d Hz)", SPK_RATE);
    return ESP_OK;
}

size_t axt_audio_read(int16_t *dst, size_t frames, uint32_t timeout_ms)
{
    if (!s_ready || dst == NULL || frames == 0) return 0;
    static int32_t raw[512];
    size_t total = 0;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);

    while (total < frames) {
        size_t n = frames - total;
        if (n > sizeof(raw) / sizeof(raw[0])) n = sizeof(raw) / sizeof(raw[0]);
        size_t bytes = 0;
        esp_err_t err = ESP_FAIL;
        if (xSemaphoreTake(s_rx_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            TickType_t wait = deadline - xTaskGetTickCount();
            if ((int32_t)wait < 0) wait = 0;
            err = i2s_channel_read(s_rx, raw, n * sizeof(int32_t), &bytes, wait);
            xSemaphoreGive(s_rx_mutex);
        }
        if (err != ESP_OK) break;
        size_t got = bytes / sizeof(int32_t);
        for (size_t i = 0; i < got; i++) {
            /* El ejemplo oficial de Waveshare desplaza 14 bits y toma 16. */
            dst[total + i] = (int16_t)(raw[i] >> 14);
        }
        total += got;
        if (got < n) break;
    }
    return total;
}

esp_err_t axt_audio_play(const axt_tone_t *tone)
{
    if (!s_ready || tone == NULL) return ESP_ERR_INVALID_STATE;
    xQueueReset(s_tone_queue);
    s_stop = true;
    vTaskDelay(pdMS_TO_TICKS(5));
    if (xQueueSend(s_tone_queue, tone, pdMS_TO_TICKS(50)) != pdTRUE) return ESP_ERR_TIMEOUT;
    s_stop = false;
    return ESP_OK;
}

void axt_audio_stop(void)
{
    s_stop = true;
    if (s_tone_queue) xQueueReset(s_tone_queue);
}

void axt_audio_set_volume(uint8_t percent)
{
    s_volume = percent > 100 ? 100 : percent;
}

void axt_audio_confirm(void)
{
    const axt_tone_t t = {.freq_hz = 1320, .on_ms = 60, .off_ms = 40, .repeats = 2};
    axt_audio_play(&t);
}

void axt_audio_alert(void)
{
    const axt_tone_t t = {.freq_hz = 880, .on_ms = 180, .off_ms = 420, .repeats = 0xFFFF};
    axt_audio_play(&t);
}
