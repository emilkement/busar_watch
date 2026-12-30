#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*ble_reply_cb_t)(int cid, bool ok, const char *msg);

void ble_link_init(void);
bool ble_link_connected(void);
/* Ham tip gönder (bkz. BLE_PROTOCOL.md). */
bool ble_link_send(uint8_t type, const uint8_t *body, size_t len);
/* Komut gönder: json bir nesne olmalı ({"cmd":...}); "cid" otomatik eklenir. cid döner (<0: gönderilemedi: telefon yok). */
int  ble_link_command(const char *json);
void ble_link_set_reply_cb(ble_reply_cb_t cb);
const uint8_t *ble_link_mac(void);
void ble_link_shutdown(void);
