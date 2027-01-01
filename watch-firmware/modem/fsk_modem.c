#include "fsk_modem.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rs32_20.h"
#include "audio.h"
#include "app_state.h"
#include "power_mgr.h"
#include "watch_data.h"
#include "crc16.h"
#ifdef BF_USE_MINIZ
#include "miniz.h"          /* Yazilimsal tinfl (ESP32-S3 ROM'da rom/miniz.h yok) */
#endif

static const char *TAG = "fsk";
#define FS 44100

typedef struct {
    int nt, sps, pre_samples, sync_n, bits, step, minmatch;
    int fine_max, fine_step;
    float freq[4], amp[4], thr, minpow, min_inband;
    const uint8_t *sync, *d2s, *s2d;
    int magic_xor;
} mode_cfg_t;

static const uint8_t SYNC4[16] = { 0,3,0,3,1,2,3,0,2,1,3,3,0,2,0,1 };
static const uint8_t SYNC2[20] = { 1,1,0,1,0,0,1,1,1,0,0,0,1,0,1,1,0,1,0,0 };
static const uint8_t GRAY[4] = { 0,1,3,2 };
static const uint8_t ID2[2] = { 0,1 };
static const mode_cfg_t M[2] = {
    { 4, 378, 17640, 16, 2,  63,  7, 30,  6, {  950, 1300, 1650, 2000 }, { .75f, .75f, .75f*1.18f, .75f*1.18f },  8.5f, 1.0e5f, 0.00f, SYNC4, GRAY, GRAY, 0xA5 },
    { 2, 735, 22050, 20, 1, 147, 16, 75, 15, { 1080, 1800,    0,    0 }, { .72f, .72f*1.18f, 0, 0 },             14.5f, 1.5e5f, 0.14f, SYNC2, ID2,  ID2,  0x5A },
};

static fsk_mode_t s_mode = FSK_4;
static char s_status[48] = "hazir";
static volatile bool s_tx_busy;

fsk_mode_t fsk_mode(void) { return s_mode; }
void fsk_set_mode(fsk_mode_t m) { s_mode = (m == FSK_2) ? FSK_2 : FSK_4; }
const char *fsk_status(void) { return s_status; }

/* ---------------- paket serilestirme (PacketCodec.kt, sikistirmasiz) ---------------- */
typedef struct { uint8_t b[160]; int n; } buf_t;
static void pb(buf_t *o, uint8_t v) { if (o->n < (int)sizeof o->b) o->b[o->n++] = v; }
static void pvar(buf_t *o, uint64_t v) { while (v & ~0x7FULL) { pb(o, (uint8_t)((v & 0x7F) | 0x80)); v >>= 7; } pb(o, (uint8_t)v); }
static void pstr(buf_t *o, const char *s) { size_t l = strlen(s); pvar(o, l); for (size_t i = 0; i < l; i++) pb(o, (uint8_t)s[i]); }

static void pkt_begin(buf_t *o, int type)
{
    o->n = 0; pb(o, 0x00);                                 /* flags: sikistirmasiz */
    pb(o, (uint8_t)((1 << 4) | type));
    pstr(o, g_wd.cfg.callsign[0] ? g_wd.cfg.callsign : "SAAT");
    pvar(o, (uint64_t)wd_now_ms());
}
static void pkt_end(buf_t *o)
{
    uint16_t c = crc16_ccitt_false(o->b, o->n);
    pb(o, c >> 8); pb(o, c & 0xFF);                        /* buyuk-endian */
}

/* ---------------- RS cerceveleme + modulasyon ---------------- */
static int fec_stream(const uint8_t *pl, int len, int magic_xor, uint8_t *out)
{
    uint8_t d[RS_DATA] = { 0 };
    d[0] = len >> 8; d[1] = len & 0xFF; d[2] = (uint8_t)(d[0] ^ d[1] ^ magic_xor);
    int first = len < RS_DATA - 3 ? len : RS_DATA - 3;
    memcpy(d + 3, pl, first);
    rs_encode_block(d, out);
    int off = first, nx = 0;
    uint8_t blocks[8 * RS_BLOCK];
    while (off < len && nx < 8) {
        uint8_t e[RS_DATA] = { 0 }; int c = len - off < RS_DATA ? len - off : RS_DATA;
        memcpy(e, pl + off, c); rs_encode_block(e, blocks + nx * RS_BLOCK); off += c; nx++;
    }
    if (nx) rs_interleave(blocks, nx, out + RS_BLOCK);
    return RS_BLOCK + nx * RS_BLOCK;
}

typedef struct { int16_t *pcm; int n; double ph; float amp; } tw_t;
static void tone(tw_t *w, float f, float ta, int cnt)
{
    double inc = 2.0 * M_PI * f / FS; float step = (ta - w->amp) / 16;
    for (int s = 0; s < cnt; s++) {
        w->amp = s < 16 ? w->amp + step : ta;
        int v = (int)(w->amp * sin(w->ph) * 32767.0);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        w->pcm[w->n++] = (int16_t)v;
        w->ph += inc;
        if (w->ph >= 2 * M_PI) w->ph -= 2 * M_PI;
    }
}

static bool transmit(const uint8_t *frame, int len)
{
    const mode_cfg_t *m = &M[s_mode];
    uint8_t fec[RS_BLOCK * 9];
    int fl = fec_stream(frame, len, m->magic_xor, fec);
    int spb = 8 / m->bits, total = m->pre_samples + (m->sync_n + fl * spb) * m->sps;
    int16_t *pcm = heap_caps_malloc((size_t)total * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) return false;
    tw_t w = { pcm, 0, 0, m->amp[m->nt == 4 ? 1 : 0] };
    int lead = m->pre_samples % m->sps, ps = m->pre_samples / m->sps;
    if (lead) tone(&w, m->freq[m->nt == 4 ? 1 : 0], m->amp[m->nt == 4 ? 1 : 0], lead);
    for (int i = 0; i < ps; i++) {
        int t = m->nt == 4 ? ((i & 1) ? 2 : 1) : (i & 1);
        tone(&w, m->freq[t], m->amp[t], m->sps);
    }
    for (int i = 0; i < m->sync_n; i++) tone(&w, m->freq[m->sync[i]], m->amp[m->sync[i]], m->sps);
    for (int i = 0; i < fl; i++)
        for (int sh = 8 - m->bits; sh >= 0; sh -= m->bits) {
            int sy = m->d2s[(fec[i] >> sh) & (m->nt - 1)];
            tone(&w, m->freq[sy], m->amp[sy], m->sps);
        }
    for (int i = 0; i < 44 && i < w.n; i++) {
        pcm[i] = (int16_t)(pcm[i] * (i + 1) / 44);
        pcm[w.n - 1 - i] = (int16_t)(pcm[w.n - 1 - i] * (i + 1) / 44);
    }
    s_tx_busy = true;
    mic_close();
    snprintf(s_status, sizeof s_status, "gonderiliyor...");
    bool ok = audio_play_pcm(pcm, (size_t)w.n, FS);
    s_tx_busy = false;
    snprintf(s_status, sizeof s_status, ok ? "gonderildi" : "ses hatasi");
    free(pcm);
    return ok;
}

typedef struct { uint8_t f[160]; int n; } txjob_t;
static void tx_task(void *a) { txjob_t *j = a; transmit(j->f, j->n); free(j); vTaskDelete(NULL); }
static bool queue_tx(buf_t *o)
{
    if (s_tx_busy) return false;
    txjob_t *j = malloc(sizeof *j);
    if (!j) return false;
    j->n = o->n; memcpy(j->f, o->b, (size_t)o->n);
    s_tx_busy = true;
    if (xTaskCreate(tx_task, "fsk_tx", 6144, j, 5, NULL) != pdPASS) {
        free(j); s_tx_busy = false; return false;
    }
    return true;
}

bool fsk_send_quick(int id)
{
    if (id < 0 || id > 16) return false;
    buf_t o; pkt_begin(&o, 0x09); pstr(&o, ""); pb(&o, (uint8_t)id); pkt_end(&o);
    return queue_tx(&o);
}

bool fsk_send_chat(const char *text)
{
    char t[101]; strncpy(t, text, 100); t[100] = 0;
    buf_t o; pkt_begin(&o, 0x0A);
    char idb[12]; snprintf(idb, sizeof idb, "w%lu", (unsigned long)(esp_log_timestamp() & 0xFFFFFF));
    pstr(&o, idb); pstr(&o, ""); pstr(&o, t); pkt_end(&o);
    return queue_tx(&o);
}

/* ---------------- RX: paket -> watch_data (MQTT JSON ile ayni yol) ---------------- */
typedef struct { const uint8_t *p; int n, i; bool bad; } rd_t;
static uint8_t rb(rd_t *r) { if (r->i >= r->n) { r->bad = true; return 0; } return r->p[r->i++]; }
static uint64_t rvar(rd_t *r) { uint64_t v = 0; int sh = 0; for (;;) { uint8_t b = rb(r); v |= (uint64_t)(b & 0x7F) << sh; if (!(b & 0x80) || r->bad || sh > 63) return v; sh += 7; } }
static void rstr(rd_t *r, char *o, size_t cap) { uint64_t l = rvar(r); size_t k = 0; for (uint64_t i = 0; i < l && !r->bad; i++) { uint8_t c = rb(r); if (k + 1 < cap) o[k++] = (char)c; } o[k] = 0; }
static int32_t ri32(rd_t *r) { uint32_t v = 0; for (int i = 0; i < 4; i++) v = (v << 8) | rb(r); return (int32_t)v; }
static void jesc(char *o, size_t cap, const char *s) { size_t k = 0; for (; *s && k + 7 < cap; s++) { if (*s == '"' || *s == '\\') o[k++] = '\\'; if ((uint8_t)*s >= 0x20) o[k++] = *s; } o[k] = 0; }

static void handle_frame(const uint8_t *f, int n)
{
    if (n < 4) { ESP_LOGW(TAG, "Kisa cerceve: %d", n); return; }
    uint16_t want = (uint16_t)((f[n - 2] << 8) | f[n - 1]);
    uint16_t got = crc16_ccitt_false(f, n - 2);
    if (got != want) {
        ESP_LOGW(TAG, "CRC hatali: len=%d got=0x%04X want=0x%04X flags=0x%02X", n, got, want, f[0]);
        snprintf(s_status, sizeof s_status, "crc hatasi");
        return;
    }
    uint8_t *raw = (uint8_t *)f + 1; int rn = n - 3; uint8_t *tmp = NULL;
    if (f[0] & 1) {
#ifdef BF_USE_MINIZ
        tmp = heap_caps_malloc(2048, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!tmp) tmp = malloc(2048);
        if (!tmp) return;
        size_t o = tinfl_decompress_mem_to_mem(tmp, 2048, raw, (size_t)rn, 0);
        if (o == (size_t)-1) {
            ESP_LOGW(TAG, "Deflate acma hatasi (len=%d)", rn);
            free(tmp);
            return;
        }
        raw = tmp; rn = (int)o;
#else
        ESP_LOGW(TAG, "Sikistirilmis FSK cercevesi reddedildi (BF_USE_MINIZ tanimli degil, len=%d)", rn);
        snprintf(s_status, sizeof s_status, "miniz yok");
        return;
#endif
    }
    rd_t r = { raw, rn, 0, false };
    uint8_t h = rb(&r); int type = h & 0x0F;
    char sender[40], a[48], b2[48], text[128], js[512], tp[160], e1[128], e2[200];
    rstr(&r, sender, sizeof sender); uint64_t ts = rvar(&r);
    jesc(e1, sizeof e1, sender);
    wd_norm_callsign(sender, a, sizeof a);
    const char *tn = NULL; js[0] = 0;
    switch (type) {
    case 0x01: { double la = ri32(&r) / 1e7, lo = ri32(&r) / 1e7; tn = "pos";
        snprintf(js, sizeof js, "{\"v\":1,\"type\":\"pos\",\"id\":\"fsk\",\"sender\":\"%s\",\"ts\":%lld,\"lat\":%.7f,\"lon\":%.7f,\"spd\":0,\"alt\":0,\"hdg\":0,\"bat\":-1}", e1, (long long)ts, la, lo); break; }
    case 0x09: { rstr(&r, b2, sizeof b2); int id = rb(&r); tn = "msg"; jesc(e2, sizeof e2, b2);
        snprintf(js, sizeof js, "{\"v\":1,\"type\":\"msg\",\"id\":\"fsk%u\",\"sender\":\"%s\",\"ts\":%lld,\"target\":\"%s\",\"msgId\":%d}", (unsigned)(ts & 0xFFFF), e1, (long long)ts, e2, id); break; }
    case 0x0A: { char id[24]; rstr(&r, id, sizeof id); rstr(&r, b2, sizeof b2); rstr(&r, text, sizeof text); tn = "chat"; jesc(e2, sizeof e2, text);
        char t2[48]; jesc(t2, sizeof t2, b2);
        snprintf(js, sizeof js, "{\"v\":1,\"type\":\"chat\",\"id\":\"%s\",\"sender\":\"%s\",\"ts\":%lld,\"target\":\"%s\",\"text\":\"%s\"}", id, e1, (long long)ts, t2, e2); break; }
    case 0x07: { char id[32], tg[40], msg[104]; rstr(&r, id, sizeof id); rstr(&r, tg, sizeof tg); int sev = rb(&r); rstr(&r, msg, sizeof msg); tn = "alert";
        char t2[48], m2[160]; jesc(t2, sizeof t2, tg); jesc(m2, sizeof m2, msg);
        snprintf(js, sizeof js, "{\"v\":1,\"type\":\"alert\",\"id\":\"%s\",\"sender\":\"%s\",\"ts\":%lld,\"target\":\"%s\",\"severity\":\"%s\",\"msg\":\"%s\"}", id, e1, (long long)ts, t2, sev >= 2 ? "CRITICAL" : sev == 1 ? "WARNING" : "INFO", m2); break; }
    case 0x08: { char id[32], tg[40], note[64]; rstr(&r, id, sizeof id); rstr(&r, tg, sizeof tg); rstr(&r, note, sizeof note); tn = "ack";
        char t2[48], n2[100]; jesc(t2, sizeof t2, tg); jesc(n2, sizeof n2, note);
        snprintf(js, sizeof js, "{\"v\":1,\"type\":\"ack\",\"id\":\"fa%u\",\"sender\":\"%s\",\"ts\":%lld,\"alertId\":\"%s\",\"target\":\"%s\",\"note\":\"%s\"}", (unsigned)(ts & 0xFFFF), e1, (long long)ts, id, t2, n2); break; }
    default:
        ESP_LOGW(TAG, "Desteklenmeyen FSK tipi: 0x%02X", type);
        break;
    }
    if (tn && !r.bad) {
        snprintf(tp, sizeof tp, "sektor/v1/ops/%s/u/%s/%s", g_wd.cfg.ops[0] ? g_wd.cfg.ops : "genel", a, tn);
        wd_on_mqtt(tp, js, strlen(js));
        ESP_LOGI(TAG, "Paket alindi: type=%s sender=%s len=%d", tn, sender, n);
        snprintf(s_status, sizeof s_status, "alindi: %s", sender);
    }
    free(tmp);
}

/* ---------------- RX Goertzel + 3 durumlu demodulator ---------------- */
static float gcoef[2][4];
static float s_tone1_scale = 1.0f;

static float goertzel_eval(const mode_cfg_t *m, int mi, const int16_t *x, float *pw, float *inband_out)
{
    float s1[4] = { 0, 0, 0, 0 }, s2[4] = { 0, 0, 0, 0 };
    float energy = 0.0f;
    for (int i = 0; i < m->sps; i++) {
        float v = (float)x[i];
        if (inband_out) energy += v * v;
        for (int t = 0; t < m->nt; t++) {
            float c = gcoef[mi][t];
            float s = v + c * s1[t] - s2[t];
            s2[t] = s1[t];
            s1[t] = s;
        }
    }
    float tot = 0.0f;
    for (int t = 0; t < m->nt; t++) {
        float c = gcoef[mi][t];
        float p = s1[t] * s1[t] + s2[t] * s2[t] - c * s1[t] * s2[t];
        if (p < 0.0f) p = 0.0f;
        pw[t] = p;
        tot += p;
    }
    if (inband_out) {
        *inband_out = (energy > 0.0f) ? ((2.0f * tot) / ((float)m->sps * energy)) : 0.0f;
    }
    return tot;
}

static void demod_byte_syms(const mode_cfg_t *m, int mi, const int16_t *x, uint8_t *outb, int nbytes)
{
    int spb = 8 / m->bits;
    for (int b = 0; b < nbytes; b++) {
        int v = 0;
        for (int s = 0; s < spb; s++) {
            float pw[4];
            goertzel_eval(m, mi, x + (b * spb + s) * m->sps, pw, NULL);
            int best = 0;
            if (m->nt == 2) {
                best = (pw[1] * s_tone1_scale > pw[0]) ? 1 : 0;
            } else {
                for (int t = 1; t < m->nt; t++) if (pw[t] > pw[best]) best = t;
            }
            v = (v << m->bits) | m->s2d[best];
        }
        outb[b] = (uint8_t)v;
    }
}

static int fine_align(const mode_cfg_t *m, int mi, const int16_t *buf, int cnt, int coarse)
{
    int best_s = coarse;
    float best_sc = -1.0f;
    int sync_dur = m->sync_n * m->sps;
    int dmin = -(coarse < m->fine_max ? coarse : m->fine_max);
    for (int d = dmin; d <= m->fine_max; d += m->fine_step) {
        int cand = coarse + d;
        if (cand < 0 || cand + sync_dur > cnt) continue;
        float sc = 0.0f;
        for (int k = 0; k < m->sync_n; k++) {
            float pw[4], ib = 0.0f;
            float tot = goertzel_eval(m, mi, buf + cand + k * m->sps, pw, m->min_inband > 0.0f ? &ib : NULL);
            if (tot >= m->minpow && (m->min_inband <= 0.0f || ib >= m->min_inband)) {
                sc += pw[m->sync[k]] / tot;
            }
        }
        if (sc > best_sc) { best_sc = sc; best_s = cand; }
    }
    return best_s;
}

static float est_tone1_scale_2fsk(const mode_cfg_t *m, int mi, const int16_t *buf, int sync_start)
{
    float s0 = 0.0f, s1 = 0.0f;
    int c0 = 0, c1 = 0;
    for (int k = 0; k < m->sync_n; k++) {
        float pw[4];
        float tot = goertzel_eval(m, mi, buf + sync_start + k * m->sps, pw, NULL);
        if (tot <= 0.0f) continue;
        if (m->sync[k] == 0) { s0 += pw[0]; c0++; }
        else { s1 += pw[1]; c1++; }
    }
    if (!c0 || !c1) return 1.0f;
    float a0 = s0 / c0, a1 = s1 / c1;
    if (a0 <= 1e-6f || a1 <= 1e-6f) return 1.0f;
    float sc = a0 / a1;
    if (sc < 0.25f) sc = 0.25f;
    if (sc > 4.0f) sc = 4.0f;
    return sc;
}

#define RXCAP (FS * 14)   /* ~1.2 MB PSRAM: 2-FSK'da 3 ekstra blok (~12.8 sn) sigar */
#define HMAX  128
typedef struct { int idx; float norm[4]; uint8_t best; bool sig; } win_t;
typedef enum { RX_SEARCH = 0, RX_BLOCK0 = 1, RX_EXTRA = 2 } rx_state_t;

static void buf_consume(int16_t *buf, int *cnt, int n)
{
    if (n <= 0) return;
    if (n >= *cnt) { *cnt = 0; return; }
    memmove(buf, buf + n, (size_t)(*cnt - n) * sizeof(int16_t));
    *cnt -= n;
}

static void rx_task(void *arg)
{
    (void)arg;
    int16_t *buf = heap_caps_malloc((size_t)RXCAP * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *chunk = heap_caps_malloc(512 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!chunk) chunk = malloc(512 * 2);
    win_t *hist = heap_caps_malloc(sizeof(win_t) * HMAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!hist) hist = malloc(sizeof(win_t) * HMAX);
    if (!buf || !chunk || !hist) {
        free(buf); free(chunk); free(hist);
        vTaskDelete(NULL);
        return;
    }

    int cnt = 0, nh = 0, next = 0, cur_mode = -1;
    int exp_len = 0, exp_nx = 0;
    uint8_t b0_data[RS_DATA];
    rx_state_t st = RX_SEARCH;
    bool open = false;
    uint32_t wait_ms = 0, last_diag_ms = 0;
    int64_t diag_sq = 0; int32_t diag_n = 0; int diag_peak = 0;

    for (;;) {
        bool want = g_set.fsk_listen && pm_screen_is_on() && !s_tx_busy;
        if (!want) {
            if (open) { mic_close(); open = false; snprintf(s_status, sizeof s_status, "dinleme kapali"); }
            cnt = nh = next = 0; st = RX_SEARCH; s_tone1_scale = 1.0f;
            vTaskDelay(pdMS_TO_TICKS(300));
            continue;
        }
        if (!open) {
            if (!mic_open(FS)) {
                ESP_LOGW(TAG, "mic_open(%d) basarisiz", FS);
                snprintf(s_status, sizeof s_status, "mikrofon yok");
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            open = true;
            last_diag_ms = esp_log_timestamp();
            diag_sq = 0; diag_n = 0; diag_peak = 0;
            snprintf(s_status, sizeof s_status, "dinleniyor");
            ESP_LOGI(TAG, "RX acildi (%s)", s_mode == FSK_2 ? "2-FSK" : "4-FSK");
        }

        int mi = (int)s_mode;
        const mode_cfg_t *m = &M[mi];
        if (cur_mode != mi) {
            cur_mode = mi;
            cnt = nh = next = 0;
            st = RX_SEARCH;
            s_tone1_scale = 1.0f;
            ESP_LOGI(TAG, "RX mod degisti: %s", mi == FSK_2 ? "2-FSK" : "4-FSK");
        }

        int got = mic_read(chunk, 512, 200);
        if (got <= 0) continue;

        /* 2 sn'de bir mikrofon seviyesi tanilama logu */
        for (int i = 0; i < got; i++) {
            int a = chunk[i] < 0 ? -chunk[i] : chunk[i];
            if (a > diag_peak) diag_peak = a;
            diag_sq += (int64_t)chunk[i] * chunk[i];
        }
        diag_n += got;
        uint32_t now = esp_log_timestamp();
        if (now - last_diag_ms >= 2000) {
            int rms = diag_n > 0 ? (int)sqrt((double)diag_sq / (double)diag_n) : 0;
            ESP_LOGI(TAG, "mic rms=%d peak=%d st=%d mode=%s", rms, diag_peak, (int)st, mi == FSK_2 ? "2-FSK" : "4-FSK");
            last_diag_ms = now; diag_sq = 0; diag_n = 0; diag_peak = 0;
        }

        if (cnt + got > RXCAP) {
            if (st == RX_SEARCH) {
                int drop = cnt / 2;
                buf_consume(buf, &cnt, drop);
                next = next > drop ? next - drop : 0;
                nh = 0;
            } else {
                ESP_LOGW(TAG, "RX tampon tasti, basa donuluyor");
                cnt = nh = next = 0;
                st = RX_SEARCH;
            }
        }
        memcpy(buf + cnt, chunk, (size_t)got * 2);
        cnt += got;

        int spb = 8 / m->bits;
        int bsz = RS_BLOCK * spb * m->sps;
        int stps = m->sps / m->step;
        int need = (m->sync_n - 1) * stps + stps + 1;

        bool progressed = true;
        while (progressed) {
            progressed = false;

            if (st == RX_SEARCH) {
                while (next + m->sps <= cnt) {
                    float pw[4] = { 0 }, ib = 0.0f;
                    float tot = goertzel_eval(m, mi, buf + next, pw, m->min_inband > 0.0f ? &ib : NULL);
                    win_t w = { next, { 0 }, 0, false };
                    for (int t = 0; t < m->nt; t++) if (pw[t] > pw[w.best]) w.best = (uint8_t)t;
                    w.sig = (tot >= m->minpow) && (m->min_inband <= 0.0f || ib >= m->min_inband);
                    if (tot > 0.0f) for (int t = 0; t < m->nt; t++) w.norm[t] = pw[t] / tot;
                    if (nh >= HMAX) { memmove(hist, hist + 1, sizeof(win_t) * (HMAX - 1)); nh--; }
                    hist[nh++] = w;
                    next += m->step;

                    if (nh >= need) {
                        int base = nh - need, bo = -1;
                        float bs = 0.0f;
                        for (int off = 0; off < stps; off++) {
                            float sc = 0.0f; int mt = 0;
                            for (int k = 0; k < m->sync_n; k++) {
                                win_t *x = &hist[base + off + k * stps];
                                if (x->sig) {
                                    sc += x->norm[m->sync[k]];
                                    if (x->best == m->sync[k]) mt++;
                                }
                            }
                            if (sc >= m->thr && mt >= m->minmatch && sc > bs) { bs = sc; bo = off; }
                        }
                        if (bo >= 0) {
                            int coarse = hist[base + bo].idx;
                            int fine = fine_align(m, mi, buf, cnt, coarse);
                            s_tone1_scale = (mi == FSK_2) ? est_tone1_scale_2fsk(m, mi, buf, fine) : 1.0f;
                            int payload_start = fine + m->sync_n * m->sps;
                            ESP_LOGI(TAG, "%s sync: sc=%.2f fine=%d scale=%.2f",
                                     mi == FSK_2 ? "2-FSK" : "4-FSK", bs, fine, s_tone1_scale);
                            buf_consume(buf, &cnt, payload_start);
                            nh = 0; next = 0;
                            st = RX_BLOCK0;
                            wait_ms = esp_log_timestamp();
                            progressed = true;
                            break;
                        }
                        int drop = hist[0].idx;
                        memmove(hist, hist + 1, sizeof(win_t) * (size_t)(nh - 1));
                        nh--;
                        if (drop > m->step * 16) {
                            buf_consume(buf, &cnt, drop);
                            next = next > drop ? next - drop : 0;
                            for (int i = 0; i < nh; i++) hist[i].idx -= drop;
                        }
                    }
                }
            } else if (st == RX_BLOCK0) {
                if (cnt < bsz) {
                    if ((uint32_t)(esp_log_timestamp() - wait_ms) > (uint32_t)(mi == FSK_2 ? 7500 : 3500)) {
                        ESP_LOGW(TAG, "Block0 zaman asimi (cnt=%d/%d)", cnt, bsz);
                        nh = 0; next = 0; st = RX_SEARCH;
                    }
                    break;
                }
                uint8_t cw[RS_BLOCK];
                demod_byte_syms(m, mi, buf, cw, RS_BLOCK);
                if (!rs_decode_block(cw, b0_data)) {
                    ESP_LOGW(TAG, "Block0 RS basarisiz (%s)", mi == FSK_2 ? "2-FSK" : "4-FSK");
                    buf_consume(buf, &cnt, m->sps);
                    nh = 0; next = 0; st = RX_SEARCH; progressed = true;
                    continue;
                }
                int len = (b0_data[0] << 8) | b0_data[1];
                uint8_t exp_magic = (uint8_t)(b0_data[0] ^ b0_data[1] ^ m->magic_xor);
                if (b0_data[2] != exp_magic || len < 1 || len > 160) {
                    ESP_LOGW(TAG, "Block0 baslik hatasi: len=%d magic=0x%02X exp=0x%02X", len, b0_data[2], exp_magic);
                    buf_consume(buf, &cnt, m->sps);
                    nh = 0; next = 0; st = RX_SEARCH; progressed = true;
                    continue;
                }
                buf_consume(buf, &cnt, bsz);
                exp_len = len;
                int rem = len > RS_DATA - 3 ? len - (RS_DATA - 3) : 0;
                exp_nx = (rem + RS_DATA - 1) / RS_DATA;
                ESP_LOGI(TAG, "Block0 OK: payloadLen=%d extraBlocks=%d", exp_len, exp_nx);
                if (exp_nx == 0) {
                    uint8_t pl[200];
                    memcpy(pl, b0_data + 3, (size_t)exp_len);
                    handle_frame(pl, exp_len);
                    nh = 0; next = 0; st = RX_SEARCH; progressed = true;
                } else if (exp_nx > 8 || exp_nx * bsz > RXCAP) {
                    ESP_LOGW(TAG, "Gecersiz extraBlocks=%d", exp_nx);
                    nh = 0; next = 0; st = RX_SEARCH;
                } else {
                    st = RX_EXTRA;
                    wait_ms = esp_log_timestamp();
                    progressed = true;
                }
            } else { /* RX_EXTRA */
                int extra_samples = exp_nx * bsz;
                if (cnt < extra_samples) {
                    uint32_t tout = (uint32_t)exp_nx * (mi == FSK_2 ? 5500u : 2000u) + 2500u;
                    if ((uint32_t)(esp_log_timestamp() - wait_ms) > tout) {
                        ESP_LOGW(TAG, "Ek blok zaman asimi (cnt=%d/%d)", cnt, extra_samples);
                        nh = 0; next = 0; st = RX_SEARCH;
                    }
                    break;
                }
                uint8_t il[8 * RS_BLOCK], bl[8 * RS_BLOCK], pl[200];
                demod_byte_syms(m, mi, buf, il, exp_nx * RS_BLOCK);
                buf_consume(buf, &cnt, extra_samples);
                rs_deinterleave(il, exp_nx, bl);
                bool ok = true;
                int first = exp_len < RS_DATA - 3 ? exp_len : RS_DATA - 3;
                memcpy(pl, b0_data + 3, (size_t)first);
                int off = first;
                for (int k = 0; k < exp_nx; k++) {
                    uint8_t dd[RS_DATA];
                    if (!rs_decode_block(bl + k * RS_BLOCK, dd)) {
                        ESP_LOGW(TAG, "Ek blok %d RS basarisiz", k);
                        ok = false; break;
                    }
                    int c = exp_len - off < RS_DATA ? exp_len - off : RS_DATA;
                    if (c > 0) { memcpy(pl + off, dd, (size_t)c); off += c; }
                }
                if (ok) handle_frame(pl, exp_len);
                nh = 0; next = 0; st = RX_SEARCH; progressed = true;
            }
        }
    }
}

void fsk_init(void)
{
    rs_init();
    for (int mi = 0; mi < 2; mi++)
        for (int t = 0; t < M[mi].nt; t++)
            gcoef[mi][t] = (float)(2.0 * cos(2.0 * M_PI * (double)M[mi].freq[t] / FS));
    xTaskCreate(rx_task, "fsk_rx", 8192, NULL, 4, NULL);
}
