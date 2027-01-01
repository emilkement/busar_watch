#include "wifi_mqtt.h"
#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_crt_bundle.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "app_state.h"
#include "ble_link.h"
#include "watch_data.h"
#include "ui_apps.h"
#include "esp_mac.h"

static const char *TAG = "mqtt";
static esp_mqtt_client_handle_t s_cli;
static volatile bool s_conn, s_wifi_up, s_started, s_auto_connect;
static bool s_wifi_inited;
static bool s_wifi_init_failed;
static char s_cid[64], s_user[48], s_base[160], s_uri[100];
static char s_pass[64];
static uint32_t s_seq;

bool mqtt_connected(void) { return s_conn; }

static void nvs_load_wifi(char *ssid, size_t ss, char *pass, size_t ps)
{
    if (!ssid || ss == 0) return;
    ssid[0] = '\0';
    if (pass && ps > 0) pass[0] = '\0';
    nvs_handle_t h;
    if (nvs_open("busar_wifi", NVS_READONLY, &h) != ESP_OK) return;
    size_t sn = ss;
    if (nvs_get_str(h, "ssid", ssid, &sn) != ESP_OK) ssid[0] = '\0';
    if (pass && ps > 0 && ssid[0]) {
        size_t pn = ps;
        if (nvs_get_str(h, "pass", pass, &pn) != ESP_OK) pass[0] = '\0';
    }
    nvs_close(h);
}

static void ops(char *o, size_t n) { snprintf(o, n, "%s", g_wd.cfg.ops[0] ? g_wd.cfg.ops : "genel"); }
static bool pub(const char *type, const char *item, const char *json, int qos, int retain)
{
    if (!s_conn) return false;
    char t[220];
    if (item && item[0]) snprintf(t, sizeof t, "%s/%s/%s", s_base, type, item);
    else snprintf(t, sizeof t, "%s/%s", s_base, type);
    return esp_mqtt_client_publish(s_cli, t, json, 0, qos, retain) >= 0;
}
static void jesc(char *o, size_t cap, const char *s)
{
    size_t k = 0;
    for (; *s && k + 7 < cap; s++) {
        if (*s == '"' || *s == '\\') o[k++] = '\\';
        if ((uint8_t)*s >= 0x20) o[k++] = *s;
    }
    o[k] = 0;
}

static void status_pub(const char *st, int retain)
{
    char j[200]; char me[80]; jesc(me, sizeof me, g_wd.cfg.callsign);
    snprintf(j, sizeof j, "{\"v\":1,\"type\":\"status\",\"id\":\"st\",\"sender\":\"%s\",\"ts\":%lld,\"st\":\"%s\",\"plat\":\"watch\"}",
             me, (long long)wd_now_ms(), st);
    pub("status", "", j, 1, retain);
}

static void on_mqtt(void *a, esp_event_base_t b, int32_t id, void *d)
{
    (void)a; (void)b; esp_mqtt_event_handle_t e = d;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED: {
        s_conn = true; g_live.mqtt = true; char f[160]; char o[48]; ops(o, sizeof o);
        snprintf(f, sizeof f, "sektor/v1/ops/%s/u/+/#", o); esp_mqtt_client_subscribe(s_cli, f, 1);
        status_pub("online", 1); ESP_LOGI(TAG, "baglandi"); break; }
    case MQTT_EVENT_DISCONNECTED: s_conn = false; g_live.mqtt = false; break;
    case MQTT_EVENT_DATA:
        if (e->current_data_offset == 0 && e->data_len == e->total_data_len) {
            char t[200]; int tl = e->topic_len < 199 ? e->topic_len : 199;
            memcpy(t, e->topic, (size_t)tl); t[tl] = 0;
            wd_on_mqtt(t, e->data, e->data_len);
        }
        break;
    default: break;
    }
}

static void on_wifi(void *a, esp_event_base_t b, int32_t id, void *d)
{
    (void)a; (void)d;
    if (b == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_auto_connect) esp_wifi_connect();
    } else if (b == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_wifi_up = false; g_live.wifi = false;
        if (s_started && s_auto_connect) esp_wifi_connect();
    } else if (b == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_wifi_up = true; g_live.wifi = true;
    }
}

void mqtt_init(void)
{
    if (s_wifi_inited || s_wifi_init_failed) return;
    esp_err_t e = esp_netif_init();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init hata: %s (0x%x)", esp_err_to_name(e), (unsigned)e);
        return;
    }
    e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event_loop hata: %s (0x%x)", esp_err_to_name(e), (unsigned)e);
        return;
    }
    if (!esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
        esp_netif_create_default_wifi_sta();
    }
    wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
    c.static_rx_buf_num = 4;
    c.dynamic_rx_buf_num = 8;
    c.rx_ba_win = 4;
    c.ampdu_rx_enable = 0;
    c.ampdu_tx_enable = 0;
    ESP_LOGI(TAG, "wifi_init oncesi: free_int=%lu largest_int=%u dma=%u psram=%u",
             (unsigned long)esp_get_free_internal_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    e = esp_wifi_init(&c);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        s_wifi_init_failed = true; ESP_LOGE(TAG, "esp_wifi_init hata: %s (0x%x) - tekrar denenmeyecek", esp_err_to_name(e), (unsigned)e);
        return;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    s_wifi_inited = true;
    ESP_LOGI(TAG, "Wi-Fi surucusu hazir");
}

static void start(void)
{
    if (!s_wifi_inited) mqtt_init();
    if (!s_wifi_inited) return;

    char ssid[33] = { 0 }, pass[65] = { 0 };
    if (g_wd.cfg.ssid[0]) {
        strncpy(ssid, g_wd.cfg.ssid, 32);
        strncpy(pass, g_wd.cfg.wpass, 64);
    } else {
        nvs_load_wifi(ssid, sizeof ssid, pass, sizeof pass);
    }

    esp_wifi_set_mode(WIFI_MODE_STA);
    if (ssid[0]) {
        wifi_config_t w = { 0 };
        strncpy((char *)w.sta.ssid, ssid, 32);
        strncpy((char *)w.sta.password, pass, 64);
        esp_wifi_set_config(WIFI_IF_STA, &w);
        s_auto_connect = true;
    } else {
        s_auto_connect = false;
    }
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    s_started = true;
    esp_err_t e = esp_wifi_start();
    if (e != ESP_OK && e != ESP_ERR_WIFI_NOT_STOPPED) {
        ESP_LOGE(TAG, "esp_wifi_start hata: %s (0x%x)", esp_err_to_name(e), (unsigned)e);
        s_started = false;
    }
}

static void stop(void)
{
    if (!s_started) return;
    mqtt_shutdown();
    s_started = false;
    s_auto_connect = false;
    esp_wifi_stop();
    s_wifi_up = false;
    g_live.wifi = false;
}

static void ensure_client(void)
{
    if (s_cli || !s_wifi_up) return;
    wd_cfg_t *c = &g_wd.cfg;
    if (!c->mhost[0] || !c->muser[0]) return;           /* MQTT kimlik bilgisi henuz yok */
    char o[48]; ops(o, sizeof o);
    char norm[48]; wd_norm_callsign(c->callsign, norm, sizeof norm);
    uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_STA); wd_make_client_id(s_cid, sizeof s_cid, mac);
    snprintf(s_base, sizeof s_base, "sektor/v1/ops/%s/u/%s", o, s_cid);
    snprintf(s_uri, sizeof s_uri, "mqtts://%s:%d", c->mhost, c->mport ? c->mport : 8883);
    snprintf(s_user, sizeof s_user, "%s", c->muser); snprintf(s_pass, sizeof s_pass, "%s", c->mpass);
    char lwt_t[220], lwt[160]; snprintf(lwt_t, sizeof lwt_t, "%s/status", s_base);
    snprintf(lwt, sizeof lwt, "{\"v\":1,\"type\":\"status\",\"id\":\"st\",\"sender\":\"%s\",\"ts\":0,\"st\":\"offline\",\"plat\":\"watch\"}", s_cid);
    esp_mqtt_client_config_t mc = {
        .broker.address.uri = s_uri, .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = s_user, .credentials.client_id = s_cid, .credentials.authentication.password = s_pass,
        .session.last_will = { .topic = lwt_t, .msg = lwt, .qos = 1, .retain = 1 }, .session.keepalive = 45,
        .network.reconnect_timeout_ms = 5000,
    };
    s_cli = esp_mqtt_client_init(&mc); if (!s_cli) return;
    esp_mqtt_client_register_event(s_cli, ESP_EVENT_ANY_ID, on_mqtt, NULL); esp_mqtt_client_start(s_cli);
}

void mqtt_policy_poll(void)
{
    if (!s_wifi_inited) mqtt_init();
    bool phone = ble_link_connected(), want;
    switch (g_set.wifi_mode) { case 1: want = true; break; case 2: want = false; break; default: want = !phone; }
    if (want && !s_started) start();
    if (!want && s_started) stop();
    if (s_started) ensure_client();
}

void mqtt_shutdown(void)
{
    if (!s_cli) return;
    if (s_conn) status_pub("offline", 1);
    esp_mqtt_client_stop(s_cli); esp_mqtt_client_destroy(s_cli); s_cli = NULL; s_conn = false; g_live.mqtt = false;
}

static void common(char *j, size_t n, const char *type, const char *id, const char *rest)
{
    char me[80]; jesc(me, sizeof me, g_wd.cfg.callsign);
    snprintf(j, n, "{\"v\":1,\"type\":\"%s\",\"id\":\"%s\",\"sender\":\"%s\",\"ts\":%lld,%s}",
             type, id, me, (long long)wd_now_ms(), rest);
}
bool mqtt_send_quick(const char *target, int id)
{
    char t[60], r[100], j[300], iid[24]; jesc(t, sizeof t, target ? target : "");
    snprintf(iid, sizeof iid, "w%lu", (unsigned long)(++s_seq)); snprintf(r, sizeof r, "\"target\":\"%s\",\"msgId\":%d", t, id);
    common(j, sizeof j, "msg", iid, r); return pub("msg", iid, j, 1, 0);
}
bool mqtt_send_chat(const char *target, const char *text)
{
    char t[60], x[260], r[360], j[560], iid[24]; jesc(t, sizeof t, target ? target : ""); jesc(x, sizeof x, text);
    snprintf(iid, sizeof iid, "w%lu", (unsigned long)(++s_seq)); snprintf(r, sizeof r, "\"target\":\"%s\",\"text\":\"%s\"", t, x);
    common(j, sizeof j, "chat", iid, r); return pub("chat", iid, j, 1, 0);
}
bool mqtt_send_ack(const char *alert_id)
{
    char a[60], r[140], j[320], iid[24]; jesc(a, sizeof a, alert_id);
    snprintf(iid, sizeof iid, "w%lu", (unsigned long)(++s_seq)); snprintf(r, sizeof r, "\"alertId\":\"%s\",\"target\":\"\",\"note\":\"\"", a);
    common(j, sizeof j, "ack", iid, r); return pub("ack", iid, j, 1, 0);
}
void mqtt_publish_pos(void)
{
    if (!s_conn || !g_wd.self.valid) return;
    char r[180], j[360];
    snprintf(r, sizeof r, "\"lat\":%.7f,\"lon\":%.7f,\"spd\":%.1f,\"alt\":%.0f,\"hdg\":%.0f,\"bat\":%d",
             g_wd.self.lat, g_wd.self.lon, g_wd.self.spd, g_wd.self.alt, g_wd.self.hdg, (int)g_live.bat_pct);
    common(j, sizeof j, "pos", "pos", r); pub("pos", "", j, 0, 0);
}
