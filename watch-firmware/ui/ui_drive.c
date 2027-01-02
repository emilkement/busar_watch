/* Sürüş / araç konsolu, medya, kamera, WhatsApp, deprem listesi, FSK, bas-konuş ekranı. */
#include "ui_apps.h"
#include "ui_widgets.h"
#include "ui_nav.h"
#include "watch_data.h"
#include "app_state.h"
#include "ble_link.h"
#include "fsk_modem.h"
#include "esp_log.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *TAG = "ui_drive";

static void cmd(const char *json)
{
    if (ble_link_command(json) < 0) app_toast("Telefona ula\xC5\x9F\xC4\xB1lamad\xC4\xB1", true);
}
/* Gunplay'de olmayan karakterleri at, küçük harfi büyüt (m -> M) */
static void gun_safe(const char *in, char *out, size_t n)
{
    size_t o = 0;
    for (; *in && o + 1 < n; in++) { unsigned char c = (unsigned char)*in; if (c >= 0x80) continue; c = (unsigned char)toupper(c);
        if (isdigit(c) || c == ':' || c == '.' || c == '/' || c == '-' || c == '+' || c == '%' || c == 'V' || c == 'M' || (c >= 'A' && c <= 'Z') || c == ' ') out[o++] = (char)c; }
    out[o] = 0;
}

/* ---------- yön oku (canvas) ---------- */
static float arrow_deg(const char *a)
{
    if (!a) return 0;
    if (!strcmp(a, "slight_right")) return 35;
    if (!strcmp(a, "right")) return 90;
    if (!strcmp(a, "sharp_right")) return 135;
    if (!strcmp(a, "uturn")) return 180;
    if (!strcmp(a, "sharp_left")) return -135;
    if (!strcmp(a, "left")) return -90;
    if (!strcmp(a, "slight_left")) return -35;
    return 0;
}
static lv_obj_t *s_arrow_obj; static char s_arrow_kind[16];
static void arrow_draw(lv_event_t *e)
{
    static uint32_t s_n;
    if ((++s_n % 10u) == 1u) ESP_LOGI(TAG, "arrow_draw #%lu kind=%s", (unsigned long)s_n, s_arrow_kind);
    lv_layer_t *l = lv_event_get_layer(e); lv_area_t a; lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
    if (!strcmp(s_arrow_kind, "arrive")) {
        lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.radius = 0; d.bg_opa = LV_OPA_TRANSP; d.border_width = 8; d.border_color = P->ok; d.border_opa = LV_OPA_COVER;
        lv_area_t r = { cx - 40, cy - 40, cx + 40, cy + 40 }; lv_draw_rect(l, &d, &r); return;
    }
    float ang = arrow_deg(s_arrow_kind) * (float)M_PI / 180.0f, s = sinf(ang), c = cosf(ang);
    /* gövde: (0,60)->(0,-5), baş: üçgen (0,-62),(-34,-18),(34,-18); (x,y) döndürülür */
    #define RX(x, y) (cx + (int)((x) * c - (y) * s))
    #define RY(x, y) (cy + (int)((x) * s + (y) * c))
    lv_draw_line_dsc_t ld; lv_draw_line_dsc_init(&ld); ld.color = P->text; ld.width = 16; ld.round_start = 0; ld.round_end = 0;
    ld.p1.x = RX(0, 62); ld.p1.y = RY(0, 62); ld.p2.x = RX(0, -10); ld.p2.y = RY(0, -10); lv_draw_line(l, &ld);
    lv_draw_triangle_dsc_t td; lv_draw_triangle_dsc_init(&td); td.bg_color = P->text; td.bg_opa = LV_OPA_COVER;
    td.p[0].x = RX(0, -66); td.p[0].y = RY(0, -66); td.p[1].x = RX(-38, -14); td.p[1].y = RY(-38, -14); td.p[2].x = RX(38, -14); td.p[2].y = RY(38, -14);
    lv_draw_triangle(l, &td);
}
static void drive_tick(lv_timer_t *t)
{
    (void)t;
    static uint32_t s_n;
    if ((++s_n % 10u) == 1u) ESP_LOGI(TAG, "drive_tick #%lu valid=%d", (unsigned long)s_n, (s_arrow_obj && lv_obj_is_valid(s_arrow_obj)) ? 1 : 0);
    if (!s_arrow_obj || !lv_obj_is_valid(s_arrow_obj)) return;
    wd_lock(); bool act = g_wd.nav.active; snprintf(s_arrow_kind, sizeof s_arrow_kind, "%s", g_wd.nav.arrow); wd_unlock();
    (void)act; lv_obj_invalidate(s_arrow_obj);
}
static void open_maps_cb(lv_event_t *e) { (void)e; cmd("{\"cmd\":\"nav_open\"}"); }
static void to_radar_cb(lv_event_t *e) { (void)e; ui_nav_go_app(0); }
static void exit_drive_cb(lv_event_t *e) { (void)e; g_set.driving = false; settings_save(); ui_nav_go_face(); }

lv_obj_t *ui_drive_build(void)
{
    ESP_LOGI(TAG, "ui_drive_build");
    lv_obj_t *s = w_screen();
    wd_lock(); wd_nav_t n = g_wd.nav; float spd = g_wd.self.spd; bool conv = g_wd.convoy; int np = g_wd.n_people;
    char alert[sizeof g_wd.items[0].text] = ""; for (int i = 0; i < g_wd.n_items; i++) if (g_wd.items[i].kind == WI_ALERT && !g_wd.items[i].mine && !g_wd.items[i].acked) { snprintf(alert, sizeof alert, "%s", g_wd.items[i].text); break; }
    wd_unlock();
    snprintf(s_arrow_kind, sizeof s_arrow_kind, "%s", n.active ? n.arrow : "");
    s_arrow_obj = lv_obj_create(s); lv_obj_remove_flag(s_arrow_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_arrow_obj, 200, 170); lv_obj_set_pos(s_arrow_obj, SCR_C - 100, 40);
    lv_obj_set_style_bg_opa(s_arrow_obj, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_arrow_obj, 0, 0); lv_obj_set_style_radius(s_arrow_obj, 0, 0);
    if (n.active) lv_obj_add_event_cb(s_arrow_obj, arrow_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_arrow_obj, open_maps_cb, LV_EVENT_CLICKED, NULL);
    char b[64];
    if (n.active) {
        gun_safe(n.dist, b, sizeof b); w_label_at(s, &barlow_bold_28, P->accent, b, SCR_C, 212);
        lv_obj_t *st = w_label_at(s, &barlow_bold_28, P->text, n.street[0] ? n.street : "", SCR_C, 262); lv_obj_set_width(st, 320); lv_obj_set_x(st, SCR_C - 160); lv_label_set_long_mode(st, LV_LABEL_LONG_DOT); lv_obj_set_height(st, 34);
        char e[24], r[24]; gun_safe(n.eta, e, sizeof e); gun_safe(n.remain, r, sizeof r); snprintf(b, sizeof b, "ETA %s  %s", e, r); w_label_at(s, &barlow_bold_20, P->dim, b, SCR_C, 304);
    } else {
        w_label_at(s, &barlow_bold_28, P->dim, "Navigasyon yok", SCR_C, 90);
        w_label_at(s, &barlow_med_16, P->dim, "Telefonda Google Maps ba\xC5\x9Flat\xC4\xB1n", SCR_C, 130);
        snprintf(b, sizeof b, "%d", (int)spd); w_label_at(s, &gunplay_72, P->text, b, SCR_C, 156); w_label_at(s, &barlow_bold_20, P->dim, "KM/H", SCR_C, 236);
    }
    if (n.active) { snprintf(b, sizeof b, "%d KM/H", (int)spd); w_label_at(s, &barlow_bold_20, P->dim, b, SCR_C, 8); }
    /* alt şerit: kritik uyarı > konvoy > bilgi (büyük dokunma hedefi) */
    lv_obj_t *bar = w_tile(s, SCR_C - 130, 346, 260, 52, "", false); lv_obj_delete(lv_obj_get_child(bar, 0));
    if (alert[0]) { lv_obj_set_style_border_color(bar, P->alert, 0); w_label_at(bar, &barlow_bold_20, P->alert, alert, 130, 12); }
    else { snprintf(b, sizeof b, conv ? "KONVOY \xC2\xB7 %d ara\xC3\xA7" : "RADAR", np); w_label_at(bar, &barlow_bold_20, P->accent, b, 130, 12); }
    lv_obj_add_event_cb(bar, to_radar_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *x = w_tile(s, SCR_C - 50, 404, 100, 34, "\xC3\x87IKI\xC5\x9E", false); lv_obj_add_event_cb(x, exit_drive_cb, LV_EVENT_CLICKED, NULL);
    lv_timer_create(drive_tick, 500, NULL);
    return s;
}

/* ---------- medya ---------- */
static void media_cb(lv_event_t *e)
{
    static const char *const OP[] = { "prev", "toggle", "next", "volup", "voldown" };
    char j[64]; snprintf(j, sizeof j, "{\"cmd\":\"media\",\"op\":\"%s\"}", OP[(int)(intptr_t)lv_event_get_user_data(e)]); cmd(j);
}
static lv_obj_t *s_med_scr, *s_med_app, *s_med_title, *s_med_art, *s_med_st, *s_med_play_lbl;
static lv_timer_t *s_med_tmr;
static uint32_t s_med_rev;
static void media_del_cb(lv_event_t *e)
{
    (void)e;
    if (s_med_tmr) { lv_timer_delete(s_med_tmr); s_med_tmr = NULL; }
    s_med_scr = s_med_app = s_med_title = s_med_art = s_med_st = s_med_play_lbl = NULL;
}
static void media_tick(lv_timer_t *tmr)
{
    if (!s_med_scr || !lv_obj_is_valid(s_med_scr)) {
        if (s_med_tmr == tmr) s_med_tmr = NULL;
        lv_timer_delete(tmr);
        return;
    }
    wd_media_t m; uint32_t rev;
    wd_lock(); rev = g_wd.rev; m = g_wd.media; wd_unlock();
    if (rev == s_med_rev) return;
    s_med_rev = rev;
    if (s_med_app && lv_obj_is_valid(s_med_app)) lv_label_set_text(s_med_app, m.app[0] ? m.app : "MEDYA");
    if (s_med_title && lv_obj_is_valid(s_med_title)) lv_label_set_text(s_med_title, m.active && m.title[0] ? m.title : "\xC3\x87" "alan yok");
    if (s_med_art && lv_obj_is_valid(s_med_art)) lv_label_set_text(s_med_art, m.artist);
    if (s_med_st && lv_obj_is_valid(s_med_st)) {
        lv_label_set_text(s_med_st, m.playing ? "\xC3\x87" "ALIYOR" : "DURAKLATILDI");
        lv_obj_set_style_text_color(s_med_st, m.playing ? P->ok : P->dim, 0);
    }
    if (s_med_play_lbl && lv_obj_is_valid(s_med_play_lbl)) lv_label_set_text(s_med_play_lbl, m.playing ? "DURAKLAT" : "OYNAT");
}
lv_obj_t *ui_media_build(void)
{
    if (s_med_tmr) { lv_timer_delete(s_med_tmr); s_med_tmr = NULL; }
    lv_obj_t *s = w_screen(); wd_media_t m; uint32_t rev;
    wd_lock(); m = g_wd.media; rev = g_wd.rev; wd_unlock();
    s_med_scr = s; s_med_rev = rev;
    s_med_app = w_label_at(s, &barlow_bold_16, P->dim, m.app[0] ? m.app : "MEDYA", SCR_C, 30);
    lv_obj_set_width(s_med_app, 280); lv_obj_set_x(s_med_app, SCR_C - 140); lv_obj_set_style_text_align(s_med_app, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(s_med_app, LV_LABEL_LONG_DOT);
    s_med_title = w_label_at(s, &barlow_bold_28, P->text, m.active && m.title[0] ? m.title : "\xC3\x87" "alan yok", SCR_C, 70);
    lv_obj_set_width(s_med_title, 320); lv_obj_set_x(s_med_title, SCR_C - 160); lv_obj_set_style_text_align(s_med_title, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(s_med_title, LV_LABEL_LONG_DOT); lv_obj_set_height(s_med_title, 36);
    s_med_art = w_label_at(s, &barlow_med_20, P->dim, m.artist, SCR_C, 112);
    lv_obj_set_width(s_med_art, 300); lv_obj_set_x(s_med_art, SCR_C - 150); lv_obj_set_style_text_align(s_med_art, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(s_med_art, LV_LABEL_LONG_DOT);
    s_med_st = w_label_at(s, &barlow_bold_16, m.playing ? P->ok : P->dim, m.playing ? "\xC3\x87" "ALIYOR" : "DURAKLATILDI", SCR_C, 146);
    lv_obj_set_width(s_med_st, 220); lv_obj_set_x(s_med_st, SCR_C - 110); lv_obj_set_style_text_align(s_med_st, LV_TEXT_ALIGN_CENTER, 0);
    const char *L[3] = { "\xC3\x96NCEK\xC4\xB0", m.playing ? "DURAKLAT" : "OYNAT", "SONRAK\xC4\xB0" };
    s_med_play_lbl = NULL;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = w_tile(s, SCR_C - 150 + i * 102, 190, 96, 70, L[i], i == 1);
        if (i == 1) s_med_play_lbl = lv_obj_get_child(b, 0);
        lv_obj_add_event_cb(b, media_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *v1 = w_tile(s, SCR_C - 150, 276, 146, 56, "SES +", false), *v2 = w_tile(s, SCR_C + 4, 276, 146, 56, "SES \xE2\x88\x92", false);
    lv_obj_add_event_cb(v1, media_cb, LV_EVENT_CLICKED, (void *)3); lv_obj_add_event_cb(v2, media_cb, LV_EVENT_CLICKED, (void *)4);
    lv_obj_add_event_cb(s, media_del_cb, LV_EVENT_DELETE, NULL);
    s_med_tmr = lv_timer_create(media_tick, 300, NULL);
    return s;
}

/* ---------- kamera ---------- */
static void cam_cb(lv_event_t *e)
{
    static const char *const J[] = { "{\"cmd\":\"camera\",\"op\":\"shutter\"}", "{\"cmd\":\"camera\",\"op\":\"timer\",\"sec\":3}", "{\"cmd\":\"camera\",\"op\":\"timer\",\"sec\":10}", "{\"cmd\":\"camera\",\"op\":\"switch\"}" };
    cmd(J[(int)(intptr_t)lv_event_get_user_data(e)]);
}
lv_obj_t *ui_camera_build(void)
{
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, "KAMERA", SCR_C, 30);
    lv_obj_t *c = w_tile(s, SCR_C - 90, 80, 180, 110, "\xC3\x87" "EK", true); lv_obj_set_style_text_font(lv_obj_get_child(c, 0), &barlow_bold_28, 0); lv_obj_add_event_cb(c, cam_cb, LV_EVENT_CLICKED, (void *)0);
    const char *L[3] = { "3 SN", "10 SN", "\xC3\x96N / ARKA" };
    for (int i = 0; i < 3; i++) { lv_obj_t *b = w_tile(s, SCR_C - 150 + i * 102, 210, 96, 60, L[i], false); lv_obj_add_event_cb(b, cam_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i + 1)); }
    w_label_at(s, &barlow_med_16, P->dim, "Telefonda Samsung Kamera a\xC3\xA7\xC4\xB1k olmal\xC4\xB1", SCR_C, 300);
    return s;
}

/* ---------- WhatsApp ---------- */
static char s_wa_id[16];
static const char *const WA_REPLIES[6] = { "Tamam", "Yolday\xC4\xB1m", "Sonra arayaca\xC4\x9F\xC4\xB1m", "Evet", "Hay\xC4\xB1r", "\xC5\x9Eu an m\xC3\xBCsait de\xC4\x9Filim" };
static void wa_reply_cb(lv_event_t *e)
{
    char j[220]; snprintf(j, sizeof j, "{\"cmd\":\"wa_reply\",\"id\":\"%s\",\"text\":\"%s\"}", s_wa_id, WA_REPLIES[(int)(intptr_t)lv_event_get_user_data(e)]); cmd(j); ui_nav_go_app(12);
}
static void wa_voice_cb(lv_event_t *e) { (void)e; ui_nav_go_app(25); }
static void wa_open_cb(lv_event_t *e) { int i = (int)(intptr_t)lv_event_get_user_data(e); wd_lock(); if (i >= 0 && i < g_wd.n_wa) snprintf(s_wa_id, sizeof s_wa_id, "%s", g_wd.wa[i].id); else s_wa_id[0] = 0; wd_unlock(); if (s_wa_id[0]) ui_nav_go_app(24); }
lv_obj_t *ui_wa_build(void)
{
    lv_obj_t *s = w_screen(); w_label_at(s, &barlow_bold_20, P->ok, "WHATSAPP", SCR_C, 24);
    lv_obj_t *box = lv_obj_create(s); lv_obj_set_size(box, 340, 330); lv_obj_set_pos(box, SCR_C - 170, 60);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0); lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    wd_lock();
    if (!g_wd.n_wa) w_label_at(box, &barlow_med_20, P->dim, "Mesaj yok", 170, 100);
    for (int i = 0; i < g_wd.n_wa; i++) {
        lv_obj_t *t = w_tile(box, 0, i * 70, 340, 64, "", false); lv_obj_delete(lv_obj_get_child(t, 0));
        lv_obj_t *f = w_label(t, &barlow_bold_16, P->ok, g_wd.wa[i].from); lv_obj_set_pos(f, 12, 4); lv_obj_set_width(f, 300); lv_label_set_long_mode(f, LV_LABEL_LONG_DOT);
        lv_obj_t *x = w_label(t, &barlow_med_16, P->text, g_wd.wa[i].text); lv_obj_set_pos(x, 12, 28); lv_obj_set_width(x, 312); lv_label_set_long_mode(x, LV_LABEL_LONG_DOT); lv_obj_set_height(x, 20);
        lv_obj_add_event_cb(t, wa_open_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    wd_unlock();
    return s;
}
lv_obj_t *ui_wa_detail_build(void)
{
    lv_obj_t *s = w_screen(); wd_wa_t w; bool ok = false;
    wd_lock(); for (int i = 0; i < g_wd.n_wa; i++) if (!strcmp(g_wd.wa[i].id, s_wa_id)) { w = g_wd.wa[i]; ok = true; } wd_unlock();
    if (!ok) { w_label_at(s, &barlow_med_20, P->dim, "Mesaj yok", SCR_C, 200); return s; }
    w_label_at(s, &barlow_bold_20, P->ok, w.from, SCR_C, 24);
    lv_obj_t *t = w_label(s, &barlow_med_20, P->text, w.text); lv_obj_set_width(t, 300); lv_obj_set_pos(t, SCR_C - 150, 62); lv_label_set_long_mode(t, LV_LABEL_LONG_DOT); lv_obj_set_height(t, 80);
    lv_obj_t *v = w_tile(s, SCR_C - 150, 150, 300, 44, "SESL\xC4\xB0 YANIT (BAS-KONU\xC5\x9E)", true); lv_obj_add_event_cb(v, wa_voice_cb, LV_EVENT_CLICKED, NULL);
    for (int i = 0; i < 6; i++) { lv_obj_t *b = w_tile(s, SCR_C - 150 + (i % 2) * 154, 202 + (i / 2) * 52, 146, 46, WA_REPLIES[i], false); lv_obj_add_event_cb(b, wa_reply_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i); }
    return s;
}
lv_obj_t *ui_wa_voice_build(void) { return ui_ptt_build("reply", s_wa_id, ""); }

/* ---------- deprem listesi ---------- */
lv_obj_t *ui_quake_list_build(void)
{
    lv_obj_t *s = w_screen(); w_label_at(s, &barlow_bold_20, P->alert, "DEPREM", SCR_C, 28);
    wd_quake_t q; wd_lock(); q = g_wd.quake; bool self = g_wd.self.valid; double la = g_wd.self.lat, lo = g_wd.self.lon; wd_unlock();
    if (!q.id[0]) { w_label_at(s, &barlow_med_20, P->dim, "Kay\xC4\xB1tl\xC4\xB1 M\xE2\x89\xA5" "5.5 deprem yok", SCR_C, 190); return s; }
    char b[64]; snprintf(b, sizeof b, "M%.1f", q.mag); w_label_at(s, &gunplay_72, P->text, b, SCR_C, 80);
    lv_obj_t *p = w_label_at(s, &barlow_bold_20, P->text, q.place, SCR_C, 170); lv_obj_set_width(p, 300); lv_obj_set_x(p, SCR_C - 150); lv_label_set_long_mode(p, LV_LABEL_LONG_DOT); lv_obj_set_height(p, 28);
    time_t t = (time_t)(q.ts / 1000); struct tm tm; localtime_r(&t, &tm); snprintf(b, sizeof b, "%02d.%02d %02d:%02d  %s", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min, q.src); w_label_at(s, &barlow_bold_20, P->dim, b, SCR_C, 210);
    if (self) { snprintf(b, sizeof b, "%d KM  %03d\xC2\xB0", (int)(wd_distance_m(la, lo, q.lat, q.lon) / 1000), (int)wd_bearing_deg(la, lo, q.lat, q.lon)); w_label_at(s, &barlow_bold_28, P->accent, b, SCR_C, 256); }
    return s;
}

/* ---------- FSK modem ---------- */
static void fsk_listen_cb(lv_event_t *e) { (void)e; g_set.fsk_listen = !g_set.fsk_listen; settings_save(); ui_nav_rebuild(); }
static void fsk_mode_cb(lv_event_t *e) { (void)e; fsk_set_mode(fsk_mode() == FSK_4 ? FSK_2 : FSK_4); ui_nav_rebuild(); }
static void fsk_test_cb(lv_event_t *e) { (void)e; if (!fsk_send_quick(2)) app_toast("Modem me\xC5\x9Fgul / ses yok", true); else app_toast("FSK: \xC4\xB0yiyim g\xC3\xB6nderiliyor", false); }
lv_obj_t *ui_fsk_build(void)
{
    lv_obj_t *s = w_screen(); w_label_at(s, &barlow_bold_20, P->text, "FSK MODEM", SCR_C, 28);
    lv_obj_t *l = w_tile(s, SCR_C - 150, 76, 300, 56, g_set.fsk_listen ? "D\xC4\xB0NLEME: A\xC3\x87IK" : "D\xC4\xB0NLEME: KAPALI", g_set.fsk_listen); lv_obj_add_event_cb(l, fsk_listen_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *m = w_tile(s, SCR_C - 150, 142, 300, 50, fsk_mode() == FSK_4 ? "MOD: 4-FSK (117 baud)" : "MOD: 2-FSK (60 baud, sa\xC4\x9Flam)", false); lv_obj_add_event_cb(m, fsk_mode_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *t = w_tile(s, SCR_C - 150, 202, 300, 46, "TEST: \"\xC4\xB0yiyim\" G\xC3\x96NDER", false); lv_obj_add_event_cb(t, fsk_test_cb, LV_EVENT_CLICKED, NULL);
    w_label_at(s, &barlow_med_16, P->dim, fsk_status(), SCR_C, 270);
    w_label_at(s, &barlow_med_16, P->dim, "Dinleme ekran a\xC3\xA7\xC4\xB1kken \xC3\xA7" "al\xC4\xB1\xC5\x9F\xC4\xB1r; g\xC3\xB6nderirken mikrofon kapan\xC4\xB1r", SCR_C, 300);
    return s;
}

/* ---------- bas-konuş ---------- */
static lv_obj_t *s_ptt_state; static char s_ptt_mode[8], s_ptt_wa[16], s_ptt_target[24];
static void ptt_state_del_cb(lv_event_t *e) { (void)e; s_ptt_state = NULL; }
static void ptt_press_cb(lv_event_t *e)
{
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) ptt_start(s_ptt_mode, s_ptt_wa, s_ptt_target);
    else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) ptt_stop(false);
    else return;
    if (s_ptt_state) lv_label_set_text(s_ptt_state, ptt_status());
}
lv_obj_t *ui_ptt_build(const char *mode, const char *wa_id, const char *target)
{
    snprintf(s_ptt_mode, sizeof s_ptt_mode, "%s", mode); snprintf(s_ptt_wa, sizeof s_ptt_wa, "%s", wa_id ? wa_id : ""); snprintf(s_ptt_target, sizeof s_ptt_target, "%s", target ? target : "");
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, !strcmp(mode, "reply") ? "SESL\xC4\xB0 YANIT" : !strcmp(mode, "cmd") ? "SESL\xC4\xB0 KOMUT" : "SESL\xC4\xB0 MESAJ", SCR_C, 34);
    lv_obj_t *b = w_tile(s, SCR_C - 110, 100, 220, 170, "BASILI TUT\nKONU\xC5\x9E", true);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &barlow_bold_28, 0); lv_obj_set_style_text_align(lv_obj_get_child(b, 0), LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_event_cb(b, ptt_press_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(b, ptt_press_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(b, ptt_press_cb, LV_EVENT_PRESS_LOST, NULL);
    s_ptt_state = w_label_at(s, &barlow_med_20, P->dim, ptt_status(), SCR_C, 300);
    lv_obj_add_event_cb(s_ptt_state, ptt_state_del_cb, LV_EVENT_DELETE, NULL);
    lv_obj_set_width(s_ptt_state, 320); lv_obj_set_x(s_ptt_state, SCR_C - 160);
    return s;
}
