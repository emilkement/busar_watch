/* Ekran yöneticisi: kadran / uygulama ızgarası / hızlı menü / alt uygulama + kilit, kalkan, kapatma halkası. */
#include "ui_nav.h"
#include "ui_apps.h"
#include "watch_data.h"
#include "ui_widgets.h"
#include "ui_faces.h"
#include "app_state.h"
#include "power_mgr.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui_nav";

typedef enum { K_FACE, K_APPS, K_QUICK, K_APP } kind_t;
static kind_t s_kind = K_FACE;
static int s_app_id;
static bool s_aod_view;
static lv_obj_t *s_scr;
static lv_obj_t *s_lock, *s_shield, *s_off_arc, *s_off_cover;
static uint32_t s_last_tap;

/* ---------- ortak ---------- */
static int eff_face(void) { return s_aod_view ? 3 : (g_set.driving ? 4 : g_set.face); }

static void gesture_cb(lv_event_t *e);
static void load(lv_obj_t *scr, lv_screen_load_anim_t anim)
{
    lv_obj_add_event_cb(scr, gesture_cb, LV_EVENT_GESTURE, NULL);
    lv_screen_load_anim(scr, anim, anim == LV_SCR_LOAD_ANIM_NONE ? 0 : 180, 0, true);
    s_scr = scr;
}

static lv_obj_t *build(kind_t k);

static void goto_kind(kind_t k, lv_screen_load_anim_t anim)
{
    ESP_LOGI(TAG, "goto_kind: %d -> %d (app=%d, aod=%d, anim=%d)", (int)s_kind, (int)k, s_app_id, s_aod_view ? 1 : 0, (int)anim);
    s_kind = k;
    load(build(k), anim);
}

void ui_nav_go_face(void)  { goto_kind(K_FACE,  LV_SCR_LOAD_ANIM_FADE_IN); }
void ui_nav_go_apps(void)  { goto_kind(K_APPS,  LV_SCR_LOAD_ANIM_MOVE_TOP); }
void ui_nav_go_quick(void) { goto_kind(K_QUICK, LV_SCR_LOAD_ANIM_MOVE_BOTTOM); }
void ui_nav_go_app(int id) { s_app_id = id; goto_kind(K_APP, LV_SCR_LOAD_ANIM_MOVE_LEFT); }
void ui_nav_rebuild(void)  { goto_kind(s_kind, LV_SCR_LOAD_ANIM_NONE); }
void ui_nav_aod(bool on)   { s_aod_view = on; ui_nav_go_face(); }

static void gesture_cb(lv_event_t *e)
{
    (void)e;
    lv_indev_t *in = lv_indev_active();
    lv_dir_t d = lv_indev_get_gesture_dir(in);
    if (pm_state() == SCR_AOD || pm_state() == SCR_OFF) return;
    if (s_kind == K_FACE) {
        if (d == LV_DIR_TOP)    { lv_indev_wait_release(in); ui_nav_go_apps(); }
        if (d == LV_DIR_BOTTOM) { lv_indev_wait_release(in); ui_nav_go_quick(); }
    } else if (s_kind == K_QUICK) {
        if (d == LV_DIR_TOP || d == LV_DIR_RIGHT) { lv_indev_wait_release(in); ui_nav_go_face(); }
    } else {
        if (d == LV_DIR_RIGHT) { lv_indev_wait_release(in); ui_nav_go_face(); }
    }
}

static void face_long_cb(lv_event_t *e)
{
    (void)e;
    if (g_set.driving) return;
    g_set.face = (uint8_t)((g_set.face + 1) % FACE_COUNT);
    settings_save();
    ui_nav_rebuild();
}

/* ---------- uygulama ızgarası ---------- */
typedef struct { const char *tag; const char *name; } app_t;
static const app_t APPS[] = {
    {"RDR", "Radar"}, {"MSJ", "Mesajlar"}, {"KNV", "Konvoy"}, {"S\xC3\x9CR", "S\xC3\xBCr\xC3\xBC\xC5\x9F"},
    {"DPR", "Deprem"}, {"SAT", "Saat"}, {"MDY", "Medya"}, {"KMR", "Kamera"},
    {"FSK", "FSK Modem"}, {"PSL", "Pusula"}, {"L\xC4\xB0S", "Liste"}, {"AYR", "Ayarlar"}, {"WAP", "WhatsApp"},
};
#define APP_N ((int)(sizeof APPS / sizeof APPS[0]))

static void app_tile_cb(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    if (id == 2) { g_wd.convoy = true; ui_nav_go_app(0); }
    else if (id == 0) { ui_nav_go_app(0); }
    else if (id == 3) { g_set.driving = true; ui_nav_go_face(); }                 /* Sürüş */
    else if (id == 5) { ui_nav_go_face(); }                                   /* Saat */
    else if (id == 9) { g_set.driving = false; g_set.face = 1; settings_save(); ui_nav_go_face(); }
    else ui_nav_go_app(id);
}

static lv_obj_t *build_apps(void)
{
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, "UYGULAMALAR", SCR_C, 26);
    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, 330, 330); lv_obj_set_pos(box, SCR_C - 165, 70);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < APP_N; i++) {
        lv_obj_t *t = w_tile(box, (i % 3) * 112, (i / 3) * 112, 106, 106, "", false);
        lv_obj_t *l = lv_obj_get_child(t, 0);
        lv_obj_delete(l);
        w_label_at(t, &barlow_bold_28, P->accent, APPS[i].tag, 53, 16);
        w_label_at(t, &barlow_med_16, P->text, APPS[i].name, 53, 68);
        lv_obj_add_event_cb(t, app_tile_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    return s;
}

/* ---------- alt uygulama: Ayarlar (çalışır) / diğerleri taslak ---------- */
static lv_obj_t *s_set_rows[10];
static const char *const TO_TXT[] = { "10 sn", "15 sn", "30 sn", "60 sn" };
static const uint8_t TO_VAL[] = { 10, 15, 30, 60 };
static const char *const WIFI_TXT[] = { "Otomatik", "A\xC3\xA7\xC4\xB1k", "Kapal\xC4\xB1" };

static void set_row_text(int i, const char *name, const char *val)
{
    char b[64]; snprintf(b, sizeof b, "%s   %s", name, val);
    lv_label_set_text(lv_obj_get_child(s_set_rows[i], 0), b);
}
static void settings_refresh(void)
{
    int ti = 0; for (int i = 0; i < 4; i++) if (TO_VAL[i] == g_set.timeout_s) ti = i;
    set_row_text(0, "KADRAN", FACE_NAMES[g_set.face]);
    set_row_text(1, "MOD", g_set.night ? "GECE" : "G\xC3\x9CN");
    set_row_text(2, "ZAMAN A\xC5\x9EIMI", TO_TXT[ti]);
    set_row_text(3, "S\xC3\x9CREK\xC4\xB0 A\xC3\x87IK EKRAN", g_set.aod ? "A\xC3\x87IK" : "KAPALI");
    set_row_text(4, "\xC3\x87\xC4\xB0FT DOKUNMA", g_set.dbl_tap_wake ? "A\xC3\x87" "IK" : "KAPALI");
    set_row_text(5, "EKRAN K\xC4\xB0L\xC4\xB0D\xC4\xB0", g_set.lock_enabled ? "A\xC3\x87" "IK" : "KAPALI");
    set_row_text(6, "WI-FI", WIFI_TXT[g_set.wifi_mode]);
    set_row_text(7, "FSK D\xC4\xB0NLEME", g_set.fsk_listen ? "A\xC3\x87IK" : "KAPALI");
    set_row_text(8, "SESS\xC4\xB0Z", g_set.mute ? "A\xC3\x87IK" : "KAPALI");
}
static void set_row_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    switch (i) {
    case 0: g_set.face = (uint8_t)((g_set.face + 1) % FACE_COUNT); break;
    case 1: g_set.night = !g_set.night; theme_set_night(g_set.night); break;
    case 2: { int ti = 0; for (int k = 0; k < 4; k++) if (TO_VAL[k] == g_set.timeout_s) ti = k;
              g_set.timeout_s = TO_VAL[(ti + 1) % 4]; } break;
    case 3: g_set.aod = !g_set.aod; break;
    case 4: g_set.dbl_tap_wake = !g_set.dbl_tap_wake; break;
    case 5: g_set.lock_enabled = !g_set.lock_enabled; break;
    case 6: g_set.wifi_mode = (uint8_t)((g_set.wifi_mode + 1) % 3); break;
    case 7: g_set.fsk_listen = !g_set.fsk_listen; break;
    case 8: g_set.mute = !g_set.mute; break;
    }
    settings_save();
    if (i == 1) ui_nav_rebuild(); else settings_refresh();
}

static lv_obj_t *build_app(void)
{
    lv_obj_t *s = w_screen();
    if (s_app_id == 11) {
        w_label_at(s, &barlow_bold_20, P->text, "AYARLAR", SCR_C, 26);
        lv_obj_t *box = lv_obj_create(s);
        lv_obj_set_size(box, 330, 340); lv_obj_set_pos(box, SCR_C - 165, 64);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0);
        lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
        lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
        for (int i = 0; i < 9; i++) {
            s_set_rows[i] = w_tile(box, 0, i * 58, 330, 52, "", false);
            lv_obj_t *l = lv_obj_get_child(s_set_rows[i], 0);
            lv_obj_set_style_text_font(l, &barlow_med_20, 0); lv_obj_set_style_text_color(l, P->text, 0);
            lv_obj_add_event_cb(s_set_rows[i], set_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        settings_refresh();
    } else {
        lv_obj_delete(s);
        switch (s_app_id) {
        case 0: s = ui_radar_build(); break;
        case 1: s = ui_msgs_build(); break;
        case 4: s = ui_quake_list_build(); break;
        case 6: s = ui_media_build(); break;
        case 7: s = ui_camera_build(); break;
        case 8: s = ui_fsk_build(); break;
        case 10: s = ui_list_build(); break;
        case 12: s = ui_wa_build(); break;
        case 20: case 21: case 22: case 23: s = ui_msgs_dispatch(s_app_id); break;
        case 24: s = ui_wa_detail_build(); break;
        case 25: s = ui_wa_voice_build(); break;
        default: s = w_screen(); w_label_at(s, &barlow_bold_28, P->text, "-", SCR_C, 200); break;
        }
    }
    return s;
}

/* ---------- hızlı menü ---------- */
static lv_obj_t *q_t[7];
static lv_obj_t *q_wifi_lbl;
static void q_refresh(void)
{
    w_tile_set(q_t[0], g_set.ble_on);
    w_tile_set(q_t[1], g_set.wifi_mode != 2);
    w_tile_set(q_t[2], g_set.fsk_listen);
    w_tile_set(q_t[3], g_set.night);
    w_tile_set(q_t[4], g_set.driving);
    w_tile_set(q_t[5], g_set.lock_enabled);
    w_tile_set(q_t[6], g_set.mute);
    static const char *const W[] = { "WI-FI OTO", "WI-FI A\xC3\x87IK", "WI-FI KAPALI" };
    lv_label_set_text(lv_obj_get_child(q_t[1], 0), W[g_set.wifi_mode]);
    lv_label_set_text(lv_obj_get_child(q_t[3], 0), g_set.night ? "GECE" : "G\xC3\x9CN");
}
static void q_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    switch (i) {
    case 0: g_set.ble_on = !g_set.ble_on; break;
    case 1: g_set.wifi_mode = (uint8_t)((g_set.wifi_mode + 1) % 3); break;
    case 2: g_set.fsk_listen = !g_set.fsk_listen; break;
    case 3: g_set.night = !g_set.night; theme_set_night(g_set.night); settings_save(); ui_nav_rebuild(); return;
    case 4: g_set.driving = !g_set.driving; break;
    case 5: g_set.lock_enabled = !g_set.lock_enabled; break;
    case 6: g_set.mute = !g_set.mute; break;
    }
    settings_save();
    q_refresh();
}
static void q_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    g_set.brightness = (uint8_t)lv_slider_get_value(sl);
    pm_apply_brightness();
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) settings_save();
}
static void q_screen_off_cb(lv_event_t *e) { (void)e; pm_screen_off(); }
static void q_short_cb(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    ui_nav_go_app(id);
}

static lv_obj_t *build_quick(void)
{
    lv_obj_t *s = w_screen();
    static const char *const N[7] = { "BLE", "WI-FI", "FSK D\xC4\xB0NLE", "G\xC3\x9CN", "S\xC3\x9CR\xC3\x9C\xC5\x9E", "K\xC4\xB0L\xC4\xB0T", "SESS\xC4\xB0Z" };
    /* satır 1: 3 kutu (y=64), satır 2: 4 kutu (y=124) — güvenli alana göre */
    for (int i = 0; i < 7; i++) {
        int x, y, w = 96, h = 50;
        if (i < 3) { x = 233 - 150 + i * 102; y = 62; } else { w = 84; x = 233 - 174 + (i - 3) * 90; y = 120; }
        q_t[i] = w_tile(s, x, y, w, h, N[i], false);
        lv_obj_add_event_cb(q_t[i], q_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    /* parlaklık */
    lv_obj_t *sl = lv_slider_create(s);
    lv_obj_set_size(sl, 280, 10); lv_obj_set_pos(sl, SCR_C - 140, 196);
    lv_slider_set_range(sl, 5, 100); lv_slider_set_value(sl, g_set.brightness, LV_ANIM_OFF);
    lv_obj_set_style_radius(sl, 0, LV_PART_MAIN | LV_PART_INDICATOR | LV_PART_KNOB);
    lv_obj_set_style_bg_color(sl, P->line, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, P->accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, P->text, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 4, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, q_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, q_slider_cb, LV_EVENT_RELEASED, NULL);

    /* EKRANI KAPAT — ekran uykusu, cihazı kapatmaz */
    lv_obj_t *b = w_tile(s, SCR_C - 150, 224, 300, 62, "", false);
    lv_obj_delete(lv_obj_get_child(b, 0));
    lv_obj_set_style_border_color(b, P->accent, 0);
    lv_obj_t *ic = lv_obj_create(b);           /* monitör simgesi: çerçeve + alt çizgi */
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ic, 26, 18); lv_obj_set_pos(ic, 16, 14);
    lv_obj_set_style_radius(ic, 0, 0); lv_obj_set_style_bg_opa(ic, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ic, 2, 0); lv_obj_set_style_border_color(ic, P->accent, 0);
    lv_obj_t *z = w_label(b, &barlow_bold_16, P->accent, "Zz"); lv_obj_set_pos(z, 48, 14);
    lv_obj_t *t1 = w_label(b, &barlow_bold_20, P->accent, "EKRANI KAPAT"); lv_obj_set_pos(t1, 78, 6);
    lv_obj_t *t2 = w_label(b, &barlow_med_16, P->dim, "ekran uyur, cihaz a\xC3\xA7\xC4\xB1k kal\xC4\xB1r"); lv_obj_set_pos(t2, 78, 33);
    lv_obj_add_event_cb(b, q_screen_off_cb, LV_EVENT_CLICKED, NULL);

    /* kısayollar */
    static const char *const SC[3] = { "L\xC4\xB0STE", "AYARLAR", "MESAJLAR" };
    static const int SC_ID[3] = { 10, 11, 1 };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *t = w_tile(s, SCR_C - 150 + i * 102, 300, 96, 48, SC[i], true);
        lv_obj_add_event_cb(t, q_short_cb, LV_EVENT_CLICKED, (void *)(intptr_t)SC_ID[i]);
    }
    char n[40]; snprintf(n, sizeof n, "%d bildirim", g_live.msgs_unread + g_live.alerts);
    w_label_at(s, &barlow_med_16, P->dim, n, SCR_C, 366);
    q_refresh();
    return s;
}

static lv_obj_t *build(kind_t k)
{
    switch (k) {
    case K_APPS:  return build_apps();
    case K_QUICK: return build_quick();
    case K_APP:   return build_app();
    default: {
        lv_obj_t *s = face_create(eff_face());
        lv_obj_add_event_cb(s, face_long_cb, LV_EVENT_LONG_PRESSED, NULL);
        return s;
    } }
}

/* ---------- kilit ---------- */
static void lock_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
        if (lv_slider_get_value(sl) >= 92) { lv_obj_delete(s_lock); s_lock = NULL; }
        else lv_slider_set_value(sl, 0, LV_ANIM_ON);
    }
}
void ui_lock_show(void)
{
    if (s_lock) return;
    ESP_LOGI(TAG, "ui_lock_show");
    s_lock = lv_obj_create(lv_layer_top());
    lv_obj_remove_flag(s_lock, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_lock, SCR_W, SCR_W);
    lv_obj_set_style_radius(s_lock, 0, 0); lv_obj_set_style_border_width(s_lock, 0, 0);
    lv_obj_set_style_bg_color(s_lock, P->bg, 0); lv_obj_set_style_bg_opa(s_lock, LV_OPA_50, 0);
    w_label_at(s_lock, &barlow_bold_16, P->dim, "KAYDIRARAK A\xC3\x87", SCR_C, 330);
    lv_obj_t *sl = lv_slider_create(s_lock);
    lv_obj_set_size(sl, 240, 36); lv_obj_set_pos(sl, SCR_C - 120, 356);
    lv_slider_set_range(sl, 0, 100);
    lv_obj_set_style_radius(sl, 0, LV_PART_MAIN | LV_PART_INDICATOR | LV_PART_KNOB);
    lv_obj_set_style_bg_color(sl, P->panel, LV_PART_MAIN);
    lv_obj_set_style_border_width(sl, 1, LV_PART_MAIN); lv_obj_set_style_border_color(sl, P->line, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, P->line, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, P->accent, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 0, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, lock_slider_cb, LV_EVENT_RELEASED, NULL);
}
bool ui_is_locked(void) { return s_lock != NULL; }

/* ---------- kalkan: ekran kapalı/AOD iken dokunuşları yut, çift dokunuşu say ---------- */
static void shield_cb(lv_event_t *e)
{
    (void)e;
    uint32_t t = lv_tick_get();
    if (t - s_last_tap < 500) { s_last_tap = 0; pm_on_double_tap(); }
    else s_last_tap = t;
}
void ui_shield_set(bool on, bool opaque_black)
{
    ESP_LOGI(TAG, "ui_shield_set: on=%d opaque=%d", on ? 1 : 0, opaque_black ? 1 : 0);
    if (!s_shield) {
        s_shield = lv_obj_create(lv_layer_sys());
        lv_obj_remove_flag(s_shield, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(s_shield, SCR_W, SCR_W);
        lv_obj_set_style_radius(s_shield, 0, 0); lv_obj_set_style_border_width(s_shield, 0, 0);
        lv_obj_set_style_bg_color(s_shield, lv_color_black(), 0);
        lv_obj_add_event_cb(s_shield, shield_cb, LV_EVENT_CLICKED, NULL);
    }
    lv_obj_set_style_bg_opa(s_shield, opaque_black ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (on) lv_obj_remove_flag(s_shield, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_shield, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- kapatma halkası ---------- */
void ui_shutdown_overlay(int pct)
{
    if (!s_off_arc) {
        s_off_arc = lv_arc_create(lv_layer_sys());
        lv_obj_set_size(s_off_arc, 450, 450); lv_obj_center(s_off_arc);
        lv_arc_set_rotation(s_off_arc, 270); lv_arc_set_bg_angles(s_off_arc, 0, 360); lv_arc_set_range(s_off_arc, 0, 100);
        lv_obj_remove_style(s_off_arc, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(s_off_arc, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(s_off_arc, 4, LV_PART_MAIN); lv_obj_set_style_arc_width(s_off_arc, 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_off_arc, P->line, LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_off_arc, P->alert, LV_PART_INDICATOR);
    }
    if (pct < 0) { lv_obj_add_flag(s_off_arc, LV_OBJ_FLAG_HIDDEN); if (s_off_cover) lv_obj_add_flag(s_off_cover, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(s_off_arc, LV_OBJ_FLAG_HIDDEN);
    lv_arc_set_value(s_off_arc, pct);
    if (pct >= 100) {                                   /* kapanış ekranı */
        if (!s_off_cover) {
            s_off_cover = lv_obj_create(lv_layer_sys());
            lv_obj_set_size(s_off_cover, SCR_W, SCR_W); lv_obj_set_style_radius(s_off_cover, 0, 0);
            lv_obj_set_style_border_width(s_off_cover, 0, 0);
            lv_obj_set_style_bg_color(s_off_cover, lv_color_black(), 0); lv_obj_set_style_bg_opa(s_off_cover, LV_OPA_COVER, 0);
            w_label_at(s_off_cover, &gunplay_40, P->alert, "BUSAR", SCR_C, 190);
            w_label_at(s_off_cover, &barlow_med_20, P->dim, "Kapat\xC4\xB1l\xC4\xB1yor", SCR_C, 245);
        }
        lv_obj_remove_flag(s_off_cover, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_off_arc);
    }
}

/* ---------- başlatma / tik ---------- */
void ui_tick_1s(void)
{
    if (s_kind == K_FACE) face_update();
}
static void tick_cb(lv_timer_t *t)
{
    (void)t;
    static uint32_t s_n;
    if ((++s_n % 5u) == 1u) ESP_LOGI(TAG, "tick_cb #%lu kind=%d", (unsigned long)s_n, (int)s_kind);
    ui_tick_1s();
}
static void ovl_cb(lv_timer_t *t)
{
    (void)t;
    static uint32_t s_n;
    if ((++s_n % 10u) == 1u) ESP_LOGI(TAG, "ovl_cb #%lu", (unsigned long)s_n);
    ui_overlay_poll();
}

void ui_nav_init(void)
{
    ESP_LOGI(TAG, "ui_nav_init: start (face=%lu night=%d lock=%d aod=%d to=%lus)",
             (unsigned long)g_set.face, g_set.night ? 1 : 0, g_set.lock_enabled ? 1 : 0, g_set.aod ? 1 : 0, (unsigned long)g_set.timeout_s);
    theme_set_night(g_set.night);
    s_kind = K_FACE;
    lv_obj_t *s = build(K_FACE);
    lv_obj_add_event_cb(s, gesture_cb, LV_EVENT_GESTURE, NULL);
    lv_screen_load(s); s_scr = s;
    lv_timer_create(tick_cb, 1000, NULL);
    lv_timer_create(ovl_cb, 500, NULL);
    if (g_set.lock_enabled) ui_lock_show();
    ESP_LOGI(TAG, "ui_nav_init: done");
}
