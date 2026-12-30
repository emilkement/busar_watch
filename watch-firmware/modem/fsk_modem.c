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
#include "miniz.h"          /* Yazılımsal tinfl (ESP32-S3 ROM'da rom/miniz.h yok) */
#endif

static const char *TAG = "fsk";
#define FS 44100

typedef struct {
    int nt, sps, pre_samples, sync_n, bits, step, minmatch;
    float freq[4], amp[4], thr, minpow;
    const uint8_t *sync, *d2s, *s2d;
    int magic_xor;
} mode_cfg_t;

static const uint8_t SYNC4[16] = { 0,3,0,3,1,2,3,0,2,1,3,3,0,2,0,1 };
static const uint8_t SYNC2[20] = { 1,1,0,1,0,0,1,1,1,0,0,0,1,0,1,1,0,1,0,0 };
static const uint8_t GRAY[4] = { 0,1,3,2 };
static const uint8_t ID2[2] = { 0,1 };
static const mode_cfg_t M[2] = {
    { 4, 378, 17640, 16, 2, 63, 7, { 950, 1300, 1650, 2000 }, { .75f, .75f, .75f*1.18f, .75f*1.18f }, 8.5f, 1e5f, SYNC4, GRAY, GRAY, 0xA5 },
    { 2, 735, 22050, 20, 1, 147, 16, { 1080, 1800 }, { .72f, .72f*1.18f }, 14.5f, 1.5e5f, SYNC2, ID2, ID2, 0x5A },
};

static fsk_mode_t s_mode = FSK_4;
static char s_status[48] = "hazir";
static volatile bool s_tx_busy;

fsk_mode_t fsk_mode(void) { return s_mode; }
void fsk_set_mode(fsk_mode_t m) { s_mode = m; }
const char *fsk_status(void) { return s_status; }

/* ---------------- paket serileştirme (PacketCodec.kt, sıkıştırmasız) ---------------- */
typedef struct { uint8_t b[160]; int n; } buf_t;
static void pb(buf_t *o, uint8_t v) { if (o->n < (int)sizeof o->b) o->b[o->n++] = v; }
static void pvar(buf_t *o, uint64_t v) { while (v & ~0x7FULL) { pb(o, (uint8_t)((v & 0x7F) | 0x80)); v >>= 7; } pb(o, (uint8_t)v); }
static void pstr(buf_t *o, const char *s) { size_t l = strlen(s); pvar(o, l); for (size_t i = 0; i < l; i++) pb(o, (uint8_t)s[i]); }

static void pkt_begin(buf_t *o, int type)
{
    o->n = 0; pb(o, 0x00);                                 /* flags: sıkıştırmasız */
    pb(o, (uint8_t)((1 << 4) | type));
    pstr(o, g_wd.cfg.callsign[0] ? g_wd.cfg.callsign : "SAAT");
    pvar(o, (uint64_t)wd_now_ms());
}
static void pkt_end(buf_t *o)
{
    uint16_t c = crc16_ccitt_false(o->b, o->n);
    pb(o, c >> 8); pb(o, c & 0xFF);                        /* büyük-endian */
}

/* ---------------- RS çerçeveleme + modülasyon ---------------- */
static int fec_stream(const uint8_t *pl, int len, int magic_xor, uint8_t *out)
{
    uint8_t d[RS_DATA] = { 0 }, enc[RS_BLOCK];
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
    (void)enc;
    if (nx) rs_interleave(blocks, nx, out + RS_BLOCK);
    return RS_BLOCK + nx * RS_BLOCK;
}

typedef struct { int16_t *pcm; int n; double ph; float amp; } tw_t;
static void tone(tw_t *w, float f, float ta, int cnt)
{
    double inc = 2.0 * M_PI * f / FS; float step = (ta - w->amp) / 16;
    for (int s = 0; s < cnt; s++) {
        w->amp = s < 16 ? w->amp + step : ta;
        int v = (int)(w->amp * sin(w->ph) * 32767.0); if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        w->pcm[w->n++] = (int16_t)v; w->ph += inc; if (w->ph >= 2 * M_PI) w->ph -= 2 * M_PI;
    }
}

static bool transmit(const uint8_t *frame, int len)
{
    const mode_cfg_t *m = &M[s_mode];
    uint8_t fec[RS_BLOCK * 9]; int fl = fec_stream(frame, len, m->magic_xor, fec);
    int spb = 8 / m->bits, total = m->pre_samples + (m->sync_n + fl * spb) * m->sps;
    int16_t *pcm = heap_caps_malloc(total * 2, MALLOC_CAP_SPIRAM); if (!pcm) return false;
    tw_t w = { pcm, 0, 0, m->amp[1 % m->nt] };
    int lead = m->pre_samples % m->sps, ps = m->pre_samples / m->sps;
    if (lead) tone(&w, m->freq[1], m->amp[1], lead);
    for (int i = 0; i < ps; i++) { int t = m->nt == 4 ? ((i & 1) ? 2 : 1) : ((i & 1) ? 0 : 1); tone(&w, m->freq[t], m->amp[t], m->sps); }
    for (int i = 0; i < m->sync_n; i++) tone(&w, m->freq[m->sync[i]], m->amp[m->sync[i]], m->sps);
    for (int i = 0; i < fl; i++)
        for (int sh = 8 - m->bits; sh >= 0; sh -= m->bits) { int sy = m->d2s[(fec[i] >> sh) & (m->nt - 1)]; tone(&w, m->freq[sy], m->amp[sy], m->sps); }
    for (int i = 0; i < 44 && i < w.n; i++) { pcm[i] = (int16_t)(pcm[i] * i / 44); pcm[w.n - 1 - i] = (int16_t)(pcm[w.n - 1 - i] * i / 44); }
    s_tx_busy = true; mic_close();
    snprintf(s_status, sizeof s_status, "gonderiliyor...");
    bool ok = audio_play_pcm(pcm, w.n, FS);
    s_tx_busy = false;
    snprintf(s_status, sizeof s_status, ok ? "gonderildi" : "ses hatasi");
    free(pcm); return ok;
}

typedef struct { uint8_t f[160]; int n; } txjob_t;
static void tx_task(void *a) { txjob_t *j = a; transmit(j->f, j->n); free(j); vTaskDelete(NULL); }
static bool queue_tx(buf_t *o)
{
    if (s_tx_busy) return false;
    txjob_t *j = malloc(sizeof *j); if (!j) return false;
    j->n = o->n; memcpy(j->f, o->b, o->n);
    s_tx_busy = true;
    if (xTaskCreate(tx_task, "fsk_tx", 6144, j, 5, NULL) != pdPASS) { free(j); s_tx_busy = false; return false; }
    return true;
}

bool fsk_send_quick(int id)
{
    if (id < 0 || id > 16) return false;
    buf_t o; pkt_begin(&o, 0x09); pstr(&o, ""); pb(&o, (uint8_t)id); pkt_end(&o);   /* target "" = herkese */
    return queue_tx(&o);
}
bool fsk_send_chat(const char *text)
{
    char t[101]; strncpy(t, text, 100); t[100] = 0;
    buf_t o; pkt_begin(&o, 0x0A); char idb[12]; snprintf(idb, sizeof idb, "w%lu", (unsigned long)(esp_log_timestamp() & 0xFFFFFF));
    pstr(&o, idb); pstr(&o, ""); pstr(&o, t); pkt_end(&o);
    return queue_tx(&o);
}

/* ---------------- RX: paket → watch_data (MQTT JSON ile aynı yol) ---------------- */
typedef struct { const uint8_t *p; int n, i; bool bad; } rd_t;
static uint8_t rb(rd_t *r) { if (r->i >= r->n) { r->bad = true; return 0; } return r->p[r->i++]; }
static uint64_t rvar(rd_t *r) { uint64_t v = 0; int sh = 0; for (;;) { uint8_t b = rb(r); v |= (uint64_t)(b & 0x7F) << sh; if (!(b & 0x80) || r->bad || sh > 63) return v; sh += 7; } }
static void rstr(rd_t *r, char *o, size_t cap) { uint64_t l = rvar(r); size_t k = 0; for (uint64_t i = 0; i < l && !r->bad; i++) { uint8_t c = rb(r); if (k + 1 < cap) o[k++] = (char)c; } o[k] = 0; }
static int32_t ri32(rd_t *r) { uint32_t v = 0; for (int i = 0; i < 4; i++) v = (v << 8) | rb(r); return (int32_t)v; }

static void jesc(char *o, size_t cap, const char *s) { size_t k = 0; for (; *s && k + 7 < cap; s++) { if (*s == '"' || *s == '\\') o[k++] = '\\'; if ((uint8_t)*s >= 0x20) o[k++] = *s; } o[k] = 0; }

static void handle_frame(const uint8_t *f, int n)
{
    if (n < 5) return;
    uint16_t want = (f[n - 2] << 8) | f[n - 1];
    if (crc16_ccitt_false(f, n - 2) != want) { ESP_LOGW(TAG, "CRC hatali"); return; }
    uint8_t *raw = (uint8_t *)f + 1; int rn = n - 3; uint8_t *tmp = NULL;
    if (f[0] & 1) {
#ifdef BF_USE_MINIZ
        tmp = heap_caps_malloc(2048, MALLOC_CAP_SPIRAM); if (!tmp) return;
        size_t o = tinfl_decompress_mem_to_mem(tmp, 2048, raw, rn, 0);
        if (o == (size_t)-1) { free(tmp); return; }
        raw = tmp; rn = (int)o;
#else
        ESP_LOGW(TAG, "Sikistirilmis FSK cercevesi reddedildi (BF_USE_MINIZ tanimli degil)");
        return;
#endif
    }
    rd_t r = { raw, rn, 0, false };
    uint8_t h = rb(&r); int type = h & 0x0F;
    char sender[40], a[48], b2[48], text[128], js[512], tp[160], e1[128], e2[200];
    rstr(&r, sender, sizeof sender); uint64_t ts = rvar(&r);
    int64_t tsm = (int64_t)ts; (void)tsm;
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
    default: break;
    }
    if (tn && !r.bad) {
        snprintf(tp, sizeof tp, "sektor/v1/ops/%s/u/%s/%s", g_wd.cfg.ops[0] ? g_wd.cfg.ops : "genel", a, tn);
        wd_on_mqtt(tp, js, strlen(js));
        snprintf(s_status, sizeof s_status, "alindi: %s", sender);
    }
    free(tmp);
}

/* RX durum makinesi */
static float gcoef[2][4];
static void goertzel(const mode_cfg_t *m, int mi, const int16_t *x, float *pw)
{
    for (int t = 0; t < m->nt; t++) {
        float c = gcoef[mi][t], s1 = 0, s2 = 0;
        for (int i = 0; i < m->sps; i++) { float s = x[i] + c * s1 - s2; s2 = s1; s1 = s; }
        pw[t] = s1 * s1 + s2 * s2 - c * s1 * s2;
    }
}
static int demod_byte_syms(const mode_cfg_t *m, int mi, const int16_t *x, uint8_t *outb, int nbytes)
{
    int spb = 8 / m->bits;
    for (int b = 0; b < nbytes; b++) {
        int v = 0;
        for (int s = 0; s < spb; s++) {
            float pw[4]; goertzel(m, mi, x + (b * spb + s) * m->sps, pw);
            int best = 0; for (int t = 1; t < m->nt; t++) if (pw[t] > pw[best]) best = t;
            v = (v << m->bits) | m->s2d[best];
        }
        outb[b] = (uint8_t)v;
    }
    return nbytes;
}

#define RXCAP (FS * 12)
#define HMAX 128
typedef struct { int idx; float norm[4]; int best; bool sig; } win_t;

static bool try_decode_at(const mode_cfg_t *m, int mi, const int16_t *x, int avail)
{
    int spb = 8 / m->bits, bs = RS_BLOCK * spb * m->sps;
    if (avail < bs) return false;                                /* çağıran bekler */
    uint8_t cw[RS_BLOCK], d0[RS_DATA];
    demod_byte_syms(m, mi, x, cw, RS_BLOCK);
    if (!rs_decode_block(cw, d0)) return true;                   /* tüket, tekrar ara */
    int len = (d0[0] << 8) | d0[1];
    if (d0[2] != (uint8_t)(d0[0] ^ d0[1] ^ m->magic_xor) || len < 1 || len > 160) return true;
    int rem = len > RS_DATA - 3 ? len - (RS_DATA - 3) : 0, nx = (rem + RS_DATA - 1) / RS_DATA;
    int need = bs + nx * bs; if (avail < need) return false;
    uint8_t pl[200]; int first = len < RS_DATA - 3 ? len : RS_DATA - 3; memcpy(pl, d0 + 3, first); int off = first;
    if (nx) {
        uint8_t il[8 * RS_BLOCK], bl[8 * RS_BLOCK];
        demod_byte_syms(m, mi, x + bs, il, nx * RS_BLOCK); rs_deinterleave(il, nx, bl);
        for (int k = 0; k < nx; k++) { uint8_t dd[RS_DATA]; if (!rs_decode_block(bl + k * RS_BLOCK, dd)) return true;
            int c = len - off < RS_DATA ? len - off : RS_DATA; memcpy(pl + off, dd, c); off += c; }
    }
    handle_frame(pl, len);
    return true;
}

static void rx_task(void *arg)
{
    (void)arg;
    int16_t *buf = heap_caps_malloc(RXCAP * 2, MALLOC_CAP_SPIRAM), *chunk = malloc(512 * 2);
    win_t *hist = malloc(sizeof(win_t) * HMAX);
    if (!buf || !chunk || !hist) { vTaskDelete(NULL); return; }
    int cnt = 0, nh = 0, next = 0; bool open = false; int cur_mode = -1;
    for (;;) {
        bool want = g_set.fsk_listen && pm_screen_is_on() && !s_tx_busy;
        if (!want) { if (open) { mic_close(); open = false; snprintf(s_status, sizeof s_status, "dinleme kapali"); } cnt = nh = next = 0; vTaskDelay(pdMS_TO_TICKS(300)); continue; }
        if (!open) { if (!mic_open(FS)) { snprintf(s_status, sizeof s_status, "mikrofon yok"); vTaskDelay(pdMS_TO_TICKS(2000)); continue; } open = true; snprintf(s_status, sizeof s_status, "dinleniyor"); }
        int mi = s_mode; const mode_cfg_t *m = &M[mi];
        if (cur_mode != mi) { cur_mode = mi; cnt = nh = next = 0; }
        int got = mic_read(chunk, 512, 200);
        if (got <= 0) continue;
        if (cnt + got > RXCAP) { memmove(buf, buf + RXCAP / 2, (cnt - RXCAP / 2) * 2); cnt -= RXCAP / 2; next = next > RXCAP / 2 ? next - RXCAP / 2 : 0; nh = 0; }
        memcpy(buf + cnt, chunk, got * 2); cnt += got;
        int stps = m->sps / m->step, need = (m->sync_n - 1) * stps + stps + 1;
        while (next + m->sps <= cnt) {
            float pw[4] = { 0 }, tot = 0; goertzel(m, mi, buf + next, pw);
            win_t w = { next, { 0 }, 0, false };
            for (int t = 0; t < m->nt; t++) { tot += pw[t]; if (pw[t] > pw[w.best]) w.best = t; }
            w.sig = tot >= m->minpow; if (tot > 0) for (int t = 0; t < m->nt; t++) w.norm[t] = pw[t] / tot;
            if (nh == HMAX) { memmove(hist, hist + 1, sizeof(win_t) * (HMAX - 1)); nh--; }
            hist[nh++] = w; next += m->step;
            if (nh >= need) {
                int base = nh - need, bo = -1; float bs = 0;
                for (int off = 0; off < stps; off++) {
                    float sc = 0; int mt = 0;
                    for (int k = 0; k < m->sync_n; k++) { win_t *x = &hist[base + off + k * stps]; if (x->sig) { sc += x->norm[m->sync[k]]; if (x->best == m->sync[k]) mt++; } }
                    if (sc >= m->thr && mt >= m->minmatch && sc > bs) { bs = sc; bo = off; }
                }
                if (bo >= 0) {
                    int start = hist[base + bo].idx + m->sync_n * m->sps;   /* ince hizalama atlandı: 6 adım hassasiyet */
                    /* ±30 örnek ince hizalama (6'şar) */
                    int bestd = 0; float bsc = -1;
                    for (int d = -30; d <= 30; d += 6) { int c0 = hist[base + bo].idx + d; if (c0 < 0 || c0 + m->sync_n * m->sps > cnt) continue;
                        float sc = 0; for (int k = 0; k < m->sync_n; k++) { float p2[4]; goertzel(m, mi, buf + c0 + k * m->sps, p2); float t2 = 0; for (int t = 0; t < m->nt; t++) t2 += p2[t]; if (t2 >= m->minpow) sc += p2[m->sync[k]] / t2; }
                        if (sc > bsc) { bsc = sc; bestd = d; } }
                    start += bestd;
                    /* blokların tamamı gelene dek bekle */
                    int spb = 8 / m->bits, bsz = RS_BLOCK * spb * m->sps, maxneed = start + bsz * 9;
                    int tries = 0;
                    while (cnt < maxneed && tries < 60 && !try_decode_at(m, mi, buf + start, cnt - start)) {
                        int g2 = mic_read(chunk, 512, 200); if (g2 > 0 && cnt + g2 <= RXCAP) { memcpy(buf + cnt, chunk, g2 * 2); cnt += g2; } tries++;
                    }
                    if (tries >= 60 || cnt >= maxneed) try_decode_at(m, mi, buf + start, cnt - start);
                    /* tüket */
                    int end = start + bsz; if (end > cnt) end = cnt;
                    memmove(buf, buf + end, (cnt - end) * 2); cnt -= end; next = 0; nh = 0;
                    break;
                }
            }
        }
        /* eski örnekleri at */
        if (nh == 0 && next > FS * 2) { int d = next - m->sps * 2; memmove(buf, buf + d, (cnt - d) * 2); cnt -= d; next -= d; }
    }
}

void fsk_init(void)
{
    rs_init();
    for (int mi = 0; mi < 2; mi++) for (int t = 0; t < M[mi].nt; t++) gcoef[mi][t] = 2.0f * cosf(2.0f * (float)M_PI * M[mi].freq[t] / FS);
    xTaskCreate(rx_task, "fsk_rx", 8192, NULL, 4, NULL);
}
