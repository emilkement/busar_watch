#pragma once
/* Saatin ortak veri modeli. BLE snapshot'ı da Wi-Fi MQTT de bunu doldurur; UI yalnız bunu okur. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define WD_MAX_PEOPLE 32
#define WD_MAX_POI    60
#define WD_MAX_SHAPES 25
#define WD_SHAPE_PTS  60
#define WD_MAX_ITEMS  40
#define WD_MAX_WA     10

typedef struct { char name[24]; double lat, lon; int64_t ts; float spd, alt, hdg; int8_t bat; bool online; } wd_person_t;
typedef struct { char id[24]; char icon[16]; char title[28]; char note[40]; char sender[20]; double lat, lon; int64_t ts; } wd_poi_t;
typedef struct { char id[24]; uint8_t kind; /*0 poligon 1 çizgi 2 kerteriz*/ char title[28]; uint32_t rgb; uint8_t n; float pts[WD_SHAPE_PTS][2]; } wd_shape_t;
typedef enum { WI_CHAT, WI_DM, WI_ALERT, WI_ACK, WI_QUICK } wd_kind_t;
typedef enum { TK_NONE, TK_PENDING, TK_SENT, TK_DELIVERED, TK_ACKED } wd_tick_t;
typedef struct { char id[32]; uint8_t kind; char sender[24]; char target[24]; char text[104]; int64_t ts; bool mine, needs_ack, acked, critical; uint8_t tick; } wd_item_t;
typedef struct { bool valid; double lat, lon; float acc, spd, alt, hdg; bool has_hdg; int64_t ts; uint32_t rx_ms; } wd_self_t;
typedef struct { bool active; char arrow[16]; char dist[16]; char street[40]; char eta[12]; char remain[12]; } wd_nav_t;
typedef struct { char id[16]; char from[24]; char text[120]; int64_t ts; bool group; } wd_wa_t;
typedef struct { bool active, playing; char title[40]; char artist[32]; char app[16]; int vol; } wd_media_t;
typedef struct { bool pending; char id[20]; float mag; char place[48]; double lat, lon; float depth; int64_t ts; char src[10]; } wd_quake_t;
typedef struct { bool active; int sector_id; char title[28]; int status; /*0 yok 1 bilinmiyor 2 içeride 3 dışarıda*/ float dist_m, return_deg; } wd_geofence_t;
typedef struct { char callsign[40]; char ops[40]; char ssid[33]; char wpass[65]; char mhost[64]; int mport; char muser[40]; char mpass[64]; float quake_min; } wd_cfg_t;
typedef struct { bool valid; int16_t temp_x10; uint8_t code; bool is_day; int64_t ts; } wd_weather_t;

typedef struct {
    bool phone_connected; bool snapshot_valid; int64_t snapshot_ms;
    char my_name[40]; bool share_location; char transport[8]; int unread; int online_count;
    wd_self_t self;
    wd_person_t people[WD_MAX_PEOPLE]; int n_people;
    wd_poi_t poi[WD_MAX_POI]; int n_poi;
    wd_shape_t *shapes; int n_shapes;                  /* PSRAM */
    wd_item_t items[WD_MAX_ITEMS]; int n_items;
    wd_geofence_t geo;
    wd_nav_t nav; wd_wa_t wa[WD_MAX_WA]; int n_wa; wd_media_t media; wd_quake_t quake;
    bool convoy;                                        /* kullanıcı açar */
    wd_cfg_t cfg;
    int64_t time_ms_at_sync; int64_t sync_epoch_ms; bool time_valid;
    uint32_t rev;                                       /* her değişimde artar; UI yeniden çizer */
    wd_weather_t weather;                               /* Open-Meteo (BLE köprü / Wi-Fi) */
} wd_t;

extern wd_t g_wd;
void wd_init(void);
void wd_cleanup_24h(void);
void wd_lock(void);
void wd_unlock(void);

/* BLE tipleri (docs/BLE_PROTOCOL.md) */
void wd_on_ble(uint8_t type, const uint8_t *body, size_t len);
/* MQTT (Wi-Fi bağımsız mod) tek mesaj: topic'in son iki parçası + JSON gövde */
void wd_on_mqtt(const char *topic, const char *json, size_t len);

/* yardımcılar */
double wd_distance_m(double lat1, double lon1, double lat2, double lon2);
double wd_bearing_deg(double lat1, double lon1, double lat2, double lon2);
void   wd_norm_callsign(const char *in, char *out, size_t n);   /* Client ID üret: TR->ASCII, boşluk '-' */
bool   wd_same_user(const char *a, const char *b);              /* büyük/küçük harf duyarsız */
void   wd_make_client_id(char *out, size_t n, const uint8_t mac[6]);
int64_t wd_now_ms(void);                                        /* epoch ms (senkron değilse 0) */
