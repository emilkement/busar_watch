/* Saat = GATT sunucusu (peripheral). Telefon bağlanır; çerçeveler docs/BLE_PROTOCOL.md. */
#include "ble_link.h"
#include "ble_frame.h"
#include "watch_data.h"
#include "app_state.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <stdlib.h>
#include <string.h>

void ble_store_config_init(void);
static const char *TAG = "ble";

/* UUID'ler little-endian bayt dizisi (7f3a000X-5a52-4c4d-b5a4-425553415221) */
#define UUID_BYTES(n) { 0x21,0x52,0x41,0x53,0x55,0x42,0xa4,0xb5,0x4d,0x4c,0x52,0x5a,(n),0x00,0x3a,0x7f }
static const ble_uuid128_t U_SVC  = BLE_UUID128_INIT(UUID_BYTES(0x01));
static const ble_uuid128_t U_RX   = BLE_UUID128_INIT(UUID_BYTES(0x02));
static const ble_uuid128_t U_TX   = BLE_UUID128_INIT(UUID_BYTES(0x03));
static const ble_uuid128_t U_CTRL = BLE_UUID128_INIT(UUID_BYTES(0x04));

static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE, s_tx_h, s_mtu = 23;
static uint8_t s_mac[6];
static char s_name[20];
static bf_rx_t s_rx;
static uint16_t s_seq;
static uint8_t s_own_type;
static int s_cid;
static volatile uint32_t s_last_hb_ms;
static ble_reply_cb_t s_reply_cb;
static SemaphoreHandle_t s_tx_mx;

static uint32_t ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
const uint8_t *ble_link_mac(void) { return s_mac; }
bool ble_link_connected(void) { return s_conn != BLE_HS_CONN_HANDLE_NONE; }
void ble_link_set_reply_cb(ble_reply_cb_t cb) { s_reply_cb = cb; }

static void advertise(void);

/* ---------- gönderim ---------- */
static void emit_frame(const uint8_t *f, size_t n, void *ctx)
{
    (void)ctx;
    for (int tries = 0; tries < 40 && ble_link_connected(); tries++) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(f, n);
        if (!om) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        int rc = ble_gatts_notify_custom(s_conn, s_tx_h, om);
        if (rc == 0) return;
        vTaskDelay(pdMS_TO_TICKS(5));                 /* ENOMEM/BUSY: kısa bekle, tekrar dene */
    }
}

bool ble_link_send(uint8_t type, const uint8_t *body, size_t len)
{
    if (!ble_link_connected()) return false;
    xSemaphoreTake(s_tx_mx, portMAX_DELAY);
    size_t mtu_payload = s_mtu > 23 ? s_mtu - 3 : 20;
    bool ok = bf_send(type, s_seq++, body, len, mtu_payload, emit_frame, NULL);
    xSemaphoreGive(s_tx_mx);
    return ok;
}

int ble_link_command(const char *json)
{
    if (!ble_link_connected() || ms() - s_last_hb_ms > 30000) return -1;
    cJSON *o = cJSON_Parse(json); if (!o) return -1;
    int cid = ++s_cid;
    cJSON_AddNumberToObject(o, "cid", cid);
    char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
    if (!s) return -1;
    bool ok = ble_link_send(0x03, (const uint8_t *)s, strlen(s));
    free(s);
    return ok ? cid : -1;
}

/* ---------- alım ---------- */
static void on_message(uint8_t type, const uint8_t *body, size_t len)
{
    s_last_hb_ms = ms();
    if (type == 0x0F) return;
    if (type == 0x04) {
        char *z = malloc(len + 1); if (!z) return; memcpy(z, body, len); z[len] = 0;
        cJSON *r = cJSON_Parse(z); free(z);
        if (r && s_reply_cb) {
            const cJSON *c = cJSON_GetObjectItemCaseSensitive(r, "cid"), *ok = cJSON_GetObjectItemCaseSensitive(r, "ok");
            const cJSON *e = cJSON_GetObjectItemCaseSensitive(r, "error"), *t = cJSON_GetObjectItemCaseSensitive(r, "text");
            const char *m = cJSON_IsString(e) ? e->valuestring : cJSON_IsString(t) ? t->valuestring : "";
            s_reply_cb(cJSON_IsNumber(c) ? (int)c->valuedouble : -1, cJSON_IsTrue(ok), m);
        }
        cJSON_Delete(r);
        return;
    }
    wd_on_ble(type, body, len);
}

static int rx_cb(uint16_t ch, uint16_t attr, struct ble_gatt_access_ctxt *c, void *arg)
{
    (void)ch; (void)attr; (void)arg;
    if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return 0;
    uint16_t n = OS_MBUF_PKTLEN(c->om);
    uint8_t f[512];
    if (n > sizeof f) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (ble_hs_mbuf_to_flat(c->om, f, sizeof f, &n) != 0) return BLE_ATT_ERR_UNLIKELY;
    uint8_t type; const uint8_t *body; size_t blen;
    if (bf_rx_feed(&s_rx, f, n, ms(), &type, &body, &blen)) on_message(type, body, blen);
    return 0;
}

static int ctrl_cb(uint16_t ch, uint16_t attr, struct ble_gatt_access_ctxt *c, void *arg)
{
    (void)ch; (void)attr; (void)arg;
    uint8_t v[4] = { 1, 0, (uint8_t)(BF_MAX_MSG & 0xFF), (uint8_t)(BF_MAX_MSG >> 8) };
    return os_mbuf_append(c->om, v, sizeof v) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_svc_def GATT[] = {
    { .type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &U_SVC.u, .characteristics = (struct ble_gatt_chr_def[]) {
        { .uuid = &U_RX.u,   .access_cb = rx_cb,   .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC },
        { .uuid = &U_TX.u,   .access_cb = ctrl_cb, .val_handle = &s_tx_h, .flags = BLE_GATT_CHR_F_NOTIFY },
        { .uuid = &U_CTRL.u, .access_cb = ctrl_cb, .flags = BLE_GATT_CHR_F_READ },
        { 0 } } },
    { 0 }
};

/* ---------- GAP ---------- */
static int gap_cb(struct ble_gap_event *e, void *arg)
{
    (void)arg;
    switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (e->connect.status == 0) {
            s_conn = e->connect.conn_handle; s_mtu = 23; s_last_hb_ms = ms();
            ble_gap_security_initiate(s_conn);
            wd_lock(); g_wd.phone_connected = true; g_wd.rev++; wd_unlock();
        } else advertise();
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        wd_lock(); g_wd.phone_connected = false; g_wd.rev++; wd_unlock();
        advertise();
        break;
    case BLE_GAP_EVENT_MTU: s_mtu = e->mtu.value; ESP_LOGI(TAG, "mtu=%u", s_mtu); break;
    case BLE_GAP_EVENT_ADV_COMPLETE: advertise(); break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {     /* eski bonding silinmişse yeniden eşleşmeye izin ver */
        struct ble_gap_conn_desc d; ble_gap_conn_find(e->repeat_pairing.conn_handle, &d); ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY; }
    default: break;
    }
    return 0;
}

static void advertise(void)
{
    struct ble_hs_adv_fields f; memset(&f, 0, sizeof f);
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (uint8_t *)s_name; f.name_len = (uint8_t)strlen(s_name); f.name_is_complete = 1;
    ble_gap_adv_set_fields(&f);
    struct ble_hs_adv_fields sr; memset(&sr, 0, sizeof sr);
    sr.uuids128 = (ble_uuid128_t *)&U_SVC; sr.num_uuids128 = 1; sr.uuids128_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&sr);
    struct ble_gap_adv_params p; memset(&p, 0, sizeof p);
    p.conn_mode = BLE_GAP_CONN_MODE_UND; p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = BLE_GAP_ADV_ITVL_MS(500); p.itvl_max = BLE_GAP_ADV_ITVL_MS(800);   /* düşük güç: ~0.5-0.8 sn */
    int rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &p, gap_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "adv rc=%d", rc);
}

static void on_sync(void)
{
    ble_hs_id_infer_auto(0, &s_own_type);
    ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, s_mac, NULL);
    /* NimBLE MAC'i little-endian verir: ters çevir (okunur son 4 hane için) */
    for (int i = 0; i < 3; i++) { uint8_t t = s_mac[i]; s_mac[i] = s_mac[5 - i]; s_mac[5 - i] = t; }
    snprintf(s_name, sizeof s_name, "BUSAR-W-%02X%02X", s_mac[4], s_mac[5]);
    ble_svc_gap_device_name_set(s_name);
    if (g_set.ble_on) advertise();
}

static void host_task(void *p) { (void)p; nimble_port_run(); nimble_port_freertos_deinit(); }

static void hb_task(void *p)
{
    (void)p;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        if (ble_link_connected()) {
                       char b[40]; snprintf(b, sizeof b, "{\"bat\":%u,\"up\":%lu}", g_live.bat_pct, (unsigned long)(ms() / 1000));
            ble_link_send(0x0F, (const uint8_t *)b, strlen(b));
            if (ms() - s_last_hb_ms > 30000) { ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM); }   /* telefon sessiz: yeniden bağlansın */
        }
    }
}

void ble_link_init(void)
{
    s_tx_mx = xSemaphoreCreateMutex();
    bf_rx_init(&s_rx);
    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.sm_bonding = 1; ble_hs_cfg.sm_sc = 1; ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init(); ble_svc_gatt_init();
    ble_gatts_count_cfg(GATT); ble_gatts_add_svcs(GATT);
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    xTaskCreate(hb_task, "ble_hb", 3072, NULL, 3, NULL);
}

void ble_link_shutdown(void)
{
    ble_gap_adv_stop();
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) { ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM); vTaskDelay(pdMS_TO_TICKS(100)); }
}
