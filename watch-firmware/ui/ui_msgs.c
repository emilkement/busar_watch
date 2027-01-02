#include "ui_apps.h"
#include "ui_widgets.h"
#include "ui_nav.h"
#include "power_mgr.h"
#include "watch_data.h"
#include "app_state.h"
#include "audio.h"
#include "ble_link.h"
#include "wifi_mqtt.h"
#include "esp_random.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

extern const char *const WD_QUICK[17];
#define COMPOSER_MAX_CHARS 100       /* MessagingModelTest.COMPOSER_MAX_CHARS: FSK/UI sınırı (MQTT şeması 500'e izin verir) */

/* ---------- toast kuyruğu: bilgi 5 sn, hata 8 sn ---------- */
typedef struct { char t[80]; bool err; } toast_t;
static toast_t s_q[4]; static int s_qn;
static lv_obj_t *s_toast; static lv_timer_t *s_toast_tm;
static void toast_show_next(void);
static void toast_done(lv_timer_t *t)
{
    (void)t; s_toast_tm = NULL;
    if (s_toast) { lv_obj_delete(s_toast); s_toast = NULL; }
    toast_show_next();
}
static void toast_show_next(void)
{
    if (!s_qn || s_toast) return;
    toast_t cur = s_q[0]; memmove(&s_q[0], &s_q[1], (--s_qn) * sizeof(toast_t));
    s_toast = lv_obj_create(lv_layer_top());
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_toast, 280, 40); lv_obj_set_pos(s_toast, SCR_C - 140, 380);
    lv_obj_set_style_radius(s_toast, 0, 0); lv_obj_set_style_pad_all(s_toast, 0, 0);
    lv_obj_set_style_bg_color(s_toast, P->panel, 0); lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_toast, 1, 0); lv_obj_set_style_border_color(s_toast, cur.err ? P->alert : P->ok, 0);
    lv_obj_t *l = w_label(s_toast, &barlow_med_16, cur.err ? P->alert : P->text, cur.t);
    lv_obj_set_width(l, 268); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(l);
    s_toast_tm = lv_timer_create(toast_done, cur.err ? 8000 : 5000, NULL); lv_timer_set_repeat_count(s_toast_tm, 1);
}
void app_toast(const char *text, bool error)
{
    if (s_qn < 4) { snprintf(s_q[s_qn].t, sizeof s_q[s_qn].t, "%s", text); s_q[s_qn].err = error; s_qn++; }
    toast_show_next();
}

/* ---------- gönderim: BLE köprü > Wi-Fi MQTT > hata ---------- */
static bool via_ble(void) { return ble_link_connected() && g_wd.phone_connected; }

void app_send_quick(const char *target, int id)
{
    if (id < 0 || id > 16) return;
    if (via_ble()) {                                   /* Apple Watch ile aynı: ön ayar => uyarı/özel mesaj komutu */
        char j[160]; snprintf(j, sizeof j, "{\"cmd\":\"alert\",\"target\":\"%s\",\"preset\":%d,\"critical\":%s}", target ? target : "", id, (target && *target) ? "false" : "false");
        if (ble_link_command(j) >= 0) { app_toast("G\xC3\xB6nderiliyor\xE2\x80\xA6", false); return; }
    }
    if (mqtt_connected() && mqtt_send_quick(target, id)) { app_toast("G\xC3\xB6nderildi", false); return; }
    app_toast("Ba\xC4\x9Flant\xC4\xB1 yok: g\xC3\xB6nderilemedi", true);
}
void app_send_chat(const char *target, const char *text)
{
    char t[COMPOSER_MAX_CHARS * 4 + 1]; snprintf(t, sizeof t, "%s", text);
    /* 100 KARAKTER (bayt değil): UTF-8 sınırında kes */
    int chars = 0; size_t i = 0; while (t[i] && chars < COMPOSER_MAX_CHARS) { unsigned char c = (unsigned char)t[i]; i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; chars++; } t[i] = 0;
    if (!t[0]) return;
    if (via_ble()) {
        char j[COMPOSER_MAX_CHARS * 6 + 80]; char esc[COMPOSER_MAX_CHARS * 5]; size_t o = 0;
        for (size_t k = 0; t[k] && o + 3 < sizeof esc; k++) { if (t[k] == '"' || t[k] == '\\') esc[o++] = '\\'; if ((unsigned char)t[k] >= 0x20) esc[o++] = t[k]; } esc[o] = 0;
        snprintf(j, sizeof j, "{\"cmd\":\"chat\",\"target\":\"%s\",\"text\":\"%s\"}", target ? target : "", esc);
        if (ble_link_command(j) >= 0) { app_toast("G\xC3\xB6nderiliyor\xE2\x80\xA6", false); return; }
    }
    if (mqtt_connected() && mqtt_send_chat(target, t)) { app_toast("G\xC3\xB6nderildi", false); return; }
    app_toast("Ba\xC4\x9Flant\xC4\xB1 yok: g\xC3\xB6nderilemedi", true);
}
void app_send_ack(const char *alert_id)
{
    const char *aid = strncmp(alert_id, "r:alert:", 8) == 0 ? alert_id + 8 : alert_id;
    if (via_ble()) {
        char j[120]; snprintf(j, sizeof j, "{\"cmd\":\"ack\",\"alertId\":\"%s\"}", aid);
        if (ble_link_command(j) >= 0) return;
    }
    if (mqtt_connected() && mqtt_send_ack(aid)) return;
    app_toast("ACK g\xC3\xB6nderilemedi", true);
}

/* ---------- ✓ / ✓✓ (fontta yok: çizim) ---------- */
static void draw_tick(lv_obj_t *p, int x, int y, int tick, lv_color_t c)
{
    static lv_point_precise_t a[3] = { {0, 7}, {4, 11}, {12, 1} };
    int n = tick == TK_DELIVERED || tick == TK_ACKED ? 2 : tick == TK_SENT ? 1 : 0;
    for (int i = 0; i < n; i++) {
        lv_obj_t *ln = lv_line_create(p); lv_line_set_points(ln, a, 3);
        lv_obj_set_style_line_width(ln, 2, 0); lv_obj_set_style_line_color(ln, tick == TK_ACKED ? P->ok : c, 0);
        lv_obj_set_pos(ln, x + i * 7, y);
    }
    if (tick == TK_PENDING) { lv_obj_t *d = w_label(p, &barlow_bold_16, c, "\xE2\x80\xA2"); lv_obj_set_pos(d, x + 2, y - 4); }
}

static void hhmm(int64_t ts, char *b, size_t n)
{
    if (!ts) { snprintf(b, n, "--:--"); return; }
    time_t t = (time_t)(ts / 1000); struct tm tm; localtime_r(&t, &tm); snprintf(b, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

/* ---------- alıcı + hazır mesaj seçimi ---------- */
static char s_target[24];
static void preset_cb(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    app_send_quick(s_target, id); ui_nav_go_app(1);
}
static void ptt_cb(lv_event_t *e) { (void)e; ui_nav_go_app(20); }          /* 20: PTT (sesli not -> sohbet) */

static lv_obj_t *build_presets(void)
{
    lv_obj_t *s = w_screen();
    char h[48]; snprintf(h, sizeof h, "\xE2\x86\x92 %s", s_target[0] ? s_target : "Herkes");
    /* "→" fontta yok: oku çiz, adı Bold ile yaz */
    lv_obj_t *l = w_label_at(s, &barlow_bold_20, P->accent, h + 4, SCR_C + 10, 22);
    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, 330, 340); lv_obj_set_pos(box, SCR_C - 165, 62);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0); lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_t *p = w_tile(box, 0, 0, 330, 48, "SESL\xC4\xB0 / \xC3\x96ZEL MESAJ (PTT)", true); lv_obj_add_event_cb(p, ptt_cb, LV_EVENT_CLICKED, NULL);
    for (int i = 0; i < 17; i++) {
        lv_obj_t *t = w_tile(box, 0, 54 + i * 52, 330, 46, "", false); lv_obj_delete(lv_obj_get_child(t, 0));
        char n[4]; snprintf(n, sizeof n, "%d", i);
        w_label_at(t, &barlow_bold_20, i == 16 ? P->alert : P->dim, n, 24, 10);
        lv_obj_t *m = w_label(t, &barlow_med_20, i == 16 ? P->alert : P->text, WD_QUICK[i]); lv_obj_set_pos(m, 52, 10);
        lv_obj_add_event_cb(t, preset_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    (void)l; return s;
}

typedef struct { char name[24]; bool online; int64_t ts; } cand_t;
static cand_t s_cand[WD_MAX_PEOPLE + 1]; static int s_nc;
static void cand_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    snprintf(s_target, sizeof s_target, "%s", i < 0 ? "" : s_cand[i].name);
    ui_nav_go_app(21);                                   /* 21: hazır mesaj seçimi */
}
static lv_obj_t *build_recipients(void)
{
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, "KİME?", SCR_C, 26);
    s_nc = 0; int64_t now = wd_now_ms();
    wd_lock();
    for (int pass = 0; pass < 2; pass++)                 /* çevrimiçi (5 dk) önce; yalnız son 24 saat */
        for (int i = 0; i < g_wd.n_people && s_nc < WD_MAX_PEOPLE; i++) {
            wd_person_t *p = &g_wd.people[i];
            bool on = now ? (p->ts && now - p->ts < 5 * 60 * 1000) : p->online;
            if (now && p->ts && now - p->ts > 24LL * 3600 * 1000) continue;
            if ((pass == 0) != on) continue;
            snprintf(s_cand[s_nc].name, 24, "%s", p->name); s_cand[s_nc].online = on; s_cand[s_nc++].ts = p->ts;
        }
    wd_unlock();
    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, 320, 340); lv_obj_set_pos(box, SCR_C - 160, 62);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0); lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_t *all = w_tile(box, 0, 0, 320, 48, "HERKES", true); lv_obj_add_event_cb(all, cand_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    for (int i = 0; i < s_nc; i++) {
        lv_obj_t *t = w_tile(box, 0, 54 + i * 52, 320, 46, "", false); lv_obj_delete(lv_obj_get_child(t, 0));
        lv_obj_t *d = lv_obj_create(t); lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(d, 10, 10); lv_obj_set_pos(d, 14, 18); lv_obj_set_style_radius(d, 0, 0); lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_bg_color(d, s_cand[i].online ? P->ok : P->line, 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_t *n = w_label(t, &barlow_bold_20, P->text, s_cand[i].name); lv_obj_set_pos(n, 36, 10);
        lv_obj_add_event_cb(t, cand_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    return s;
}

/* ---------- mesaj listesi / detay ---------- */
static char s_detail_id[32];
static void item_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    wd_lock(); snprintf(s_detail_id, sizeof s_detail_id, "%s", g_wd.items[i].id); g_wd.unread = 0; wd_unlock();
    ui_nav_go_app(22);
}
static void compose_cb(lv_event_t *e) { (void)e; ui_nav_go_app(23); }

lv_obj_t *ui_msgs_build(void)
{
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, "MESAJLAR", SCR_C, 24);
    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, 340, 296); lv_obj_set_pos(box, SCR_C - 170, 56);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0); lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    wd_lock();
    if (!g_wd.n_items) w_label_at(box, &barlow_med_20, P->dim, "Mesaj yok", 170, 100);
    for (int i = 0; i < g_wd.n_items; i++) {
        wd_item_t *it = &g_wd.items[i];
        lv_obj_t *t = w_tile(box, 0, i * 70, 340, 64, "", false); lv_obj_delete(lv_obj_get_child(t, 0));
        lv_color_t bar = it->kind == WI_ALERT ? P->alert : it->kind == WI_ACK ? P->ok : it->kind == WI_QUICK ? P->accent : it->kind == WI_DM ? P->text : P->dim;
        lv_obj_t *b = lv_obj_create(t); lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(b, 4, 64); lv_obj_set_pos(b, 0, 0); lv_obj_set_style_radius(b, 0, 0); lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_bg_color(b, bar, 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_t *nm = w_label(t, &barlow_bold_16, bar, it->mine ? "Ben" : it->sender); lv_obj_set_pos(nm, 14, 4); lv_obj_set_width(nm, 180); lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        char hm[8]; hhmm(it->ts, hm, sizeof hm); lv_obj_t *tm = w_label(t, &barlow_bold_20, P->dim, hm); lv_obj_align(tm, LV_ALIGN_TOP_RIGHT, -8, 2);
        lv_obj_t *tx = w_label(t, &barlow_med_16, P->text, it->text); lv_obj_set_pos(tx, 14, 28); lv_obj_set_width(tx, 280); lv_label_set_long_mode(tx, LV_LABEL_LONG_DOT); lv_obj_set_height(tx, 20);
        if (it->mine) draw_tick(t, 312, 36, it->tick, P->dim);
        lv_obj_add_event_cb(t, item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    wd_unlock();
    lv_obj_t *c = w_tile(s, SCR_C - 100, 364, 200, 44, "YENİ MESAJ", true); lv_obj_add_event_cb(c, compose_cb, LV_EVENT_CLICKED, NULL);
    return s;
}

static void ack_btn_cb(lv_event_t *e)
{
    app_send_ack(s_detail_id); audio_double_beep();
    wd_lock(); for (int i = 0; i < g_wd.n_items; i++) if (!strcmp(g_wd.items[i].id, s_detail_id)) g_wd.items[i].acked = true; wd_unlock();
    ui_nav_go_app(1); (void)e;
}
static void reply_btn_cb(lv_event_t *e)
{
    wd_lock(); for (int i = 0; i < g_wd.n_items; i++) if (!strcmp(g_wd.items[i].id, s_detail_id)) snprintf(s_target, sizeof s_target, "%s", g_wd.items[i].sender); wd_unlock();
    ui_nav_go_app(21); (void)e;
}
static lv_obj_t *build_detail(void)
{
    lv_obj_t *s = w_screen(); wd_item_t it; bool found = false;
    wd_lock(); for (int i = 0; i < g_wd.n_items; i++) if (!strcmp(g_wd.items[i].id, s_detail_id)) { it = g_wd.items[i]; found = true; } wd_unlock();
    if (!found) { w_label_at(s, &barlow_med_20, P->dim, "Mesaj bulunamad\xC4\xB1", SCR_C, 200); return s; }
    w_label_at(s, &barlow_bold_28, it.kind == WI_ALERT ? P->alert : P->text, it.mine ? "Ben" : it.sender, SCR_C, 40);
    char hm[8]; hhmm(it.ts, hm, sizeof hm); w_label_at(s, &barlow_bold_20, P->dim, hm, SCR_C, 84);
    lv_obj_t *t = w_label(s, &barlow_med_20, P->text, it.text); lv_obj_set_width(t, 300); lv_obj_set_pos(t, SCR_C - 150, 130);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    if (it.needs_ack && !it.acked) { lv_obj_t *b = w_tile(s, SCR_C - 120, 290, 240, 52, "ANLA\xC5\x9EILDI", true); lv_obj_set_style_border_color(b, P->ok, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), P->ok, 0); lv_obj_add_event_cb(b, ack_btn_cb, LV_EVENT_CLICKED, NULL); }
    if (!it.mine) { lv_obj_t *r = w_tile(s, SCR_C - 120, 350, 240, 46, "YANITLA", false); lv_obj_add_event_cb(r, reply_btn_cb, LV_EVENT_CLICKED, NULL); }
    return s;
}

lv_obj_t *ui_msgs_dispatch(int id)       /* ui_nav'dan: 20..23 alt ekranları */
{
    switch (id) {
    case 20: return ui_ptt_build("note", "", s_target);
    case 21: return build_presets();
    case 22: return build_detail();
    case 23: return build_recipients();
    }
    return ui_msgs_build();
}

/* ---------- tam ekran ve ana ekran bildirimleri ---------- */
static lv_obj_t *s_ov;
static char s_ov_id[32];
static int s_ov_app = -1;
static bool s_ov_autoclose = false;
static uint32_t s_ov_t0 = 0;
static char s_shown[8][32];
static int s_nshown;
static char s_seen_sar[WD_MAX_ITEMS][32];
static int s_n_seen_sar;
static bool s_sar_primed;
static char s_seen_wa[32][16];
static int s_n_seen_wa;
static bool s_wa_primed;

static bool was_shown(const char *id) { int n = s_nshown < 8 ? s_nshown : 8; for (int i = 0; i < n; i++) if (!strcmp(s_shown[i], id)) return true; return false; }
static void mark_shown(const char *id) { snprintf(s_shown[s_nshown % 8], 32, "%s", id); s_nshown++; if (s_nshown > 1000) s_nshown = 8; }
static bool sar_seen(const char *id) { int n = s_n_seen_sar < WD_MAX_ITEMS ? s_n_seen_sar : WD_MAX_ITEMS; for (int i = 0; i < n; i++) if (!strcmp(s_seen_sar[i], id)) return true; return false; }
static void sar_mark(const char *id) { if (!id || !id[0] || sar_seen(id)) return; snprintf(s_seen_sar[s_n_seen_sar % WD_MAX_ITEMS], 32, "%s", id); s_n_seen_sar++; if (s_n_seen_sar > 4000) s_n_seen_sar = WD_MAX_ITEMS; }
static bool wa_seen(const char *id) { int n = s_n_seen_wa < 32 ? s_n_seen_wa : 32; for (int i = 0; i < n; i++) if (!strcmp(s_seen_wa[i], id)) return true; return false; }
static void wa_mark(const char *id) { if (!id || !id[0] || wa_seen(id)) return; snprintf(s_seen_wa[s_n_seen_wa % 32], 16, "%s", id); s_n_seen_wa++; if (s_n_seen_wa > 3200) s_n_seen_wa = 32; }
static void wa_key(const wd_wa_t *w, char out[16]) { uint32_t h=2166136261u; const unsigned char *p; for(p=(const unsigned char*)w->id;*p;p++){h^=*p;h*=16777619u;} h^=124u;h*=16777619u; uint64_t ts=(uint64_t)w->ts; for(int i=0;i<8;i++){h^=(uint8_t)(ts>>(i*8));h*=16777619u;} h^=124u;h*=16777619u; for(p=(const unsigned char*)w->from;*p;p++){h^=*p;h*=16777619u;} h^=124u;h*=16777619u; for(p=(const unsigned char*)w->text;*p;p++){h^=*p;h*=16777619u;} snprintf(out,16,"%08lx",(unsigned long)h); }

static void ov_close(void) { if (s_ov) { lv_obj_delete(s_ov); s_ov = NULL; } s_ov_app = -1; s_ov_autoclose = false; audio_alarm(false); }
static void ov_ack_cb(lv_event_t *e) { lv_event_stop_bubbling(e); app_send_ack(s_ov_id); audio_double_beep(); ov_close(); }
static void ov_close_cb(lv_event_t *e) { lv_event_stop_bubbling(e); wd_lock(); g_wd.quake.pending = false; wd_unlock(); ov_close(); }
static void ov_dismiss_cb(lv_event_t *e) { lv_event_stop_bubbling(e); ov_close(); }
static void ov_open_cb(lv_event_t *e)
{
    (void)e;
    int app = s_ov_app;
    if (app == 4) { wd_lock(); g_wd.quake.pending = false; wd_unlock(); }
    ov_close();
    if (app >= 0) ui_nav_go_app(app);
}
static void ov_gest_cb(lv_event_t *e)
{
    (void)e;
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    if (lv_indev_get_gesture_dir(in) == LV_DIR_RIGHT) {
        lv_indev_wait_release(in);
        if (s_ov_app == 4) { wd_lock(); g_wd.quake.pending = false; wd_unlock(); }
        ov_close();
        ui_nav_go_face();
    }
}
static lv_obj_t *ov_base(void)
{
    lv_obj_t *o = lv_obj_create(lv_layer_sys());
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, SCR_W, SCR_W); lv_obj_set_style_radius(o, 0, 0); lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 8, 0); lv_obj_set_style_border_color(o, P->alert, 0);
    lv_obj_add_event_cb(o, ov_open_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(o, ov_gest_cb, LV_EVENT_GESTURE, NULL);
    return o;
}
static void ov_banner(int app, lv_color_t border, const char *hdr, const char *sender, const char *body)
{
    pm_wake();
    lv_obj_t *o = lv_obj_create(lv_layer_sys());
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, 390, 260); lv_obj_center(o);
    lv_obj_set_style_radius(o, 22, 0); lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 4, 0); lv_obj_set_style_border_color(o, border, 0);
    lv_obj_add_event_cb(o, ov_open_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(o, ov_gest_cb, LV_EVENT_GESTURE, NULL);

    lv_obj_t *h = w_label(o, &barlow_bold_16, border, hdr);
    lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_t *sn = w_label(o, &barlow_bold_20, P->text, sender && sender[0] ? sender : "-");
    lv_obj_set_width(sn, 340); lv_label_set_long_mode(sn, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(sn, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(sn, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_t *tx = w_label(o, &barlow_med_20, P->text, body ? body : "");
    lv_obj_set_width(tx, 340); lv_obj_set_height(tx, 108); lv_label_set_long_mode(tx, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(tx, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(tx, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_t *c = w_tile(o, 125, 196, 140, 44, "KAPAT", true);
    lv_obj_add_event_cb(c, ov_dismiss_cb, LV_EVENT_CLICKED, NULL);

    s_ov = o; s_ov_app = app; s_ov_autoclose = true; s_ov_t0 = lv_tick_get();
    if (!audio_muted()) audio_double_beep();
}
void ui_overlay_poll(void)
{
    if (s_ov) {
        if (s_ov_autoclose && lv_tick_elaps(s_ov_t0) >= 12000u) ov_close();
        return;
    }
    int64_t now = wd_now_ms();
    wd_lock();
    /* 1) deprem M >= esik */
    if (g_wd.quake.pending && g_wd.quake.mag >= g_wd.cfg.quake_min) {
        wd_quake_t q = g_wd.quake; bool self = g_wd.self.valid; double la = g_wd.self.lat, lo = g_wd.self.lon; wd_unlock();
        pm_wake(); s_ov = ov_base(); s_ov_app = 4; s_ov_autoclose = false;
        char m[16]; snprintf(m, sizeof m, "M%.1f", q.mag);
        w_label_at(s_ov, &barlow_bold_20, P->alert, "DEPREM UYARISI", SCR_C, 34);
        w_label_at(s_ov, &gunplay_72, P->text, m, SCR_C, 66);
        lv_obj_t *pl = w_label(s_ov, &barlow_bold_20, P->text, q.place); lv_obj_set_width(pl, 300); lv_obj_set_pos(pl, SCR_C - 150, 160);
        lv_obj_set_style_text_align(pl, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(pl, LV_LABEL_LONG_DOT); lv_obj_set_height(pl, 28);
        char b[80]; time_t tt = (time_t)(q.ts / 1000); struct tm tm; localtime_r(&tt, &tm);
        snprintf(b, sizeof b, "%02d:%02d  %s", tm.tm_hour, tm.tm_min, q.src);
        w_label_at(s_ov, &barlow_bold_20, P->dim, b, SCR_C, 200);
        if (q.depth >= 0) { snprintf(b, sizeof b, "DERINLIK %.0f KM", q.depth); w_label_at(s_ov, &barlow_bold_20, P->text, b, SCR_C, 234); }
        if (self) { snprintf(b, sizeof b, "%d KM  %03d\xC2\xB0", (int)(wd_distance_m(la, lo, q.lat, q.lon) / 1000), (int)wd_bearing_deg(la, lo, q.lat, q.lon)); w_label_at(s_ov, &barlow_bold_28, P->accent, b, SCR_C, 272); }
        lv_obj_t *c = w_tile(s_ov, SCR_C - 100, 350, 200, 50, "KAPAT", true); lv_obj_add_event_cb(c, ov_close_cb, LV_EVENT_CLICKED, NULL);
        audio_alarm(true);
        return;
    }
    /* 2) onay bekleyen gelen SAR uyarisi */
    for (int i = 0; i < g_wd.n_items; i++) {
        wd_item_t *it = &g_wd.items[i];
        if (it->kind == WI_ALERT && it->needs_ack && !it->acked && !it->mine && !was_shown(it->id)) {
            wd_item_t c = *it; wd_unlock();
            mark_shown(c.id); sar_mark(c.id); snprintf(s_ov_id, sizeof s_ov_id, "%s", c.id);
            pm_wake(); s_ov = ov_base(); s_ov_app = 1; s_ov_autoclose = false;
            w_label_at(s_ov, &barlow_bold_28, P->alert, c.critical ? "KR\xC4\xB0T\xC4\xB0K UYARI" : "UYARI", SCR_C, 44);
            w_label_at(s_ov, &barlow_bold_20, P->text, c.sender, SCR_C, 96);
            lv_obj_t *t = w_label(s_ov, &barlow_med_20, P->text, c.text); lv_obj_set_width(t, 300); lv_obj_set_pos(t, SCR_C - 150, 140);
            lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(t, LV_LABEL_LONG_DOT); lv_obj_set_height(t, 120);
            lv_obj_t *b = w_tile(s_ov, SCR_C - 120, 310, 240, 60, "ANLA\xC5\x9EILDI", true);
            lv_obj_set_style_border_color(b, P->alert, 0); lv_obj_set_style_text_color(lv_obj_get_child(b, 0), P->alert, 0);
            lv_obj_add_event_cb(b, ov_ack_cb, LV_EVENT_CLICKED, NULL);
            if (!audio_muted()) audio_alarm(true);
            return;
        }
    }
    /* 3) yeni SAR RadioMAP mesaj / normal uyari */
    int best_sar = -1; int64_t best_sar_ts = -1;
    for (int i = 0; i < g_wd.n_items; i++) {
        wd_item_t *it = &g_wd.items[i];
        if (it->mine || it->kind == WI_ACK || !it->id[0] || sar_seen(it->id)) continue;
        bool old_msg = (now > 0 && it->ts > 0 && (now - it->ts > 120000));
        if ((!s_sar_primed && now == 0 && g_wd.snapshot_valid) || old_msg) { sar_mark(it->id); continue; }
        if (it->ts >= best_sar_ts) { best_sar_ts = it->ts; best_sar = i; }
    }
    if (g_wd.snapshot_valid || now > 0) s_sar_primed = true;
    if (best_sar >= 0) {
        wd_item_t c = g_wd.items[best_sar];
        for (int i = 0; i < g_wd.n_items; i++) {
            wd_item_t *it = &g_wd.items[i];
            if (!it->mine && it->id[0] && !(it->needs_ack && !it->acked)) sar_mark(it->id);
        }
        wd_unlock();
        ov_banner(1, c.kind == WI_ALERT ? P->alert : P->accent,
                  c.kind == WI_ALERT ? "SAR UYARI" : "SAR RADIOMAP", c.sender, c.text);
        return;
    }
    /* 4) yeni WhatsApp mesaji */
    int best_wa = -1; int64_t best_wa_ts = -1; char best_wa_k[16] = { 0 };
    for (int i = 0; i < g_wd.n_wa; i++) { wd_wa_t *w = &g_wd.wa[i]; char k[16]; wa_key(w, k); if (!k[0] || wa_seen(k)) continue; bool old_msg = (now > 0 && w->ts > 0 && (now - w->ts > (s_wa_primed ? 600000 : 120000))); if ((!s_wa_primed && now == 0 && g_wd.snapshot_valid) || old_msg) { wa_mark(k); continue; } if (w->ts >= best_wa_ts) { best_wa_ts = w->ts; best_wa = i; snprintf(best_wa_k, sizeof best_wa_k, "%s", k); } }
    if (g_wd.snapshot_valid || now > 0) s_wa_primed = true;
    if (best_wa >= 0) { wd_wa_t c = g_wd.wa[best_wa]; wa_mark(best_wa_k); wd_unlock(); ov_banner(12, lv_color_hex(0x22C55E), "WHATSAPP", c.from, c.text); return; }
    wd_unlock();
        ov_banner(12, lv_color_hex(0x22C55E), "WHATSAPP", c.from, c.text);
        return;
    }
    wd_unlock();
}
