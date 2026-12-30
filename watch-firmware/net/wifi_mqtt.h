#pragma once
#include <stdbool.h>
/* Bagimsiz mod: saat kendi Wi-Fi'si + MQTT (TLS 8883). Kimlik bilgileri yalniz BLE CFG ile gelir (NVS). */
void mqtt_init(void);
void mqtt_policy_poll(void);            /* ~2 sn: oto/acik/kapali politikasi (oto: telefon BLE'si yoksa baglan) */
bool mqtt_connected(void);
bool mqtt_send_quick(const char *target, int id);
bool mqtt_send_chat(const char *target, const char *text);
bool mqtt_send_ack(const char *alert_id);
void mqtt_publish_pos(void);            /* konum varsa pos yayinla (30 sn'de bir cagrilir) */
void mqtt_shutdown(void);               /* offline status + DISCONNECT */
