/* Ekran yöneticisi: splash, hızlı dikey listeler, şarj ekranı, Wi-Fi tarama ve Türkçe çember klavye. */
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

#if __has_include("esp_wifi.h") && __has_include("esp_event.h") && __has_include("nvs.h")
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs.h"
#define UI_HAS_WIFI 1
#else
#define UI_HAS_WIFI 0
#endif

static const char *TAG = "ui_nav";

#define CARD_W       340
#define CARD_H       92
#define LIST_PAD_Y   187  /* (466 - 92) / 2 -> ilk ve son kart tam merkeze oturur */

typedef enum {
    K_SPLASH,
    K_FACE,
    K_APPS,
    K_SETTINGS,
    K_BRIGHTNESS,
    K_TIMEOUT,
    K_WIFI,
    K_KBD,
    K_APP
} kind_t;

static kind_t s_kind = K_SPLASH;
static int s_app_id;
static bool s_in_splash = true;
static int32_t s_last_focus = -1;
static int32_t s_last_arc = -1;
static lv_obj_t *s_scr;
static lv_obj_t *s_shield, *s_off_arc, *s_off_cover;
static lv_obj_t *s_chg_root, *s_chg_inner, *s_chg_arc, *s_chg_pct, *s_chg_st, *s_chg_mv;
static lv_obj_t *s_set_val[9];
static lv_obj_t *s_bright_lbl;
static uint32_t s_last_tap;

/* ---------- Türkçe çember klavye durumu ---------- */
static ui_kbd_cb_t s_kbd_cb;
static kind_t s_kbd_prev_kind = K_SETTINGS;
static char s_kbd_title[40];
static char s_kbd_buf[128];
static bool s_kbd_secret;
static bool s_kbd_show;
static int  s_kbd_page;
static lv_obj_t *s_kbd_preview;
static lv_obj_t *s_kbd_page_lbl;
static lv_obj_t *s_kbd_eye_lbl;
static lv_obj_t *s_kbd_key_lbl[16];

static const char *const KBD_PAGES[6][16] = {
    { "a","b","c","\xC3\xA7","d","e","f","g","\xC4\x9F","h","\xC4\xB1","i","j","k","l","m" },
    { "n","o","\xC3\xB6","p","q","r","s","\xC5\x9F","t","u","\xC3\xBC","v","w","x","y","z" },
    { "A","B","C","\xC3\x87","D","E","F","G","\xC4\x9E","H","I","\xC4\xB0","J","K","L","M" },
    { "N","O","\xC3\x96","P","Q","R","S","\xC5\x9E","T","U","\xC3\x9C","V","W","X","Y","Z" },
    { "0","1","2","3","4","5","6","7","8","9",".","-","_","@","!","?" },
    { "#","$","%","&","*","+","=","/",":",";",",","'","\"","(",")","~" },
};
static const char *const KBD_NAMES[6] = { "a-m", "n-z", "A-M", "N-Z", "123", "#+~" };

/* R=188 çember üzerinde 16 tuş ofseti (12 yönünden saat yönünde 22.5°) */
static const int16_t KBD_DX[16] = {
      0,  72, 133, 174, 188, 174, 133,  72,
      0, -72,-133,-174,-188,-174,-133, -72
};
static const int16_t KBD_DY[16] = {
   -188,-174,-133, -72,   0,  72, 133, 174,
    188, 174, 133,  72,   0, -72,-133,-174
};

#if UI_HAS_WIFI
/* ---------- Wi-Fi tarama ve bağlantı durumu ---------- */
#define WIFI_MAX_APS 12
typedef struct {
    char ssid[33];
    int8_t rssi;
    bool secure;
} ap_item_t;

static ap_item_t s_ap_list[WIFI_MAX_APS];
static uint16_t s_ap_cnt;
static char s_sel_ssid[33];
static char s_wifi_status[48];
static bool s_wifi_ev_reg;
static volatile bool s_wifi_scan_done;
static bool s_wifi_scanning;
static bool s_wifi_connecting;
static int  s_wifi_conn_ticks;
static lv_timer_t *s_wifi_timer;
#endif

/* ---------- tema renk yardımcıları ---------- */
static lv_color_t c_bg(void)          { return g_set.night ? P->bg     : lv_color_hex(0x000000); }
static lv_color_t c_card(void)        { return g_set.night ? P->panel  : lv_color_hex(0x1E2228); }
static lv_color_t c_card_dim(void)    { return g_set.night ? P->panel  : lv_color_hex(0x12151A); }
static lv_color_t c_border_idle(void) { return g_set.night ? P->line   : lv_color_hex(0x262C34); }
static lv_color_t c_accent(void)      { return g_set.night ? P->accent : lv_color_hex(0xFF6A00); }
static lv_color_t c_text(void)        { return g_set.night ? P->text   : lv_color_hex(0xFFFFFF); }
static lv_color_t c_dim(void)         { return g_set.night ? P->dim    : lv_color_hex(0x76808E); }

/* ---------- ortak ekran geçişleri ---------- */
static int eff_face(void) { return g_set.driving ? 4 : g_set.face; }

static void gesture_cb(lv_event_t *e);
static lv_obj_t *build(kind_t k);

static void stop_wifi_timer(void)
{
#if UI_HAS_WIFI
    if (s_wifi_timer) {
        lv_timer_delete(s_wifi_timer);
        s_wifi_timer = NULL;
    }
#endif
}

static void load_scr(lv_obj_t *scr, bool with_gesture)
{
    if (with_gesture) lv_obj_add_event_cb(scr, gesture_cb, LV_EVENT_GESTURE, NULL);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
    s_scr = scr;
}

static void goto_kind(kind_t k)
{
    ESP_LOGI(TAG, "goto_kind: %d -> %d (app=%d)", (int)s_kind, (int)k, s_app_id);
    if (k != K_WIFI) stop_wifi_timer();
    memset(s_set_val, 0, sizeof s_set_val);
    s_bright_lbl = NULL;
    s_kbd_preview = NULL;
    s_kbd_page_lbl = NULL;
    s_kbd_eye_lbl = NULL;
    memset(s_kbd_key_lbl, 0, sizeof s_kbd_key_lbl);
    s_last_focus = -1;
    s_last_arc = -1;
    s_in_splash = (k == K_SPLASH);
    s_kind = k;
    load_scr(build(k), k != K_SPLASH && k != K_BRIGHTNESS && k != K_KBD);
}

void ui_nav_go_face(void)  { goto_kind(K_FACE); }
void ui_nav_go_apps(void)  { goto_kind(K_APPS); }
void ui_nav_go_quick(void) { goto_kind(K_SETTINGS); }
void ui_nav_go_app(int id)
{
    if (id == 11) { goto_kind(K_SETTINGS); return; }
    s_app_id = id;
    goto_kind(K_APP);
}
void ui_nav_rebuild(void)  { goto_kind(s_kind); }
void ui_nav_aod(bool on)   { (void)on; }

static void gesture_cb(lv_event_t *e)
{
    (void)e;
    if (!pm_screen_is_on() || s_in_splash) return;
    lv_indev_t *in = lv_indev_active();
    if (!in) return;
    lv_dir_t d = lv_indev_get_gesture_dir(in);
    if (d != LV_DIR_RIGHT) return;
    lv_indev_wait_release(in);
    if (s_kind == K_BRIGHTNESS || s_kind == K_TIMEOUT || s_kind == K_WIFI) goto_kind(K_SETTINGS);
    else if (s_kind == K_SETTINGS || s_kind == K_APP || s_kind == K_FACE) goto_kind(K_APPS);
}

static void face_long_cb(lv_event_t *e)
{
    (void)e;
    if (g_set.driving) return;
    g_set.face = (uint8_t)((g_set.face + 1) % FACE_COUNT);
    settings_save();
    ui_nav_rebuild();
}

/* ---------- büyük dikey liste yardımcıları (hızlı, şeffaflık katmansız) ---------- */
static void apply_card_style(lv_obj_t *ch, bool foc)
{
    lv_obj_set_style_border_color(ch, foc ? c_accent() : c_border_idle(), 0);
    lv_obj_set_style_bg_color(ch, foc ? c_card() : c_card_dim(), 0);

    bool is_sel = ((intptr_t)lv_obj_get_user_data(ch) == 1);
    uint32_t nc = lv_obj_get_child_count(ch);
    for (uint32_t k = 0; k < nc; k++) {
        lv_obj_t *gc = lv_obj_get_child(ch, (int32_t)k);
        if (!lv_obj_check_type(gc, &lv_label_class)) continue;
        if ((s_kind == K_SETTINGS || s_kind == K_WIFI) && k == 1) {
            lv_obj_set_style_text_color(gc, foc ? c_accent() : c_dim(), 0);
        } else if (s_kind == K_TIMEOUT && is_sel) {
            lv_obj_set_style_text_color(gc, foc ? c_accent() : c_text(), 0);
        } else {
            lv_obj_set_style_text_color(gc, foc ? c_text() : c_dim(), 0);
        }
    }
}

static void list_update_focus(lv_obj_t *box)
{
    if (!box) return;
    uint32_t cnt = lv_obj_get_child_count(box);
    if (cnt == 0) return;

    lv_area_t ba;
    lv_obj_get_coords(box, &ba);
    int32_t cy = (ba.y1 + ba.y2) / 2;

    uint32_t best = 0;
    int32_t best_d = 0x7FFFFFFF;
    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *ch = lv_obj_get_child(box, (int32_t)i);
        lv_area_t ca;
        lv_obj_get_coords(ch, &ca);
        int32_t d = ((ca.y1 + ca.y2) / 2) - cy;
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best = i; }
    }

    if (s_last_focus < 0) {
        for (uint32_t i = 0; i < cnt; i++) {
            apply_card_style(lv_obj_get_child(box, (int32_t)i), i == best);
        }
        s_last_focus = (int32_t)best;
    } else if ((int32_t)best != s_last_focus) {
        if (s_last_focus < (int32_t)cnt) {
            apply_card_style(lv_obj_get_child(box, s_last_focus), false);
        }
        apply_card_style(lv_obj_get_child(box, (int32_t)best), true);
        s_last_focus = (int32_t)best;
    }

    lv_obj_t *arc = (lv_obj_t *)lv_obj_get_user_data(box);
    if (arc) {
        int32_t sy = lv_obj_get_scroll_y(box);
        int32_t max_s = sy + lv_obj_get_scroll_bottom(box);
        if (max_s <= 0) {
            if (!lv_obj_has_flag(arc, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(arc, LV_OBJ_FLAG_HIDDEN);
        } else {
            if (lv_obj_has_flag(arc, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(arc, LV_OBJ_FLAG_HIDDEN);
            if (sy < 0) sy = 0;
            if (sy > max_s) sy = max_s;
            int32_t start = (sy * 48) / max_s;
            if (start != s_last_arc) {
                s_last_arc = start;
                lv_arc_set_angles(arc, (lv_value_precise_t)start, (lv_value_precise_t)(start + 22));
            }
        }
    }
}

static void list_scroll_cb(lv_event_t *e)
{
    list_update_focus(lv_event_get_target_obj(e));
}

static lv_obj_t *create_big_list(lv_obj_t *s, const char *title)
{
    lv_obj_set_style_bg_color(s, c_bg(), 0);

    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, SCR_W, SCR_W);
    lv_obj_set_pos(box, 0, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_style_pad_left(box, 0, 0);
    lv_obj_set_style_pad_right(box, 0, 0);
    lv_obj_set_style_pad_top(box, LIST_PAD_Y, 0);
    lv_obj_set_style_pad_bottom(box, LIST_PAD_Y, 0);
    lv_obj_set_style_pad_row(box, 16, 0);
    lv_obj_set_layout(box, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(box, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(box, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(box, LV_OBJ_FLAG_GESTURE_BUBBLE);

    lv_obj_t *arc = lv_arc_create(s);
    lv_obj_set_size(arc, 456, 456);
    lv_obj_center(arc);
    lv_arc_set_rotation(arc, 325);
    lv_arc_set_bg_angles(arc, 0, 70);
    lv_arc_set_range(arc, 0, 100);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, c_border_idle(), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, c_accent(), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_user_data(box, arc);

    if (title && title[0]) {
        lv_obj_t *hdr = lv_obj_create(s);
        lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(hdr, 230, 38);
        lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 18);
        lv_obj_set_style_radius(hdr, 19, 0);
        lv_obj_set_style_border_width(hdr, 0, 0);
        lv_obj_set_style_bg_color(hdr, c_bg(), 0);
        lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
        lv_obj_t *tl = lv_label_create(hdr);
        lv_label_set_text(tl, title);
        lv_obj_set_style_text_font(tl, &barlow_bold_20, 0);
        lv_obj_set_style_text_color(tl, c_accent(), 0);
        lv_obj_center(tl);
    }

    lv_obj_add_event_cb(box, list_scroll_cb, LV_EVENT_SCROLL, NULL);
    return box;
}

static lv_obj_t *add_big_card(lv_obj_t *box)
{
    lv_obj_t *c = lv_obj_create(box);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_size(c, CARD_W, CARD_H);
    lv_obj_set_style_radius(c, 22, 0);
    lv_obj_set_style_bg_color(c, c_card_dim(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 3, 0);
    lv_obj_set_style_border_color(c, c_border_idle(), 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    return c;
}

static void add_simple_icon(lv_obj_t *p, int app_id)
{
    lv_obj_t *ic = lv_obj_create(p);
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ic, 44, 44);
    lv_obj_set_pos(ic, 20, 22);
    lv_obj_set_style_bg_opa(ic, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ic, 0, 0);
    lv_obj_set_style_pad_all(ic, 0, 0);

    if (app_id == 0 || app_id == 2) {
        lv_obj_t *r1 = lv_obj_create(ic);
        lv_obj_remove_flag(r1, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(r1, 36, 36); lv_obj_center(r1);
        lv_obj_set_style_radius(r1, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(r1, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(r1, 3, 0);
        lv_obj_set_style_border_color(r1, c_text(), 0);
        lv_obj_t *r2 = lv_obj_create(ic);
        lv_obj_remove_flag(r2, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(r2, 16, 16); lv_obj_center(r2);
        lv_obj_set_style_radius(r2, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(r2, c_accent(), 0);
        lv_obj_set_style_border_width(r2, 0, 0);
    } else if (app_id == 1 || app_id == 12) {
        lv_obj_t *b = lv_obj_create(ic);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(b, 36, 26); lv_obj_align(b, LV_ALIGN_CENTER, 0, -2);
        lv_obj_set_style_radius(b, 7, 0);
        lv_obj_set_style_bg_color(b, c_text(), 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_t *l1 = lv_obj_create(b);
        lv_obj_remove_flag(l1, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(l1, 20, 3); lv_obj_align(l1, LV_ALIGN_CENTER, 0, -4);
        lv_obj_set_style_bg_color(l1, c_card(), 0); lv_obj_set_style_border_width(l1, 0, 0);
        lv_obj_t *l2 = lv_obj_create(b);
        lv_obj_remove_flag(l2, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(l2, 14, 3); lv_obj_align(l2, LV_ALIGN_CENTER, -3, 4);
        lv_obj_set_style_bg_color(l2, c_card(), 0); lv_obj_set_style_border_width(l2, 0, 0);
    } else if (app_id == 10) {
        for (int i = 0; i < 3; i++) {
            lv_obj_t *ln = lv_obj_create(ic);
            lv_obj_remove_flag(ln, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(ln, 32, 5); lv_obj_set_pos(ln, 6, 9 + i * 11);
            lv_obj_set_style_radius(ln, 2, 0);
            lv_obj_set_style_bg_color(ln, i == 0 ? c_accent() : c_text(), 0);
            lv_obj_set_style_border_width(ln, 0, 0);
        }
    } else if (app_id == 11) {
        lv_obj_t *g = lv_obj_create(ic);
        lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(g, 34, 34); lv_obj_center(g);
        lv_obj_set_style_radius(g, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(g, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(g, 7, 0);
        lv_obj_set_style_border_color(g, c_text(), 0);
        lv_obj_t *d = lv_obj_create(ic);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(d, 10, 10); lv_obj_center(d);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, c_accent(), 0);
        lv_obj_set_style_border_width(d, 0, 0);
    } else if (app_id == 5 || app_id == 9) {
        lv_obj_t *cr = lv_obj_create(ic);
        lv_obj_remove_flag(cr, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(cr, 36, 36); lv_obj_center(cr);
        lv_obj_set_style_radius(cr, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(cr, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(cr, 3, 0);
        lv_obj_set_style_border_color(cr, c_text(), 0);
        lv_obj_t *h = lv_obj_create(ic);
        lv_obj_remove_flag(h, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(h, 4, 14); lv_obj_set_pos(h, 20, 10);
        lv_obj_set_style_bg_color(h, c_accent(), 0); lv_obj_set_style_border_width(h, 0, 0);
    } else {
        lv_obj_t *sq = lv_obj_create(ic);
        lv_obj_remove_flag(sq, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(sq, 30, 30); lv_obj_center(sq);
        lv_obj_set_style_radius(sq, 8, 0);
        lv_obj_set_style_bg_opa(sq, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(sq, 3, 0);
        lv_obj_set_style_border_color(sq, c_accent(), 0);
        lv_obj_t *dot = lv_obj_create(ic);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(dot, 10, 10); lv_obj_center(dot);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, c_text(), 0); lv_obj_set_style_border_width(dot, 0, 0);
    }
}

/* ---------- 1.5 sn açılış ekranı ---------- */
static void splash_done_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_in_splash) return;
    s_in_splash = false;
    goto_kind(K_APPS);
}

static lv_obj_t *build_splash(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_set_style_bg_color(s, lv_color_black(), 0);
    lv_obj_t *lbl = lv_label_create(s);
    lv_label_set_text(lbl, "BUSAR");
    lv_obj_set_style_text_font(lbl, &gunplay_40, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0xFF6A00), 0);
    lv_obj_set_style_text_letter_space(lbl, 4, 0);
    lv_obj_center(lbl);
    lv_obj_update_layout(s);
    lv_obj_set_style_transform_pivot_x(lbl, lv_obj_get_width(lbl) / 2, 0);
    lv_obj_set_style_transform_pivot_y(lbl, lv_obj_get_height(lbl) / 2, 0);
    lv_obj_set_style_transform_scale(lbl, 512, 0);
    return s;
}

/* ---------- ana menü ---------- */
typedef struct { int id; const char *name; } menu_item_t;
static const menu_item_t MENU_ITEMS[] = {
    {  1, "MESAJLAR" },
    {  0, "RADAR" },
    { 11, "AYARLAR" },
    { 10, "L\xC4\xB0STE" },
    {  5, "SAAT" },
    {  9, "PUSULA" },
    {  2, "KONVOY" },
    {  3, "S\xC3\x9CR\xC3\x9C\xC5\x9E" },
    {  4, "DEPREM" },
    {  8, "FSK MODEM" },
    {  6, "MEDYA" },
    {  7, "KAMERA" },
    { 12, "WHATSAPP" },
};
#define MENU_N ((int)(sizeof MENU_ITEMS / sizeof MENU_ITEMS[0]))

static void menu_item_cb(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    if (id == 2)      { g_wd.convoy = true; ui_nav_go_app(0); }
    else if (id == 3) { g_set.driving = true; ui_nav_go_face(); }
    else if (id == 5) { g_set.driving = false; ui_nav_go_face(); }
    else if (id == 9) { g_set.driving = false; g_set.face = 1; settings_save(); ui_nav_go_face(); }
    else ui_nav_go_app(id);
}

static lv_obj_t *build_apps(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_t *box = create_big_list(s, NULL);
    lv_obj_t *focus_obj = NULL;

    for (int i = 0; i < MENU_N; i++) {
        lv_obj_t *c = add_big_card(box);
        add_simple_icon(c, MENU_ITEMS[i].id);
        lv_obj_t *l = lv_label_create(c);
        lv_label_set_text(l, MENU_ITEMS[i].name);
        lv_obj_set_style_text_font(l, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(l, c_dim(), 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 76, 0);
        lv_obj_add_event_cb(c, menu_item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)MENU_ITEMS[i].id);
        if (MENU_ITEMS[i].id == 0) focus_obj = c;
    }

    lv_obj_update_layout(s);
    if (focus_obj) {
        lv_obj_scroll_to_view(focus_obj, LV_ANIM_OFF);
        lv_obj_update_layout(s);
    }
    list_update_focus(box);
    return s;
}

/* ---------- Wi-Fi yardımcıları ---------- */
#if UI_HAS_WIFI
static void wifi_ev_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        s_wifi_scan_done = true;
    }
}

static void wifi_nvs_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open("busar_wifi", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid ? ssid : "");
    nvs_set_str(h, "pass", pass ? pass : "");
    nvs_commit(h);
    nvs_close(h);
}

static void wifi_nvs_load_pass(const char *ssid, char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!ssid || !ssid[0]) return;
    nvs_handle_t h;
    if (nvs_open("busar_wifi", NVS_READONLY, &h) != ESP_OK) return;
    char saved_ssid[33] = { 0 };
    size_t n = sizeof saved_ssid;
    if (nvs_get_str(h, "ssid", saved_ssid, &n) == ESP_OK && strcmp(saved_ssid, ssid) == 0) {
        size_t pn = out_sz;
        if (nvs_get_str(h, "pass", out, &pn) != ESP_OK) out[0] = '\0';
    }
    nvs_close(h);
}

static void wifi_ensure_timer(void);

static void wifi_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_kind != K_WIFI) { stop_wifi_timer(); return; }

    if (s_wifi_scanning && s_wifi_scan_done) {
        s_wifi_scan_done = false;
        s_wifi_scanning = false;
        wifi_ap_record_t tmp[WIFI_MAX_APS];
        uint16_t cnt = WIFI_MAX_APS;
        s_ap_cnt = 0;
        if (esp_wifi_scan_get_ap_records(&cnt, tmp) == ESP_OK) {
            for (uint16_t i = 0; i < cnt; i++) {
                if (tmp[i].ssid[0] == '\0') continue;
                bool dup = false;
                for (uint16_t j = 0; j < s_ap_cnt; j++) {
                    if (strncmp(s_ap_list[j].ssid, (const char *)tmp[i].ssid, 32) == 0) {
                        if (tmp[i].rssi > s_ap_list[j].rssi) {
                            s_ap_list[j].rssi = tmp[i].rssi;
                            s_ap_list[j].secure = (tmp[i].authmode != WIFI_AUTH_OPEN);
                        }
                        dup = true;
                        break;
                    }
                }
                if (!dup && s_ap_cnt < WIFI_MAX_APS) {
                    memcpy(s_ap_list[s_ap_cnt].ssid, tmp[i].ssid, 32);
                    s_ap_list[s_ap_cnt].ssid[32] = '\0';
                    s_ap_list[s_ap_cnt].rssi = tmp[i].rssi;
                    s_ap_list[s_ap_cnt].secure = (tmp[i].authmode != WIFI_AUTH_OPEN);
                    s_ap_cnt++;
                }
            }
            s_wifi_status[0] = '\0';
        } else {
            snprintf(s_wifi_status, sizeof s_wifi_status, "TARAMA HATASI");
        }
        goto_kind(K_WIFI);
        return;
    }

    if (s_wifi_connecting) {
        s_wifi_conn_ticks++;
        if ((s_wifi_conn_ticks % 4) == 0) {
            wifi_ap_record_t ap;
            if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
                strncmp((const char *)ap.ssid, s_sel_ssid, 32) == 0) {
                s_wifi_connecting = false;
                snprintf(s_wifi_status, sizeof s_wifi_status, "BA\xC4\x9ELANILDI");
                goto_kind(K_WIFI);
                return;
            }
        }
        if (s_wifi_conn_ticks >= 48) {
            s_wifi_connecting = false;
            snprintf(s_wifi_status, sizeof s_wifi_status, "BA\xC4\x9ELANAMADI");
            goto_kind(K_WIFI);
            return;
        }
    }

    if (!s_wifi_scanning && !s_wifi_connecting) stop_wifi_timer();
}

static void wifi_ensure_timer(void)
{
    if (!s_wifi_timer) s_wifi_timer = lv_timer_create(wifi_timer_cb, 250, NULL);
}

static void wifi_start_scan(void)
{
    wifi_mode_t mode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&mode) != ESP_OK) {
        s_wifi_scanning = false;
        snprintf(s_wifi_status, sizeof s_wifi_status, "WI-FI KAPALI");
        return;
    }
    if (mode == WIFI_MODE_NULL) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_start();
    }
    if (!s_wifi_ev_reg) {
        if (esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE,
                                                wifi_ev_handler, NULL, NULL) == ESP_OK) {
            s_wifi_ev_reg = true;
        }
    }
    s_wifi_scan_done = false;
    wifi_scan_config_t sc;
    memset(&sc, 0, sizeof sc);
    sc.show_hidden = false;
    esp_err_t er = esp_wifi_scan_start(&sc, false);
    if (er == ESP_OK) {
        s_wifi_scanning = true;
        snprintf(s_wifi_status, sizeof s_wifi_status, "TARANIYOR...");
        wifi_ensure_timer();
    } else {
        s_wifi_scanning = false;
        snprintf(s_wifi_status, sizeof s_wifi_status, "ME\xC5\x9EGUL (%d)", (int)er);
    }
}

static void wifi_connect_to(const char *ssid, const char *pw)
{
    wifi_config_t wc;
    memset(&wc, 0, sizeof wc);
    size_t slen = strlen(ssid);
    if (slen > 32) slen = 32;
    memcpy(wc.sta.ssid, ssid, slen);
    if (pw) {
        size_t plen = strlen(pw);
        if (plen > 63) plen = 63;
        memcpy(wc.sta.password, pw, plen);
    }
    wifi_nvs_save(ssid, pw ? pw : "");
    esp_wifi_disconnect();
    esp_err_t e1 = esp_wifi_set_config(WIFI_IF_STA, &wc);
    esp_err_t e2 = (e1 == ESP_OK) ? esp_wifi_connect() : e1;
    if (e2 == ESP_OK) {
        s_wifi_connecting = true;
        s_wifi_conn_ticks = 0;
        snprintf(s_wifi_status, sizeof s_wifi_status, "BA\xC4\x9ELANIYOR...");
        wifi_ensure_timer();
    } else {
        s_wifi_connecting = false;
        snprintf(s_wifi_status, sizeof s_wifi_status, "HATA (%d)", (int)e2);
    }
}

static void wifi_kbd_done_cb(const char *text, bool ok)
{
    if (!ok || !text) { goto_kind(K_WIFI); return; }
    wifi_connect_to(s_sel_ssid, text);
    goto_kind(K_WIFI);
}

static void wifi_open_screen(void)
{
    s_wifi_status[0] = '\0';
    if (g_set.wifi_mode != 2 && !s_wifi_scanning && !s_wifi_connecting) {
        wifi_start_scan();
    }
    goto_kind(K_WIFI);
    if (s_wifi_scanning || s_wifi_connecting) wifi_ensure_timer();
}

static void wifi_scan_btn_cb(lv_event_t *e)
{
    (void)e;
    if (!s_wifi_scanning) {
        wifi_start_scan();
        goto_kind(K_WIFI);
        if (s_wifi_scanning) wifi_ensure_timer();
    }
}

static void wifi_disc_btn_cb(lv_event_t *e)
{
    (void)e;
    s_wifi_connecting = false;
    esp_wifi_disconnect();
    snprintf(s_wifi_status, sizeof s_wifi_status, "BA\xC4\x9ELANTI KES\xC4\xB0LD\xC4\xB0");
    goto_kind(K_WIFI);
}

static void wifi_ap_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= (int)s_ap_cnt) return;
    snprintf(s_sel_ssid, sizeof s_sel_ssid, "%s", s_ap_list[idx].ssid);
    if (!s_ap_list[idx].secure) {
        wifi_connect_to(s_sel_ssid, "");
        goto_kind(K_WIFI);
        return;
    }
    char saved[65];
    wifi_nvs_load_pass(s_sel_ssid, saved, sizeof saved);
    ui_kbd_open(s_sel_ssid, saved, true, wifi_kbd_done_cb);
}
#endif

static void wifi_back_cb(lv_event_t *e)
{
    (void)e;
    goto_kind(K_SETTINGS);
}

static lv_obj_t *build_wifi(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_t *box = create_big_list(s, "WI-FI A\xC4\x9ELARI");

#if UI_HAS_WIFI
    wifi_mode_t mode = WIFI_MODE_NULL;
    bool ready = (esp_wifi_get_mode(&mode) == ESP_OK);

    if (!ready) {
        lv_obj_t *c = add_big_card(box);
        lv_obj_t *t = lv_label_create(c);
        lv_label_set_text(t, "WI-FI KAPALI");
        lv_obj_set_style_text_font(t, &barlow_bold_20, 0);
        lv_obj_set_style_text_color(t, c_dim(), 0);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);
        lv_obj_t *v = lv_label_create(c);
        lv_label_set_text(v, "WI-FI: A\xC3\xA7\xC4\xB1k yap");
        lv_obj_set_style_text_font(v, &barlow_bold_20, 0);
        lv_obj_set_style_text_color(v, c_dim(), 0);
        lv_obj_align(v, LV_ALIGN_BOTTOM_MID, 0, -14);
    } else {
        lv_obj_t *sc = add_big_card(box);
        lv_obj_t *sl = lv_label_create(sc);
        lv_label_set_text(sl, s_wifi_scanning ? "TARANIYOR..." : "A\xC4\x9ELARI TARA");
        lv_obj_set_style_text_font(sl, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(sl, c_dim(), 0);
        lv_obj_center(sl);
        lv_obj_add_event_cb(sc, wifi_scan_btn_cb, LV_EVENT_CLICKED, NULL);

        if (s_wifi_status[0] != '\0') {
            lv_obj_t *st = add_big_card(box);
            lv_obj_t *stl = lv_label_create(st);
            lv_label_set_text(stl, s_wifi_status);
            lv_obj_set_style_text_font(stl, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(stl, c_text(), 0);
            lv_obj_center(stl);
        }

        wifi_ap_record_t cur_ap;
        if (esp_wifi_sta_get_ap_info(&cur_ap) == ESP_OK && cur_ap.ssid[0] != '\0') {
            char cur_name[33];
            memcpy(cur_name, cur_ap.ssid, 32);
            cur_name[32] = '\0';
            lv_obj_t *cc = add_big_card(box);
            lv_obj_t *ct = lv_label_create(cc);
            lv_label_set_text(ct, cur_name);
            lv_label_set_long_mode(ct, LV_LABEL_LONG_DOT);
            lv_obj_set_width(ct, 280);
            lv_obj_set_style_text_align(ct, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_font(ct, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(ct, c_dim(), 0);
            lv_obj_align(ct, LV_ALIGN_TOP_MID, 0, 14);
            lv_obj_t *cv = lv_label_create(cc);
            lv_label_set_text(cv, "BA\xC4\x9ELI - KES");
            lv_obj_set_style_text_font(cv, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(cv, c_dim(), 0);
            lv_obj_align(cv, LV_ALIGN_BOTTOM_MID, 0, -14);
            lv_obj_add_event_cb(cc, wifi_disc_btn_cb, LV_EVENT_CLICKED, NULL);
        }

        if (s_ap_cnt == 0 && !s_wifi_scanning) {
            lv_obj_t *em = add_big_card(box);
            lv_obj_t *el = lv_label_create(em);
            lv_label_set_text(el, "A\xC4\x9E BULUNAMADI");
            lv_obj_set_style_text_font(el, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(el, c_dim(), 0);
            lv_obj_center(el);
        } else {
            for (uint16_t i = 0; i < s_ap_cnt; i++) {
                lv_obj_t *ac = add_big_card(box);
                lv_obj_t *an = lv_label_create(ac);
                lv_label_set_text(an, s_ap_list[i].ssid);
                lv_label_set_long_mode(an, LV_LABEL_LONG_DOT);
                lv_obj_set_width(an, 280);
                lv_obj_set_style_text_align(an, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_style_text_font(an, &barlow_bold_20, 0);
                lv_obj_set_style_text_color(an, c_dim(), 0);
                lv_obj_align(an, LV_ALIGN_TOP_MID, 0, 14);

                char info[32];
                snprintf(info, sizeof info, "%d dBm  %s", (int)s_ap_list[i].rssi,
                         s_ap_list[i].secure ? "\xC5\x9E\xC4\xB0" "FREL\xC4\xB0" : "A\xC3\x87IK");
                lv_obj_t *ai = lv_label_create(ac);
                lv_label_set_text(ai, info);
                lv_obj_set_style_text_font(ai, &barlow_bold_20, 0);
                lv_obj_set_style_text_color(ai, c_dim(), 0);
                lv_obj_align(ai, LV_ALIGN_BOTTOM_MID, 0, -14);
                lv_obj_add_event_cb(ac, wifi_ap_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            }
        }
    }
#else
    lv_obj_t *na = add_big_card(box);
    lv_obj_t *nl = lv_label_create(na);
    lv_label_set_text(nl, "WI-FI YOK");
    lv_obj_set_style_text_font(nl, &barlow_bold_20, 0);
    lv_obj_set_style_text_color(nl, c_dim(), 0);
    lv_obj_center(nl);
#endif

    lv_obj_t *bk = add_big_card(box);
    lv_obj_t *bl = lv_label_create(bk);
    lv_label_set_text(bl, "GER\xC4\xB0");
    lv_obj_set_style_text_font(bl, &barlow_bold_28, 0);
    lv_obj_set_style_text_color(bl, c_dim(), 0);
    lv_obj_center(bl);
    lv_obj_add_event_cb(bk, wifi_back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_update_layout(s);
    list_update_focus(box);
    return s;
}

/* ---------- Türkçe çember klavye ---------- */
static void kbd_update_preview(void)
{
    if (!s_kbd_preview) return;
    char disp[140];
    size_t out = 0;

    if (s_kbd_secret && !s_kbd_show) {
        size_t chars = 0;
        for (const unsigned char *p = (const unsigned char *)s_kbd_buf; *p; p++) {
            if ((*p & 0xC0u) != 0x80u) chars++;
        }
        size_t show = chars > 14 ? 14 : chars;
        for (size_t i = 0; i < show && out + 2 < sizeof disp; i++) disp[out++] = '*';
    } else {
        const unsigned char *starts[130];
        size_t nch = 0;
        for (const unsigned char *p = (const unsigned char *)s_kbd_buf; *p && nch < 129; p++) {
            if ((*p & 0xC0u) != 0x80u) starts[nch++] = p;
        }
        size_t from = nch > 12 ? (nch - 12) : 0;
        const char *src = (nch > 0) ? (const char *)starts[from] : "";
        size_t sl = strlen(src);
        if (sl > sizeof disp - 2) sl = sizeof disp - 2;
        memcpy(disp, src, sl);
        out = sl;
    }
    disp[out++] = '_';
    disp[out] = '\0';
    lv_label_set_text(s_kbd_preview, disp);
}

static void kbd_refresh_page(void)
{
    for (int i = 0; i < 16; i++) {
        if (s_kbd_key_lbl[i]) lv_label_set_text(s_kbd_key_lbl[i], KBD_PAGES[s_kbd_page][i]);
    }
    if (s_kbd_page_lbl) lv_label_set_text(s_kbd_page_lbl, KBD_NAMES[s_kbd_page]);
}

static void kbd_key_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= 16) return;
    const char *ch = KBD_PAGES[s_kbd_page][idx];
    size_t bl = strlen(s_kbd_buf);
    size_t cl = strlen(ch);
    if (bl + cl < sizeof s_kbd_buf - 1) {
        memcpy(s_kbd_buf + bl, ch, cl);
        s_kbd_buf[bl + cl] = '\0';
        kbd_update_preview();
    }
}

static void kbd_page_cb(lv_event_t *e)
{
    int dir = (int)(intptr_t)lv_event_get_user_data(e);
    s_kbd_page = (s_kbd_page + dir + 6) % 6;
    kbd_refresh_page();
}

static void kbd_space_cb(lv_event_t *e)
{
    (void)e;
    size_t bl = strlen(s_kbd_buf);
    if (bl + 1 < sizeof s_kbd_buf - 1) {
        s_kbd_buf[bl] = ' ';
        s_kbd_buf[bl + 1] = '\0';
        kbd_update_preview();
    }
}

static void kbd_bksp_cb(lv_event_t *e)
{
    (void)e;
    size_t bl = strlen(s_kbd_buf);
    if (bl == 0) return;
    do {
        bl--;
    } while (bl > 0 && (((unsigned char)s_kbd_buf[bl] & 0xC0u) == 0x80u));
    s_kbd_buf[bl] = '\0';
    kbd_update_preview();
}

static void kbd_eye_cb(lv_event_t *e)
{
    (void)e;
    if (s_kbd_secret) {
        s_kbd_show = !s_kbd_show;
        if (s_kbd_eye_lbl) lv_label_set_text(s_kbd_eye_lbl, s_kbd_show ? "G\xC4\xB0Z" : "G\xC3\x96R");
        kbd_update_preview();
    } else {
        s_kbd_page = (s_kbd_page == 4) ? 0 : 4;
        kbd_refresh_page();
    }
}

static void kbd_ok_cb(lv_event_t *e)
{
    (void)e;
    ui_kbd_cb_t cb = s_kbd_cb;
    s_kbd_cb = NULL;
    if (cb) cb(s_kbd_buf, true);
    else goto_kind(s_kbd_prev_kind);
}

static void kbd_cancel_cb(lv_event_t *e)
{
    (void)e;
    ui_kbd_cb_t cb = s_kbd_cb;
    s_kbd_cb = NULL;
    if (cb) cb(NULL, false);
    else goto_kind(s_kbd_prev_kind);
}

static lv_obj_t *kbd_make_btn(lv_obj_t *p, int x, int y, int w, int h, const char *txt,
                              lv_color_t border, lv_color_t fg, lv_obj_t **out_lbl)
{
    lv_obj_t *b = lv_obj_create(p);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, w, h);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_bg_color(b, c_card(), 0);
    lv_obj_set_style_bg_color(b, c_accent(), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, border, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, &barlow_bold_20, 0);
    lv_obj_set_style_text_color(l, fg, 0);
    lv_obj_center(l);
    if (out_lbl) *out_lbl = l;
    return b;
}

static lv_obj_t *build_kbd(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_set_style_bg_color(s, c_bg(), 0);

    for (int i = 0; i < 16; i++) {
        lv_obj_t *b = lv_obj_create(s);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(b, 56, 56);
        lv_obj_set_pos(b, SCR_C + KBD_DX[i] - 28, SCR_C + KBD_DY[i] - 28);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(b, c_card(), 0);
        lv_obj_set_style_bg_color(b, c_accent(), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, c_border_idle(), 0);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, KBD_PAGES[s_kbd_page][i]);
        lv_obj_set_style_text_font(l, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(l, c_text(), 0);
        lv_obj_center(l);
        s_kbd_key_lbl[i] = l;
        lv_obj_add_event_cb(b, kbd_key_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    lv_obj_t *tl = lv_label_create(s);
    lv_label_set_text(tl, s_kbd_title);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(tl, 150);
    lv_obj_set_style_text_align(tl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(tl, &barlow_bold_16, 0);
    lv_obj_set_style_text_color(tl, c_dim(), 0);
    lv_obj_set_pos(tl, SCR_C - 75, 102);

    lv_obj_t *box = lv_obj_create(s);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(box, 200, 50);
    lv_obj_set_pos(box, SCR_C - 100, 130);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_bg_color(box, c_card_dim(), 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_border_color(box, c_accent(), 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    s_kbd_preview = lv_label_create(box);
    lv_obj_set_style_text_font(s_kbd_preview, &barlow_bold_20, 0);
    lv_obj_set_style_text_color(s_kbd_preview, c_text(), 0);
    lv_obj_align(s_kbd_preview, LV_ALIGN_LEFT_MID, 10, 0);
    kbd_update_preview();

    /* Satır 1: sayfa değiştirme (< [a-m] >) */
    lv_obj_t *bp = kbd_make_btn(s, 113, 190, 68, 50, "<", c_border_idle(), c_text(), NULL);
    lv_obj_add_event_cb(bp, kbd_page_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *bm = kbd_make_btn(s, 186, 190, 94, 50, KBD_NAMES[s_kbd_page], c_border_idle(), c_accent(), &s_kbd_page_lbl);
    lv_obj_add_event_cb(bm, kbd_page_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *bn = kbd_make_btn(s, 285, 190, 68, 50, ">", c_border_idle(), c_text(), NULL);
    lv_obj_add_event_cb(bn, kbd_page_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    /* Satır 2: GÖR/GİZ (veya 123), SİL, OK */
    lv_obj_t *be = kbd_make_btn(s, 118, 250, 68, 52,
                                s_kbd_secret ? (s_kbd_show ? "G\xC4\xB0Z" : "G\xC3\x96R") : "123",
                                c_border_idle(), c_text(), &s_kbd_eye_lbl);
    lv_obj_add_event_cb(be, kbd_eye_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bs = kbd_make_btn(s, 192, 250, 70, 52, "S\xC4\xB0L", c_border_idle(), c_text(), NULL);
    lv_obj_add_event_cb(bs, kbd_bksp_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bo = kbd_make_btn(s, 268, 250, 82, 52, "OK", c_accent(), c_accent(), NULL);
    lv_obj_add_event_cb(bo, kbd_ok_cb, LV_EVENT_CLICKED, NULL);

    /* Satır 3: BOŞ ve İPTAL */
    lv_obj_t *bsp = kbd_make_btn(s, 139, 314, 88, 40, "BO\xC5\x9E", c_border_idle(), c_dim(), NULL);
    lv_obj_add_event_cb(bsp, kbd_space_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bc = kbd_make_btn(s, 239, 314, 88, 40, "\xC4\xB0PTAL", c_border_idle(), c_dim(), NULL);
    lv_obj_add_event_cb(bc, kbd_cancel_cb, LV_EVENT_CLICKED, NULL);

    return s;
}

void ui_kbd_open(const char *title, const char *initial, bool secret, ui_kbd_cb_t cb)
{
    s_kbd_prev_kind = (s_kind == K_KBD) ? K_APPS : s_kind;
    s_kbd_cb = cb;
    s_kbd_secret = secret;
    s_kbd_show = !secret;
    s_kbd_page = 0;
    snprintf(s_kbd_title, sizeof s_kbd_title, "%s", title ? title : "MET\xC4\xB0N");
    snprintf(s_kbd_buf, sizeof s_kbd_buf, "%s", initial ? initial : "");
    goto_kind(K_KBD);
}

/* ---------- ayarlar ---------- */
static const char *const WIFI_TXT[] = { "Otomatik", "A\xC3\xA7\xC4\xB1k", "Kapal\xC4\xB1" };
static const uint8_t TO_VAL[] = { 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 0 };
#define TO_N ((int)(sizeof TO_VAL / sizeof TO_VAL[0]))

static void fmt_timeout(char *buf, size_t n, uint32_t sec)
{
    if (sec == 0) snprintf(buf, n, "S\xC3\x9CREKL\xC4\xB0 A\xC3\x87IK");
    else snprintf(buf, n, "%lu sn", (unsigned long)sec);
}

static void settings_refresh(void)
{
    char b[36];
    if (s_set_val[0]) { snprintf(b, sizeof b, "%lu%%", (unsigned long)g_set.brightness); lv_label_set_text(s_set_val[0], b); }
    if (s_set_val[1]) { fmt_timeout(b, sizeof b, (uint32_t)g_set.timeout_s); lv_label_set_text(s_set_val[1], b); }
    if (s_set_val[2]) lv_label_set_text(s_set_val[2], g_set.night ? "GECE" : "G\xC3\x9CN");
    if (s_set_val[3]) lv_label_set_text(s_set_val[3], FACE_NAMES[g_set.face < FACE_COUNT ? g_set.face : 0]);
    if (s_set_val[4]) lv_label_set_text(s_set_val[4], WIFI_TXT[g_set.wifi_mode < 3 ? g_set.wifi_mode : 0]);
    if (s_set_val[5]) {
#if UI_HAS_WIFI
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK && ap.ssid[0] != '\0') {
            memcpy(b, ap.ssid, 32);
            b[32] = '\0';
            lv_label_set_text(s_set_val[5], b);
        } else {
            lv_label_set_text(s_set_val[5], "A\xC4\x9F Se\xC3\xA7");
        }
#else
        lv_label_set_text(s_set_val[5], "Yok");
#endif
    }
    if (s_set_val[6]) lv_label_set_text(s_set_val[6], g_set.dbl_tap_wake ? "A\xC3\x87IK" : "KAPALI");
    if (s_set_val[7]) lv_label_set_text(s_set_val[7], g_set.fsk_listen ? "A\xC3\x87IK" : "KAPALI");
    if (s_set_val[8]) lv_label_set_text(s_set_val[8], g_set.mute ? "A\xC3\x87IK" : "KAPALI");
}

static void set_item_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    switch (i) {
    case 0: goto_kind(K_BRIGHTNESS); return;
    case 1: goto_kind(K_TIMEOUT);    return;
    case 2: g_set.night = !g_set.night; theme_set_night(g_set.night); settings_save(); ui_nav_rebuild(); return;
    case 3: g_set.face = (uint8_t)((g_set.face + 1) % FACE_COUNT); break;
    case 4: g_set.wifi_mode = (uint8_t)((g_set.wifi_mode + 1) % 3); break;
    case 5:
#if UI_HAS_WIFI
        wifi_open_screen();
#else
        goto_kind(K_WIFI);
#endif
        return;
    case 6: g_set.dbl_tap_wake = !g_set.dbl_tap_wake; break;
    case 7: g_set.fsk_listen = !g_set.fsk_listen; break;
    case 8: g_set.mute = !g_set.mute; break;
    case 9: goto_kind(K_APPS); return;
    default: return;
    }
    settings_save();
    settings_refresh();
}

static lv_obj_t *build_settings(void)
{
    static const char *const NAMES[10] = {
        "PARLAKLIK",
        "EKRAN S\xC3\x9CRES\xC4\xB0",
        "MOD",
        "KADRAN",
        "WI-FI",
        "WI-FI A\xC4\x9ELARI",
        "\xC3\x87\xC4\xB0" "FT DOKUNMA",
        "FSK D\xC4\xB0NLEME",
        "SESS\xC4\xB0Z",
        "GER\xC4\xB0",
    };
    lv_obj_t *s = w_screen();
    lv_obj_t *box = create_big_list(s, "AYARLAR");

    for (int i = 0; i < 10; i++) {
        lv_obj_t *c = add_big_card(box);
        if (i < 9) {
            lv_obj_t *t = lv_label_create(c);
            lv_label_set_text(t, NAMES[i]);
            lv_obj_set_style_text_font(t, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(t, c_dim(), 0);
            lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);

            lv_obj_t *v = lv_label_create(c);
            lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
            lv_obj_set_width(v, 280);
            lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_font(v, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(v, c_dim(), 0);
            lv_obj_align(v, LV_ALIGN_BOTTOM_MID, 0, -14);
            s_set_val[i] = v;
        } else {
            lv_obj_t *t = lv_label_create(c);
            lv_label_set_text(t, NAMES[i]);
            lv_obj_set_style_text_font(t, &barlow_bold_28, 0);
            lv_obj_set_style_text_color(t, c_dim(), 0);
            lv_obj_center(t);
        }
        lv_obj_add_event_cb(c, set_item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    settings_refresh();
    lv_obj_update_layout(s);
    list_update_focus(box);
    return s;
}

/* ---------- parlaklık ekranı ---------- */
static void bright_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    int v = lv_slider_get_value(sl);
    if (v < 5) v = 5;
    if (v > 100) v = 100;
    g_set.brightness = (uint8_t)v;
    if (s_bright_lbl) {
        char b[16];
        snprintf(b, sizeof b, "%d%%", v);
        lv_label_set_text(s_bright_lbl, b);
    }
    pm_apply_brightness();
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) settings_save();
}

static void bright_ok_cb(lv_event_t *e)
{
    (void)e;
    settings_save();
    goto_kind(K_SETTINGS);
}

static lv_obj_t *build_brightness(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_set_style_bg_color(s, c_bg(), 0);

    w_label_at(s, &barlow_bold_20, c_dim(), "PARLAKLIK", SCR_C, 66);

    char b[16];
    snprintf(b, sizeof b, "%lu%%", (unsigned long)g_set.brightness);
    s_bright_lbl = lv_label_create(s);
    lv_label_set_text(s_bright_lbl, b);
    lv_obj_set_style_text_font(s_bright_lbl, &barlow_bold_28, 0);
    lv_obj_set_style_text_color(s_bright_lbl, c_text(), 0);
    lv_obj_align(s_bright_lbl, LV_ALIGN_TOP_MID, 0, 128);
    lv_obj_update_layout(s);
    lv_obj_set_style_transform_pivot_x(s_bright_lbl, lv_obj_get_width(s_bright_lbl) / 2, 0);
    lv_obj_set_style_transform_pivot_y(s_bright_lbl, lv_obj_get_height(s_bright_lbl) / 2, 0);
    lv_obj_set_style_transform_scale(s_bright_lbl, 448, 0);

    lv_obj_t *sl = lv_slider_create(s);
    lv_obj_set_size(sl, 340, 38);
    lv_obj_set_pos(sl, SCR_C - 170, 224);
    lv_slider_set_range(sl, 5, 100);
    lv_slider_set_value(sl, g_set.brightness, LV_ANIM_OFF);
    lv_obj_set_style_radius(sl, 19, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, 19, LV_PART_INDICATOR);
    lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_bg_color(sl, c_border_idle(), LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, c_accent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0xFFFFFF), LV_PART_KNOB);
    lv_obj_set_style_border_width(sl, 4, LV_PART_KNOB);
    lv_obj_set_style_border_color(sl, c_accent(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 10, LV_PART_KNOB);
    lv_obj_add_event_cb(sl, bright_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, bright_slider_cb, LV_EVENT_RELEASED, NULL);

    lv_obj_t *ok = lv_obj_create(s);
    lv_obj_remove_flag(ok, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ok, 240, 74);
    lv_obj_set_pos(ok, SCR_C - 120, 322);
    lv_obj_set_style_radius(ok, 22, 0);
    lv_obj_set_style_bg_color(ok, c_card(), 0);
    lv_obj_set_style_border_width(ok, 3, 0);
    lv_obj_set_style_border_color(ok, c_accent(), 0);
    lv_obj_t *ol = lv_label_create(ok);
    lv_label_set_text(ol, "TAMAM");
    lv_obj_set_style_text_font(ol, &barlow_bold_28, 0);
    lv_obj_set_style_text_color(ol, c_text(), 0);
    lv_obj_center(ol);
    lv_obj_add_event_cb(ok, bright_ok_cb, LV_EVENT_CLICKED, NULL);
    return s;
}

/* ---------- ekran süresi seçici ---------- */
static void timeout_pick_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= TO_N) return;
    g_set.timeout_s = TO_VAL[idx];
    settings_save();
    lv_display_trigger_activity(NULL);
    goto_kind(K_SETTINGS);
}

static lv_obj_t *build_timeout(void)
{
    lv_obj_t *s = w_screen();
    lv_obj_t *box = create_big_list(s, "EKRAN S\xC3\x9CRES\xC4\xB0");
    lv_obj_t *cur = NULL;

    for (int i = 0; i < TO_N; i++) {
        char txt[32];
        fmt_timeout(txt, sizeof txt, TO_VAL[i]);
        lv_obj_t *c = add_big_card(box);
        bool is_sel = (TO_VAL[i] == g_set.timeout_s);
        lv_obj_set_user_data(c, (void *)(intptr_t)(is_sel ? 1 : 0));
        lv_obj_t *l = lv_label_create(c);
        lv_label_set_text(l, txt);
        lv_obj_set_style_text_font(l, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(l, is_sel ? c_text() : c_dim(), 0);
        lv_obj_center(l);
        lv_obj_add_event_cb(c, timeout_pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        if (is_sel) cur = c;
    }

    lv_obj_update_layout(s);
    if (cur) {
        lv_obj_scroll_to_view(cur, LV_ANIM_OFF);
        lv_obj_update_layout(s);
    }
    list_update_focus(box);
    return s;
}

/* ---------- alt uygulamalar ---------- */
static lv_obj_t *build_app(void)
{
    lv_obj_t *s = NULL;
    switch (s_app_id) {
    case 0:  s = ui_radar_build(); break;
    case 1:  s = ui_msgs_build(); break;
    case 4:  s = ui_quake_list_build(); break;
    case 6:  s = ui_media_build(); break;
    case 7:  s = ui_camera_build(); break;
    case 8:  s = ui_fsk_build(); break;
    case 10: s = ui_list_build(); break;
    case 12: s = ui_wa_build(); break;
    case 20: case 21: case 22: case 23: s = ui_msgs_dispatch(s_app_id); break;
    case 24: s = ui_wa_detail_build(); break;
    case 25: s = ui_wa_voice_build(); break;
    default: s = w_screen(); w_label_at(s, &barlow_bold_28, c_text(), "-", SCR_C, 200); break;
    }
    return s;
}

static lv_obj_t *build(kind_t k)
{
    switch (k) {
    case K_SPLASH:     return build_splash();
    case K_APPS:       return build_apps();
    case K_SETTINGS:   return build_settings();
    case K_BRIGHTNESS: return build_brightness();
    case K_TIMEOUT:    return build_timeout();
    case K_WIFI:       return build_wifi();
    case K_KBD:        return build_kbd();
    case K_APP:        return build_app();
    default: {
        lv_obj_t *s = face_create(eff_face());
        lv_obj_add_event_cb(s, face_long_cb, LV_EVENT_LONG_PRESSED, NULL);
        return s;
    }
    }
}

/* ---------- kilit kaldırıldı ---------- */
void ui_lock_show(void) {}
bool ui_is_locked(void) { return false; }

/* ---------- şarj ekranı ---------- */
void ui_charge_update(uint8_t pct, uint32_t mv, int8_t dx, int8_t dy)
{
    if (!s_chg_root) return;
    if (pct > 100) pct = 100;
    lv_color_t col = (pct >= 100) ? lv_color_hex(0x22C55E) : lv_color_hex(0xFF6A00);
    lv_arc_set_value(s_chg_arc, mv > 0 ? pct : 0);
    lv_obj_set_style_arc_color(s_chg_arc, col, LV_PART_INDICATOR);

    char b[24];
    if (mv > 0) snprintf(b, sizeof b, "%u%%", (unsigned)pct);
    else snprintf(b, sizeof b, "--%%");
    lv_label_set_text(s_chg_pct, b);
    lv_obj_set_style_text_color(s_chg_pct, col, 0);

    lv_label_set_text(s_chg_st, (mv > 0 && pct >= 100) ? "DOLDU" : "\xC5\x9EARJ OLUYOR");

    if (mv > 0) snprintf(b, sizeof b, "%lu.%02lu V", (unsigned long)(mv / 1000u), (unsigned long)((mv % 1000u) / 10u));
    else b[0] = '\0';
    lv_label_set_text(s_chg_mv, b);

    lv_obj_set_pos(s_chg_inner, 28 + dx, 28 + dy);
    lv_obj_update_layout(s_chg_inner);
    lv_obj_set_style_transform_pivot_x(s_chg_pct, lv_obj_get_width(s_chg_pct) / 2, 0);
    lv_obj_set_style_transform_pivot_y(s_chg_pct, lv_obj_get_height(s_chg_pct) / 2, 0);
}

void ui_charge_set(bool on, uint8_t pct, uint32_t mv)
{
    if (!s_chg_root) {
        s_chg_root = lv_obj_create(lv_layer_sys());
        lv_obj_remove_flag(s_chg_root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(s_chg_root, SCR_W, SCR_W);
        lv_obj_set_style_radius(s_chg_root, 0, 0);
        lv_obj_set_style_border_width(s_chg_root, 0, 0);
        lv_obj_set_style_bg_color(s_chg_root, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(s_chg_root, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_all(s_chg_root, 0, 0);

        s_chg_inner = lv_obj_create(s_chg_root);
        lv_obj_remove_flag(s_chg_inner, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(s_chg_inner, 410, 410);
        lv_obj_set_pos(s_chg_inner, 28, 28);
        lv_obj_set_style_bg_opa(s_chg_inner, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_chg_inner, 0, 0);
        lv_obj_set_style_pad_all(s_chg_inner, 0, 0);

        s_chg_arc = lv_arc_create(s_chg_inner);
        lv_obj_set_size(s_chg_arc, 396, 396);
        lv_obj_center(s_chg_arc);
        lv_arc_set_rotation(s_chg_arc, 270);
        lv_arc_set_bg_angles(s_chg_arc, 0, 360);
        lv_arc_set_range(s_chg_arc, 0, 100);
        lv_obj_remove_style(s_chg_arc, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(s_chg_arc, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(s_chg_arc, 14, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_chg_arc, 14, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_chg_arc, lv_color_hex(0x262C34), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_chg_arc, lv_color_hex(0xFF6A00), LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(s_chg_arc, true, LV_PART_INDICATOR);

        s_chg_st = lv_label_create(s_chg_inner);
        lv_obj_set_style_text_font(s_chg_st, &barlow_bold_20, 0);
        lv_obj_set_style_text_color(s_chg_st, lv_color_hex(0x8C95A2), 0);
        lv_obj_align(s_chg_st, LV_ALIGN_CENTER, 0, -78);

        s_chg_pct = lv_label_create(s_chg_inner);
        lv_obj_set_style_text_font(s_chg_pct, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(s_chg_pct, lv_color_hex(0xFF6A00), 0);
        lv_obj_set_style_transform_scale(s_chg_pct, 512, 0);
        lv_obj_align(s_chg_pct, LV_ALIGN_CENTER, 0, -4);

        s_chg_mv = lv_label_create(s_chg_inner);
        lv_obj_set_style_text_font(s_chg_mv, &barlow_bold_20, 0);
        lv_obj_set_style_text_color(s_chg_mv, lv_color_hex(0x76808E), 0);
        lv_obj_align(s_chg_mv, LV_ALIGN_CENTER, 0, 76);

        lv_obj_add_flag(s_chg_root, LV_OBJ_FLAG_HIDDEN);
    }

    if (on) {
        ui_charge_update(pct, mv, 0, 0);
        lv_obj_remove_flag(s_chg_root, LV_OBJ_FLAG_HIDDEN);
        if (s_shield) lv_obj_move_foreground(s_shield);
        if (s_off_arc) lv_obj_move_foreground(s_off_arc);
        if (s_off_cover) lv_obj_move_foreground(s_off_cover);
    } else {
        lv_obj_add_flag(s_chg_root, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---------- kalkan: ekran kapalı/şarj ekranındayken dokunuşları yutar ---------- */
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
        lv_obj_set_style_radius(s_shield, 0, 0);
        lv_obj_set_style_border_width(s_shield, 0, 0);
        lv_obj_set_style_bg_color(s_shield, lv_color_black(), 0);
        lv_obj_add_event_cb(s_shield, shield_cb, LV_EVENT_CLICKED, NULL);
    }
    lv_obj_set_style_bg_opa(s_shield, opaque_black ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    if (on) {
        lv_obj_remove_flag(s_shield, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_shield);
    } else {
        lv_obj_add_flag(s_shield, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---------- kapatma halkası (uzun basış) ---------- */
void ui_shutdown_overlay(int pct)
{
    if (!s_off_arc) {
        s_off_arc = lv_arc_create(lv_layer_sys());
        lv_obj_set_size(s_off_arc, 450, 450);
        lv_obj_center(s_off_arc);
        lv_arc_set_rotation(s_off_arc, 270);
        lv_arc_set_bg_angles(s_off_arc, 0, 360);
        lv_arc_set_range(s_off_arc, 0, 100);
        lv_obj_remove_style(s_off_arc, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(s_off_arc, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(s_off_arc, 6, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_off_arc, 6, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_off_arc, c_border_idle(), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_off_arc, lv_color_hex(0xC61A1A), LV_PART_INDICATOR);
    }
    if (pct < 0) {
        lv_obj_add_flag(s_off_arc, LV_OBJ_FLAG_HIDDEN);
        if (s_off_cover) lv_obj_add_flag(s_off_cover, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_remove_flag(s_off_arc, LV_OBJ_FLAG_HIDDEN);
    lv_arc_set_value(s_off_arc, pct);
    lv_obj_move_foreground(s_off_arc);
    if (pct >= 100) {
        if (!s_off_cover) {
            s_off_cover = lv_obj_create(lv_layer_sys());
            lv_obj_set_size(s_off_cover, SCR_W, SCR_W);
            lv_obj_set_style_radius(s_off_cover, 0, 0);
            lv_obj_set_style_border_width(s_off_cover, 0, 0);
            lv_obj_set_style_bg_color(s_off_cover, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(s_off_cover, LV_OPA_COVER, 0);
            w_label_at(s_off_cover, &gunplay_40, lv_color_hex(0xC61A1A), "BUSAR", SCR_C, 190);
            w_label_at(s_off_cover, &barlow_med_20, c_dim(), "Kapat\xC4\xB1l\xC4\xB1yor", SCR_C, 245);
        }
        lv_obj_remove_flag(s_off_cover, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_off_cover);
        lv_obj_move_foreground(s_off_arc);
    }
}

/* ---------- başlatma / tik ---------- */
void ui_tick_1s(void)
{
    if (!s_in_splash && s_kind == K_FACE) face_update();
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    ui_tick_1s();
}

static void ovl_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_in_splash) ui_overlay_poll();
}

void ui_nav_init(void)
{
    ESP_LOGI(TAG, "ui_nav_init: start (to=%lus b=%lu)",
             (unsigned long)g_set.timeout_s, (unsigned long)g_set.brightness);
    theme_set_night(g_set.night);
    s_in_splash = true;
    s_kind = K_SPLASH;
    load_scr(build_splash(), false);

    lv_timer_t *sp = lv_timer_create(splash_done_cb, 1500, NULL);
    lv_timer_set_repeat_count(sp, 1);

    lv_timer_create(tick_cb, 1000, NULL);
    lv_timer_create(ovl_cb, 500, NULL);
    ESP_LOGI(TAG, "ui_nav_init: done");
}
