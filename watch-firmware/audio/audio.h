#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
void audio_init(void);                 /* ES8311 + amfi, ilk kullanımda lazy açılır */
void audio_alarm(bool on);             /* "Yüksek Alarm": ikili yüksek ton, kapatılana dek */
void audio_double_beep(void);          /* ACK onayı: çift bip */
void audio_beep(int hz, int ms);
bool audio_muted(void);
/* mikrofon (PTT / FSK) */
bool mic_open(int rate_hz);
int  mic_read(int16_t *pcm, int samples, int timeout_ms);   /* okunan örnek sayısı */
void mic_close(void);
/* ham PCM çal (mono int16); bloklar. FSK TX için 44100 Hz */
bool audio_play_pcm(const int16_t *pcm, size_t n, int rate_hz);
