/* Bas-konus: mikrofon 16 kHz -> IMA-ADPCM -> BLE PTT_* ; STT telefonda, sonuc REPLY ile gelir. */
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "ble_link.h"
#include "ui_apps.h"
#include "watch_data.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ptt";
static volatile bool s_run, s_cancel;
static char s_stat[40] = "BASILI TUT";
static char s_mode[8], s_wa[20], s_tgt[28];
static int s_cid = -1;
static TaskHandle_t s_task;

static const int8_t IDX_T[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };
static const int16_t STEP_T[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
typedef struct { int pred, idx; } adpcm_t;
static uint8_t enc(adpcm_t *s, int16_t smp)
{
    int step = STEP_T[s->idx], diff = smp - s->pred, code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    int d = step >> 3;
    if (diff >= step) { code |= 4; diff -= step; d += step; }
    step >>= 1; if (diff >= step) { code |= 2; diff -= step; d += step; }
    step >>= 1; if (diff >= step) { code |= 1; d += step; }
    s->pred += (code & 8) ? -d : d; if (s->pred > 32767) s->pred = 32767; if (s->pred < -32768) s->pred = -32768;
    s->idx += IDX_T[code]; if (s->idx < 0) s->idx = 0; if (s->idx > 88) s->idx = 88;
    return (uint8_t)code;
}

static void ptt_task(void *a)
{
    (void)a;
    if (!mic_open(16000)) { snprintf(s_stat, sizeof s_stat, "MIKROFON YOK"); s_run = false; s_task = NULL; vTaskDelete(NULL); return; }
    char js[160]; snprintf(js, sizeof js, "{\"mode\":\"%s\",\"wa\":\"%s\",\"target\":\"%s\"}", s_mode, s_wa, s_tgt);
    ble_link_send(0x0C, (uint8_t *)js, strlen(js));
    snprintf(s_stat, sizeof s_stat, "KAYDEDILIYOR...");
    int16_t pcm[512]; uint8_t blk[4 + 256]; adpcm_t st = { 0, 0 }; int n = 0, t0 = 0;
    while (s_run) {
        if (mic_read(pcm, 512, 100) <= 0) continue;
        if (n == 0) { blk[0] = st.pred & 0xFF; blk[1] = (st.pred >> 8) & 0xFF; blk[2] = st.idx; blk[3] = 0; }
        for (int i = 0; i + 1 < 512; i += 2) { uint8_t lo = enc(&st, pcm[i]), hi = enc(&st, pcm[i + 1]); blk[4 + n++] = lo | (hi << 4); }
        if (n >= 256) { ble_link_send(0x0D, blk, 260); n = 0; }
        if (++t0 > 16000 / 512 * 30) break;         /* en fazla 30 sn */
    }
    if (n > 0) { memset(blk + 4 + n, 0, 256 - n); ble_link_send(0x0D, blk, 260); }
    mic_close();
    char e[48]; snprintf(e, sizeof e, "{\"cancel\":%s}", s_cancel ? "true" : "false");
    ble_link_send(0x0E, (uint8_t *)e, strlen(e));
    snprintf(s_stat, sizeof s_stat, s_cancel ? "IPTAL" : "ISLENIYOR...");
    s_run = false; s_task = NULL; vTaskDelete(NULL);
}

void ptt_start(const char *mode, const char *wa_id, const char *target)
{
    if (s_run || !ble_link_connected()) { if (!ble_link_connected()) snprintf(s_stat, sizeof s_stat, "TELEFON YOK"); return; }
    snprintf(s_mode, sizeof s_mode, "%s", mode ? mode : "note"); snprintf(s_wa, sizeof s_wa, "%s", wa_id ? wa_id : ""); snprintf(s_tgt, sizeof s_tgt, "%s", target ? target : "");
    s_cancel = false; s_run = true;
    xTaskCreate(ptt_task, "ptt", 6144, NULL, 5, &s_task);
}
void ptt_stop(bool cancel) { s_cancel = cancel; s_run = false; }
const char *ptt_status(void) { return s_stat; }

/* telefon REPLY: STT metni (mode=cmd icin saat anahtar kelime esler) */
void ptt_handle_text(const char *mode, const char *text)
{
    if (!text) return;
    if (mode && !strcmp(mode, "cmd")) {
        char t[64]; size_t k = 0; for (; text[k] && k < 63; k++) t[k] = (text[k] >= 'A' && text[k] <= 'Z') ? text[k] + 32 : text[k]; t[k] = 0;
        if (strstr(t, "yaral")) app_send_quick("", 16);
        else if (strstr(t, "anla")) app_send_quick("", 0);
        else if (strstr(t, "iyiyim")) app_send_quick("", 2);
        snprintf(s_stat, sizeof s_stat, "KOMUT ALGILANDI");
    } else snprintf(s_stat, sizeof s_stat, "GONDERILDI");
}
