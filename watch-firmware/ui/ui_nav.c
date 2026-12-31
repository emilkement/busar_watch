/* Ekran yöneticisi: 1.5 sn BUSAR açılış, büyük dikey listeler, parlaklık, ekran süresi ve alt uygulamalar. */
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
    K_APP
} kind_t;

static kind_t s_kind = K_SPLASH;
static int s_app_id;
static bool s_in_splash = true;
static lv_obj_t *s_scr;
static lv_obj_t *s_shield, *s_off_arc, *s_off_cover;
static lv_obj_t *s_set_val[8];
static lv_obj_t *s_bright_lbl;
static uint32_t s_last_tap;

/* ---------- tema renk yardımcıları (Gece modunda P->*, normalde siyah + turuncu) ---------- */
static lv_color_t c_bg(void)          { return g_set.night ? P->bg     : lv_color_hex(0x000000); }
static lv_color_t c_card(void)        { return g_set.night ? P->panel  : lv_color_hex(0x1E2228); }
static lv_color_t c_card_dim(void)    { return g_set.night ? P->panel  : lv_color_hex(0x14171C); }
static lv_color_t c_border_idle(void) { return g_set.night ? P->line   : lv_color_hex(0x2D333B); }
static lv_color_t c_accent(void)      { return g_set.night ? P->accent : lv_color_hex(0xFF6A00); }
static lv_color_t c_text(void)        { return g_set.night ? P->text   : lv_color_hex(0xFFFFFF); }
static lv_color_t c_dim(void)         { return g_set.night ? P->dim    : lv_color_hex(0x8C95A2); }

/* ---------- ortak ekran geçişleri ---------- */
static int eff_face(void) { return g_set.driving ? 4 : g_set.face; }

static void gesture_cb(lv_event_t *e);
static lv_obj_t *build(kind_t k);

static void load_scr(lv_obj_t *scr, bool with_gesture)
{
    if (with_gesture) lv_obj_add_event_cb(scr, gesture_cb, LV_EVENT_GESTURE, NULL);
    lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, true);
    s_scr = scr;
}

static void goto_kind(kind_t k)
{
    ESP_LOGI(TAG, "goto_kind: %d -> %d (app=%d)", (int)s_kind, (int)k, s_app_id);
    memset(s_set_val, 0, sizeof s_set_val);
    s_bright_lbl = NULL;
    s_in_splash = (k == K_SPLASH);
    s_kind = k;
    load_scr(build(k), k != K_SPLASH && k != K_BRIGHTNESS);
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
    if (s_kind == K_BRIGHTNESS || s_kind == K_TIMEOUT) goto_kind(K_SETTINGS);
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

/* ---------- büyük dikey liste yardımcıları ---------- */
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

    for (uint32_t i = 0; i < cnt; i++) {
        lv_obj_t *ch = lv_obj_get_child(box, (int32_t)i);
        bool foc = (i == best);
        lv_obj_set_style_border_color(ch, foc ? c_accent() : c_border_idle(), 0);
        lv_obj_set_style_border_width(ch, foc ? 3 : 1, 0);
        lv_obj_set_style_bg_color(ch, foc ? c_card() : c_card_dim(), 0);
        lv_obj_set_style_opa(ch, foc ? LV_OPA_COVER : LV_OPA_60, 0);
    }

    lv_obj_t *arc = (lv_obj_t *)lv_obj_get_user_data(box);
    if (arc) {
        int32_t sy = lv_obj_get_scroll_y(box);
        int32_t max_s = sy + lv_obj_get_scroll_bottom(box);
        if (max_s <= 0) {
            lv_obj_add_flag(arc, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(arc, LV_OBJ_FLAG_HIDDEN);
            if (sy < 0) sy = 0;
            if (sy > max_s) sy = max_s;
            int32_t start = (sy * 48) / max_s;
            lv_arc_set_angles(arc, (lv_value_precise_t)start, (lv_value_precise_t)(start + 22));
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
        lv_obj_set_style_bg_opa(hdr, LV_OPA_90, 0);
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
    lv_obj_set_style_bg_color(c, c_card(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_color(c, c_border_idle(), 0);
    lv_obj_set_style_pad_all(c, 0, 0);
    return c;
}

static void add_simple_icon(lv_obj_t *p, int app_id)
{
    lv_obj_t *ic = lv_obj_create(p);
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ic, 44, 44);
    lv_obj_set_pos(ic, 20, 24);
    lv_obj_set_style_bg_opa(ic, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ic, 0, 0);
    lv_obj_set_style_pad_all(ic, 0, 0);

    if (app_id == 0 || app_id == 2) {           /* Radar / Konvoy: iç içe halka */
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
    } else if (app_id == 1 || app_id == 12) {   /* Mesajlar / WhatsApp: balon */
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
    } else if (app_id == 10) {                  /* Liste: 3 yatay çizgi */
        for (int i = 0; i < 3; i++) {
            lv_obj_t *ln = lv_obj_create(ic);
            lv_obj_remove_flag(ln, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(ln, 32, 5); lv_obj_set_pos(ln, 6, 9 + i * 11);
            lv_obj_set_style_radius(ln, 2, 0);
            lv_obj_set_style_bg_color(ln, i == 0 ? c_accent() : c_text(), 0);
            lv_obj_set_style_border_width(ln, 0, 0);
        }
    } else if (app_id == 11) {                  /* Ayarlar: kalın halka */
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
    } else if (app_id == 5 || app_id == 9) {    /* Saat / Pusula */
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
    } else {                                    /* Diğerleri: sade vurgu rozeti */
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
    lv_obj_set_style_transform_scale(lbl, 512, 0);  /* gunplay_40 * 2x: tam ekran BUSAR */
    return s;
}

/* ---------- ana menü: büyük dikey liste ---------- */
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
        lv_obj_set_style_text_color(l, c_text(), 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 76, 0);
        lv_obj_add_event_cb(c, menu_item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)MENU_ITEMS[i].id);
        if (MENU_ITEMS[i].id == 0) focus_obj = c;
    }

    lv_obj_update_layout(s);
    if (focus_obj) lv_obj_scroll_to_view(focus_obj, LV_ANIM_OFF);
    list_update_focus(box);
    return s;
}

/* ---------- ayarlar: büyük dikey liste ---------- */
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
    char b[32];
    if (s_set_val[0]) { snprintf(b, sizeof b, "%lu%%", (unsigned long)g_set.brightness); lv_label_set_text(s_set_val[0], b); }
    if (s_set_val[1]) { fmt_timeout(b, sizeof b, (uint32_t)g_set.timeout_s); lv_label_set_text(s_set_val[1], b); }
    if (s_set_val[2]) lv_label_set_text(s_set_val[2], g_set.night ? "GECE" : "G\xC3\x9CN");
    if (s_set_val[3]) lv_label_set_text(s_set_val[3], FACE_NAMES[g_set.face < FACE_COUNT ? g_set.face : 0]);
    if (s_set_val[4]) lv_label_set_text(s_set_val[4], WIFI_TXT[g_set.wifi_mode < 3 ? g_set.wifi_mode : 0]);
    if (s_set_val[5]) lv_label_set_text(s_set_val[5], g_set.dbl_tap_wake ? "A\xC3\x87IK" : "KAPALI");
    if (s_set_val[6]) lv_label_set_text(s_set_val[6], g_set.fsk_listen ? "A\xC3\x87IK" : "KAPALI");
    if (s_set_val[7]) lv_label_set_text(s_set_val[7], g_set.mute ? "A\xC3\x87IK" : "KAPALI");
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
    case 5: g_set.dbl_tap_wake = !g_set.dbl_tap_wake; break;
    case 6: g_set.fsk_listen = !g_set.fsk_listen; break;
    case 7: g_set.mute = !g_set.mute; break;
    case 8: goto_kind(K_APPS); return;
    default: return;
    }
    settings_save();
    settings_refresh();
}

static lv_obj_t *build_settings(void)
{
    static const char *const NAMES[9] = {
        "PARLAKLIK",
        "EKRAN S\xC3\x9CRES\xC4\xB0",
        "MOD",
        "KADRAN",
        "WI-FI",
        "\xC3\x87\xC4\xB0" "FT DOKUNMA",
        "FSK D\xC4\xB0NLEME",
        "SESS\xC4\xB0Z",
        "GER\xC4\xB0",
    };
    lv_obj_t *s = w_screen();
    lv_obj_t *box = create_big_list(s, "AYARLAR");

    for (int i = 0; i < 9; i++) {
        lv_obj_t *c = add_big_card(box);
        if (i < 8) {
            lv_obj_t *t = lv_label_create(c);
            lv_label_set_text(t, NAMES[i]);
            lv_obj_set_style_text_font(t, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(t, c_text(), 0);
            lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 16);

            lv_obj_t *v = lv_label_create(c);
            lv_obj_set_style_text_font(v, &barlow_bold_20, 0);
            lv_obj_set_style_text_color(v, c_accent(), 0);
            lv_obj_align(v, LV_ALIGN_BOTTOM_MID, 0, -16);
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

/* ---------- parlaklık ekranı (büyük kaydırıcı) ---------- */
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
    lv_obj_set_style_border_width(ok, 2, 0);
    lv_obj_set_style_border_color(ok, c_accent(), 0);
    lv_obj_t *ol = lv_label_create(ok);
    lv_label_set_text(ol, "TAMAM");
    lv_obj_set_style_text_font(ol, &barlow_bold_28, 0);
    lv_obj_set_style_text_color(ol, c_text(), 0);
    lv_obj_center(ol);
    lv_obj_add_event_cb(ok, bright_ok_cb, LV_EVENT_CLICKED, NULL);
    return s;
}

/* ---------- ekran süresi seçici (5..60 sn + Sürekli Açık) ---------- */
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
        lv_obj_t *l = lv_label_create(c);
        lv_label_set_text(l, txt);
        lv_obj_set_style_text_font(l, &barlow_bold_28, 0);
        lv_obj_set_style_text_color(l, TO_VAL[i] == g_set.timeout_s ? c_accent() : c_text(), 0);
        lv_obj_center(l);
        lv_obj_add_event_cb(c, timeout_pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        if (TO_VAL[i] == g_set.timeout_s) cur = c;
    }

    lv_obj_update_layout(s);
    if (cur) lv_obj_scroll_to_view(cur, LV_ANIM_OFF);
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

/* ---------- kalkan: ekran kapalıyken tamamen siyah ---------- */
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
    if (on) lv_obj_remove_flag(s_shield, LV_OBJ_FLAG_HIDDEN);
    else    lv_obj_add_flag(s_shield, LV_OBJ_FLAG_HIDDEN);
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
