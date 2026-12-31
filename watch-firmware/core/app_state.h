#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Kalıcı ayarlar (NVS) */
typedef struct {
    uint8_t  face;          /* 0..4 */
    bool     night;         /* GÜN/GECE: gece = kırmızı-siyah */
    bool     driving;       /* sürüş modu */
    bool     mute;          /* sessiz */
    bool     ble_on;
    uint8_t  wifi_mode;     /* 0 oto, 1 açık, 2 kapalı */
    bool     fsk_listen;    /* varsayılan KAPALI */
    bool     aod;
    bool     dbl_tap_wake;
    bool     lock_enabled;
    uint8_t  brightness;    /* 5..100 */
    uint8_t  timeout_s;     /* 5..60 (5 sn adım) veya 0=sürekli açık */
    uint8_t  rotation;      /* 0=0°, 1=90°, 2=180°, 3=270° */
    uint16_t radar_range_m; /* 250 / 500 / 1000 / 2000 / 5000 */
} settings_t;

/* Canlı veri (BLE/MQTT/köprü doldurur; yoksa güvenli varsayılan) */
typedef struct {
    uint32_t bat_mv; uint8_t bat_pct; bool usb;
    bool ble, wifi, mqtt, fsk;
    int  speed_kmh, alt_m, hdg_deg;     /* hdg < 0: bilinmiyor */
    bool gps_fix;
    int  teams, msgs_unread, alerts;
    int  poi_dist_m, poi_brg_deg;       /* poi_dist_m < 0: yok */
    bool convoy;
    char nav_text[48];                  /* boş: navigasyon yok */
    char last_alert[48];                /* boş: yok */
    bool    weather_valid;
    int16_t weather_temp_x10;           /* 12.4°C -> 124 */
    uint8_t weather_code;               /* WMO kodu */
    bool    weather_is_day;
} live_t;

extern settings_t g_set;
extern live_t     g_live;

void settings_load(void);
void settings_save(void);
