#pragma once
/* BLE çerçeveleme (docs/BLE_PROTOCOL.md). Saf C; ESP'ye bağımlı değil (miniz hariç, ble_frame.c içinde). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BF_VER 1
#define BF_MAX_MSG 32768
#define BF_HDR 6
#define BF_CRC 2
#define BF_COMPRESSED 0x80
#define BF_TIMEOUT_MS 3000

typedef void (*bf_emit_fn)(const uint8_t *frame, size_t len, void *ctx);

/* Mantıksal mesajı fragmentlere böler; her çerçeve için emit çağırır. mtu_payload = ATT yükü (mtu-3).
 * Sıkıştırma yapılmaz (saat gönderimleri küçük). Dönüş: false = çok büyük/geçersiz. */
bool bf_send(uint8_t type, uint16_t seq, const uint8_t *body, size_t len, size_t mtu_payload, bf_emit_fn emit, void *ctx);

typedef struct {
    uint8_t *buf;          /* PSRAM, BF_MAX_MSG */
    size_t   len;
    uint16_t seq;
    uint8_t  type, total, next_idx;
    bool     active;
    uint32_t start_ms;
    uint16_t last_seqs[16];
    uint8_t  last_n;
    uint32_t drop_crc, drop_order, drop_timeout, drop_dup, drop_big;
} bf_rx_t;

void bf_rx_init(bf_rx_t *r);
/* Bir çerçeve besler. Mesaj tamamlanırsa true döner; out_type bit7'siz tip, *out ve *out_len gövde (zlib açma etkinse açılmış).
 * Dönen işaretçi bir sonraki bf_rx_feed'e kadar geçerlidir. */
bool bf_rx_feed(bf_rx_t *r, const uint8_t *frame, size_t len, uint32_t now_ms,
                uint8_t *out_type, const uint8_t **out, size_t *out_len);
