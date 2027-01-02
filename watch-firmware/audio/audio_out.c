#include "audio.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_state.h"
#include "board_config.h"
#include "driver/gpio.h"

static const char *TAG = "audio";
static esp_codec_dev_handle_t s_spk, s_mic;
static volatile bool s_alarm;
static bool s_mic_open, s_spk_open; static int s_spk_rate;
static SemaphoreHandle_t s_lock;

static void lock(void) { if (!s_lock) s_lock = xSemaphoreCreateRecursiveMutex(); xSemaphoreTakeRecursive(s_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGiveRecursive(s_lock); }

void audio_init(void)
{
    lock();
    if (!s_spk || !s_mic) {
        gpio_set_direction(BOARD_PIN_CODEC_EN, GPIO_MODE_OUTPUT);
        gpio_set_level(BOARD_PIN_CODEC_EN, 1);
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    if (!s_spk) s_spk = bsp_audio_codec_speaker_init();
    if (!s_mic) s_mic = bsp_audio_codec_microphone_init();
    unlock();
}
bool audio_muted(void) { return g_set.mute; }

static bool spk_open(int rate)
{
    audio_init(); if (!s_spk) return false;
    if (s_spk_open && s_spk_rate == rate) return true;
    if (s_spk_open) { esp_codec_dev_close(s_spk); s_spk_open = false; }
    esp_codec_dev_sample_info_t fs = { .sample_rate = rate, .channel = 1, .bits_per_sample = 16 };
    if (esp_codec_dev_open(s_spk, &fs) != ESP_CODEC_DEV_OK) return false;
    esp_codec_dev_set_out_vol(s_spk, 90);
    s_spk_open = true; s_spk_rate = rate; return true;
}
static void spk_close(void) { if (s_spk_open) { esp_codec_dev_close(s_spk); s_spk_open = false; gpio_set_level(BOARD_PIN_PA_CTRL, 0); } }

bool audio_play_pcm(const int16_t *pcm, size_t n, int rate)
{
    lock(); bool ok = spk_open(rate);
    if (ok) { size_t off = 0; while (off < n) { size_t c = n - off > 2048 ? 2048 : n - off; esp_codec_dev_write(s_spk, (void *)(pcm + off), c * 2); off += c; } }
    spk_close(); unlock(); return ok;
}

static void tone_buf(int16_t *b, int n, int hz, int rate, float a) { for (int i = 0; i < n; i++) b[i] = (int16_t)(a * 32767 * sinf(2 * (float)M_PI * hz * i / rate)); }

void audio_beep(int hz, int ms)
{
    int rate = 16000, n = rate * ms / 1000; int16_t *b = malloc(n * 2); if (!b) return;
    tone_buf(b, n, hz, rate, 0.6f);
    for (int i = 0; i < 64 && i < n; i++) { b[i] = b[i] * i / 64; b[n - 1 - i] = b[n - 1 - i] * i / 64; }
    audio_play_pcm(b, n, rate); free(b);
}
void audio_double_beep(void) { if (g_set.mute) return; audio_beep(1800, 90); vTaskDelay(pdMS_TO_TICKS(70)); audio_beep(2400, 110); }

static void alarm_task(void *a)
{
    (void)a;
    while (s_alarm) { audio_beep(2600, 180); vTaskDelay(pdMS_TO_TICKS(60)); audio_beep(1900, 180); vTaskDelay(pdMS_TO_TICKS(350)); }
    vTaskDelete(NULL);
}
/* Alarm sessizde de çalar (deprem/kritik uyarı) */
void audio_alarm(bool on)
{
    if (on && !s_alarm) { s_alarm = true; xTaskCreate(alarm_task, "alarm", 4096, NULL, 4, NULL); }
    else if (!on) s_alarm = false;
}

bool mic_open(int rate)
{
    lock(); audio_init(); if (!s_mic) { unlock(); return false; }
    if (s_mic_open) { esp_codec_dev_close(s_mic); s_mic_open = false; }
    esp_codec_dev_sample_info_t fs = { .sample_rate = rate, .channel = 1, .bits_per_sample = 16 };
    bool ok = esp_codec_dev_open(s_mic, &fs) == ESP_CODEC_DEV_OK;
    if (ok) { esp_codec_dev_set_in_gain(s_mic, 30.0f); s_mic_open = true; }
    unlock(); return ok;
}
int mic_read(int16_t *pcm, int samples, int timeout_ms)
{
    (void)timeout_ms; if (!s_mic_open) { vTaskDelay(pdMS_TO_TICKS(20)); return 0; }
    return esp_codec_dev_read(s_mic, pcm, samples * 2) == ESP_CODEC_DEV_OK ? samples : 0;
}
void mic_close(void) { lock(); if (s_mic_open) { esp_codec_dev_close(s_mic); s_mic_open = false; } unlock(); }
