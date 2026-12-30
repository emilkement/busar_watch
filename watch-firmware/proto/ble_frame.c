#include "ble_frame.h"
#include "crc16.h"
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#ifdef BF_USE_MINIZ
#include "miniz.h"          /* Yazılımsal tinfl (ESP32-S3 ROM'da rom/miniz.h yok) */
#endif

bool bf_send(uint8_t type, uint16_t seq, const uint8_t *body, size_t len, size_t mtu_payload,
             bf_emit_fn emit, void *ctx)
{
    uint8_t f[512];
    if (len > BF_MAX_MSG || mtu_payload < BF_HDR + BF_CRC + 4) return false;
    if (mtu_payload > sizeof f) mtu_payload = sizeof f;
    size_t chunk = mtu_payload - BF_HDR - BF_CRC;
    size_t total = len ? (len + chunk - 1) / chunk : 1;
    if (total > 255) return false;
    for (size_t i = 0; i < total; i++) {
        size_t off = i * chunk, n = len - off < chunk ? len - off : chunk;
        f[0] = BF_VER; f[1] = type & 0x7F; f[2] = (uint8_t)seq; f[3] = (uint8_t)(seq >> 8);
        f[4] = (uint8_t)i; f[5] = (uint8_t)total;
        if (n) memcpy(f + BF_HDR, body + off, n);
        uint16_t c = crc16_ccitt_false(f, BF_HDR + n);
        f[BF_HDR + n] = (uint8_t)c; f[BF_HDR + n + 1] = (uint8_t)(c >> 8);
        emit(f, BF_HDR + n + BF_CRC, ctx);
    }
    return true;
}

void bf_rx_init(bf_rx_t *r)
{
    memset(r, 0, sizeof *r);
    r->buf = heap_caps_malloc(BF_MAX_MSG, MALLOC_CAP_SPIRAM);
}

static bool seen(bf_rx_t *r, uint16_t seq)
{
    for (int i = 0; i < r->last_n; i++) if (r->last_seqs[i] == seq) return true;
    return false;
}
static void remember(bf_rx_t *r, uint16_t seq)
{
    if (r->last_n < 16) r->last_seqs[r->last_n++] = seq;
    else { memmove(r->last_seqs, r->last_seqs + 1, 15 * sizeof(uint16_t)); r->last_seqs[15] = seq; }
}

bool bf_rx_feed(bf_rx_t *r, const uint8_t *f, size_t len, uint32_t now,
                uint8_t *out_type, const uint8_t **out, size_t *out_len)
{
    if (!r->buf || len < BF_HDR + BF_CRC) return false;
    if (r->active && now - r->start_ms > BF_TIMEOUT_MS) { r->active = false; r->drop_timeout++; }
    size_t n = len - BF_HDR - BF_CRC;
    uint16_t want = (uint16_t)(f[len - 2] | (f[len - 1] << 8));
    if (crc16_ccitt_false(f, len - BF_CRC) != want) { r->drop_crc++; return false; }
    if (f[0] != BF_VER) return false;
    uint8_t type = f[1], idx = f[4], total = f[5];
    uint16_t seq = (uint16_t)(f[2] | (f[3] << 8));
    if (total == 0) return false;

    if (idx == 0) {                                   /* yeni mesaj */
        if (seen(r, seq)) { r->drop_dup++; return false; }
        r->active = true; r->seq = seq; r->type = type; r->total = total; r->next_idx = 0; r->len = 0; r->start_ms = now;
    } else if (!r->active || seq != r->seq || type != r->type) { r->drop_order++; return false; }
    if (idx != r->next_idx) { r->drop_order++; r->active = false; return false; }
    if (r->len + n > BF_MAX_MSG) { r->drop_big++; r->active = false; return false; }
    memcpy(r->buf + r->len, f + BF_HDR, n); r->len += n; r->next_idx++;
    if (r->next_idx < r->total) return false;

    r->active = false; remember(r, seq);
    *out_type = type & 0x7F;
    if (type & BF_COMPRESSED) {
#ifdef BF_USE_MINIZ
        size_t cap = BF_MAX_MSG;
        uint8_t *dec = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
        if (!dec) return false;
        size_t got = tinfl_decompress_mem_to_mem(dec, cap, r->buf, r->len, TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (got == (size_t)-1) { heap_caps_free(dec); r->drop_big++; return false; }
        memcpy(r->buf, dec, got);
        heap_caps_free(dec);
        r->len = got;
#else
        /* ESP32-S3 ROM'da miniz.h yok; yazılımsal zlib/miniz eklenene kadar sıkıştırılmış mesaj reddedilir. */
        r->drop_big++;
        return false;
#endif
    }
    *out = r->buf; *out_len = r->len;
    return true;
}
