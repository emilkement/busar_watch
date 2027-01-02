/* 5 kadran. Ana Ekran (0): saf siyah AMOLED, dis halka cizgileri, buyuk saat, tarih ve hava durumu. */
#include "ui_faces.h"
#include "ui_widgets.h"
#include "app_state.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

const char *const FACE_NAMES[FACE_COUNT] = { "Ana Ekran", "Saha Pusula", "SAR Operasyon", "Minimal", "Ara\xC3\xA7 / Konsol" };
static const char *const DAYS_SHORT[7] = {
    "PAZ", "PZT", "SAL", "\xC3\x87" "AR", "PER", "CUM", "CMT"
};
static const char *const MONTHS_SHORT[12] = {
    "OCA", "\xC5\x9E" "UB", "MAR", "N\xC4\xB0" "S", "MAY", "HAZ",
    "TEM", "A\xC4\x9E" "U", "EYL", "EK\xC4\xB0", "KAS", "ARA"
};

static int s_face = -1;
static int s_dx, s_dy;

static lv_obj_t *o_time, *o_date, *o_bat, *o_bat_fill, *o_ble_lbl;
static lv_obj_t *o_b[4], *o_sum, *o_hdg, *o_spd, *o_alt;
static lv_obj_t *o_north, *o_navbar;
static lv_obj_t *o_c[4], *o_c_lbl[4];
static lv_obj_t *o_wx_temp, *o_wx_sun, *o_wx_cbase, *o_wx_ctop, *o_wx_drop1, *o_wx_drop2, *o_wx_dash;
static lv_obj_t *o_alert_pill, *o_alert_lbl;

/* Gereksiz yeniden cizimi onleyen degisim onbellegi */
static bool    s_cache_valid;
static int     s_last_min, s_last_mday, s_last_mon, s_last_wday, s_last_year;
static bool    s_last_time_ok;
static uint8_t s_last_bat_pct;
static uint32_t s_last_bat_mv_cv;
static bool    s_last_bat_has, s_last_usb;
static bool    s_last_ble, s_last_wifi, s_last_mqtt, s_last_fsk;
static bool    s_last_wx_valid, s_last_wx_day;
static int16_t s_last_wx_tx10;
static uint8_t s_last_wx_code;
static int     s_last_alerts;
static char    s_last_alert_txt[48];

/* 60 adet kadran cizgi ofseti (tek seferde hesaplanir) */
static bool  s_tick_ready;
static float s_tick_sin[60];
static float s_tick_cos[60];

static inline lv_color_t f_bg(void)     { return g_set.night ? P->bg     : lv_color_hex(0x000000); }
static inline lv_color_t f_card(void)   { return g_set.night ? P->panel  : lv_color_hex(0x161B22); }
static inline lv_color_t f_line(void)   { return g_set.night ? P->line   : lv_color_hex(0x28303C); }
static inline lv_color_t f_tick(void)   { return g_set.night ? P->line   : lv_color_hex(0x343C47); }
static inline lv_color_t f_accent(void) { return g_set.night ? P->accent : lv_color_hex(0xFF6A00); }
static inline lv_color_t f_text(void)   { return g_set.night ? P->text   : lv_color_hex(0xFFFFFF); }
static inline lv_color_t f_dim(void)    { return g_set.night ? P->dim    : lv_color_hex(0x8A94A2); }

static bool now_tm(struct tm *t)
{
    time_t n = time(NULL);
    if (n < 1735689600) return false;            /* 2025-01-01 oncesi = saat senkron degil */
    localtime_r(&n, t);
    return true;
}

static void fmt_time(char *b, size_t n, bool ok, const struct tm *t)
{
    if (ok) snprintf(b, n, "%02d:%02d", t->tm_hour, t->tm_min);
    else snprintf(b, n, "--:--");
}

static void badge_set(lv_obj_t *l, bool on)
{
    if (l) lv_obj_set_style_text_color(l, on ? P->ok : f_line(), 0);
}

static void badge_row(lv_obj_t *s, int y)
{
    static const char *const N[4] = { "BLE", "WIFI", "MQTT", "FSK" };
    for (int i = 0; i < 4; i++) {
        o_b[i] = w_label(s, &gunplay_24, f_line(), N[i]);
        lv_obj_set_pos(o_b[i], 78 + i * 86 - (i == 1 ? 6 : 0), y);
    }
}

static void ring(lv_obj_t *s, int r, lv_color_t c)
{
    lv_obj_t *a = lv_obj_create(s);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(a, r * 2, r * 2);
    lv_obj_center(a);
    lv_obj_set_style_radius(a, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(a, 1, 0);
    lv_obj_set_style_border_color(a, c, 0);
    lv_obj_set_style_pad_all(a, 0, 0);
}

static void dial_draw_cb(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (!obj || !layer) return;

    if (!s_tick_ready) {
        for (int i = 0; i < 60; i++) {
            float a = (float)i * ((float)M_PI / 30.0f);
            s_tick_sin[i] = sinf(a);
            s_tick_cos[i] = cosf(a);
        }
        s_tick_ready = true;
    }

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);
    float cx = (float)(coords.x1 + coords.x2) * 0.5f;
    float cy = (float)(coords.y1 + coords.y2) * 0.5f;

    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.opa = LV_OPA_COVER;
    dsc.round_start = 1;
    dsc.round_end = 1;

    lv_color_t c_acc = f_accent();
    lv_color_t c_min = f_tick();

    for (int i = 0; i < 60; i++) {
        bool is_card = (i % 15 == 0);
        bool is_hour = (i % 5 == 0);
        float r_out = 221.0f;
        float r_in = is_card ? 201.0f : (is_hour ? 207.0f : 213.0f);
        dsc.width = is_card ? 3 : (is_hour ? 2 : 1);
        dsc.color = is_hour ? c_acc : c_min;
        dsc.p1.x = (lv_value_precise_t)(cx + r_in * s_tick_sin[i]);
        dsc.p1.y = (lv_value_precise_t)(cy - r_in * s_tick_cos[i]);
        dsc.p2.x = (lv_value_precise_t)(cx + r_out * s_tick_sin[i]);
        dsc.p2.y = (lv_value_precise_t)(cy - r_out * s_tick_cos[i]);
        lv_draw_line(layer, &dsc);
    }
}

static lv_obj_t *mk_shape(lv_obj_t *p, int x, int y, int w, int h, int rad, lv_color_t bg)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, rad, 0);
    lv_obj_set_style_bg_color(o, bg, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    return o;
}

static void wx_icon_update(bool valid, uint8_t code, bool is_day)
{
    if (!o_wx_sun || !o_wx_cbase || !o_wx_ctop || !o_wx_drop1 || !o_wx_drop2 || !o_wx_dash) return;

    if (!valid) {
        lv_obj_add_flag(o_wx_sun, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_cbase, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_ctop, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop2, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_dash, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_add_flag(o_wx_dash, LV_OBJ_FLAG_HIDDEN);
    lv_color_t sun_col = g_set.night ? f_accent() : (is_day ? lv_color_hex(0xFFB020) : lv_color_hex(0xC2CCDA));
    lv_color_t cld_col = g_set.night ? f_dim() : lv_color_hex(0xD8E0EA);
    bool is_clear  = (code == 0);
    bool is_partly = (code == 1 || code == 2);
    bool is_snow   = (code >= 71 && code <= 77) || code == 85 || code == 86;
    bool is_rain   = (code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95;

    lv_obj_set_style_bg_color(o_wx_sun, sun_col, 0);
    lv_obj_set_style_bg_color(o_wx_cbase, cld_col, 0);
    lv_obj_set_style_bg_color(o_wx_ctop, cld_col, 0);

    if (is_clear) {
        lv_obj_set_pos(o_wx_sun, 8, 5);
        lv_obj_set_size(o_wx_sun, 14, 14);
        lv_obj_remove_flag(o_wx_sun, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_cbase, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_ctop, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop2, LV_OBJ_FLAG_HIDDEN);
    } else if (is_partly) {
        lv_obj_set_pos(o_wx_sun, 2, 1);
        lv_obj_set_size(o_wx_sun, 13, 13);
        lv_obj_set_pos(o_wx_cbase, 7, 10);
        lv_obj_set_pos(o_wx_ctop, 12, 5);
        lv_obj_remove_flag(o_wx_sun, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_cbase, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_ctop, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop2, LV_OBJ_FLAG_HIDDEN);
    } else if (is_rain || is_snow) {
        lv_obj_add_flag(o_wx_sun, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(o_wx_cbase, 5, 7);
        lv_obj_set_pos(o_wx_ctop, 10, 2);
        lv_obj_remove_flag(o_wx_cbase, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_ctop, LV_OBJ_FLAG_HIDDEN);
        lv_color_t dc = g_set.night ? f_accent() : (is_snow ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x52B0FF));
        lv_obj_set_style_bg_color(o_wx_drop1, dc, 0);
        lv_obj_set_style_bg_color(o_wx_drop2, dc, 0);
        lv_obj_set_size(o_wx_drop1, is_snow ? 4 : 3, is_snow ? 4 : 5);
        lv_obj_set_size(o_wx_drop2, is_snow ? 4 : 3, is_snow ? 4 : 5);
        lv_obj_remove_flag(o_wx_drop1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_drop2, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(o_wx_sun, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(o_wx_cbase, 5, 10);
        lv_obj_set_pos(o_wx_ctop, 10, 5);
        lv_obj_remove_flag(o_wx_cbase, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(o_wx_ctop, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(o_wx_drop2, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---- 0: Ana Ekran (Saat + Tarih + Hava Durumu) ---- */
static void build_main(lv_obj_t *s)
{
    lv_obj_set_style_bg_color(s, f_bg(), 0);

    /* Ince dis kadran halkasi + cizgileri */
    lv_obj_t *bezel = lv_obj_create(s);
    lv_obj_remove_flag(bezel, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(bezel, 456, 456);
    lv_obj_center(bezel);
    lv_obj_set_style_radius(bezel, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(bezel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bezel, 2, 0);
    lv_obj_set_style_border_color(bezel, f_line(), 0);
    lv_obj_set_style_pad_all(bezel, 0, 0);
    lv_obj_add_event_cb(bezel, dial_draw_cb, LV_EVENT_DRAW_MAIN, NULL);

    /* Yukaridan asagi cekme ipucu cubugu */
    mk_shape(s, SCR_C - 16, 46, 32, 4, 2, f_tick());

    /* Ust durum satiri: pil simgesi + % + BLE */
    lv_obj_t *bat_body = lv_obj_create(s);
    lv_obj_remove_flag(bat_body, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(bat_body, 174, 102);
    lv_obj_set_size(bat_body, 26, 14);
    lv_obj_set_style_radius(bat_body, 3, 0);
    lv_obj_set_style_bg_opa(bat_body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bat_body, 2, 0);
    lv_obj_set_style_border_color(bat_body, f_dim(), 0);
    lv_obj_set_style_pad_all(bat_body, 0, 0);

    o_bat_fill = mk_shape(bat_body, 2, 2, 14, 6, 1, f_dim());
    mk_shape(s, 200, 106, 3, 6, 1, f_dim());

    o_bat = w_label(s, &barlow_bold_16, f_dim(), "-.--V");
    lv_obj_set_pos(o_bat, 209, 99);

    o_ble_lbl = w_label(s, &barlow_bold_16, f_line(), "BLE");
    lv_obj_set_pos(o_ble_lbl, 268, 99);

    /* Buyuk saat */
    o_time = w_label_at(s, &gunplay_big, f_text(), "--:--", SCR_C, 130); lv_obj_set_width(o_time, 420); lv_obj_set_x(o_time, SCR_C - 210);

    /* Kisa tarih: 31 ARA PER */
    o_date = w_label_at(s, &barlow_bold_20, f_dim(), "", SCR_C, 248);

    /* Hava durumu hapi */
    lv_obj_t *wx = lv_obj_create(s);
    lv_obj_remove_flag(wx, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(wx, 154, 50);
    lv_obj_set_pos(wx, SCR_C - 77, 294);
    lv_obj_set_style_radius(wx, 25, 0);
    lv_obj_set_style_bg_color(wx, f_card(), 0);
    lv_obj_set_style_bg_opa(wx, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(wx, 2, 0);
    lv_obj_set_style_border_color(wx, f_line(), 0);
    lv_obj_set_style_pad_all(wx, 0, 0);

    lv_obj_t *ic = lv_obj_create(wx);
    lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(ic, 20, 12);
    lv_obj_set_size(ic, 30, 24);
    lv_obj_set_style_bg_opa(ic, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ic, 0, 0);
    lv_obj_set_style_pad_all(ic, 0, 0);

    o_wx_sun   = mk_shape(ic, 2, 1, 13, 13, LV_RADIUS_CIRCLE, lv_color_hex(0xFFB020));
    o_wx_ctop  = mk_shape(ic, 12, 5, 11, 11, LV_RADIUS_CIRCLE, lv_color_hex(0xD8E0EA));
    o_wx_cbase = mk_shape(ic, 7, 10, 20, 11, 6, lv_color_hex(0xD8E0EA));
    o_wx_drop1 = mk_shape(ic, 10, 19, 3, 5, 2, lv_color_hex(0x52B0FF));
    o_wx_drop2 = mk_shape(ic, 18, 19, 3, 5, 2, lv_color_hex(0x52B0FF));
    o_wx_dash  = mk_shape(ic, 8, 11, 14, 3, 2, f_dim());

    o_wx_temp = w_label(wx, &gunplay_24, f_accent(), "--\xC2\xB0" "C");
    lv_obj_align(o_wx_temp, LV_ALIGN_LEFT_MID, 58, 1);

    /* Aktif uyari varsa alt kisimda gorunur */
    o_alert_pill = lv_obj_create(s);
    lv_obj_remove_flag(o_alert_pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o_alert_pill, 196, 30);
    lv_obj_set_pos(o_alert_pill, SCR_C - 98, 366);
    lv_obj_set_style_radius(o_alert_pill, 15, 0);
    lv_obj_set_style_bg_color(o_alert_pill, f_card(), 0);
    lv_obj_set_style_border_width(o_alert_pill, 1, 0);
    lv_obj_set_style_border_color(o_alert_pill, P->alert, 0);
    lv_obj_set_style_pad_all(o_alert_pill, 0, 0);
    o_alert_lbl = w_label(o_alert_pill, &barlow_bold_16, P->alert, "");
    lv_obj_set_width(o_alert_lbl, 176);
    lv_label_set_long_mode(o_alert_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(o_alert_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(o_alert_lbl);
    lv_obj_add_flag(o_alert_pill, LV_OBJ_FLAG_HIDDEN);
}

/* ---- 1: Saha Pusula ---- */
static void build_compass(lv_obj_t *s)
{
    lv_obj_set_style_bg_color(s, f_bg(), 0);
    ring(s, 222, f_line());
    ring(s, 170, f_line());
    o_north = w_label(s, &barlow_bold_20, P->alert, "N");
    o_hdg = w_label_at(s, &gunplay_40, f_text(), "---", SCR_C, 150);
    o_spd = w_label_at(s, &barlow_bold_20, f_accent(), "", SCR_C, 218);
    o_alt = w_label_at(s, &barlow_bold_20, f_dim(), "", SCR_C, 252);
    o_time = w_label_at(s, &barlow_bold_20, f_dim(), "", SCR_C, 300);
}

/* ---- 2: SAR Operasyon ---- */
static void build_sar(lv_obj_t *s)
{
    static const char *const T[4] = { "EK\xC4\xB0P", "POI", "MESAJ", "ALARM" };
    lv_obj_set_style_bg_color(s, f_bg(), 0);
    for (int i = 0; i < 4; i++) {
        int x = 98 + (i % 2) * 140, y = 100 + (i / 2) * 120;
        lv_obj_t *c = lv_obj_create(s);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(c, 130, 110); lv_obj_set_pos(c, x, y);
        lv_obj_set_style_radius(c, 14, 0); lv_obj_set_style_pad_all(c, 0, 0);
        lv_obj_set_style_bg_color(c, f_card(), 0); lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c, 2, 0); lv_obj_set_style_border_color(c, f_line(), 0);
        w_label_at(c, &barlow_bold_16, f_dim(), T[i], 65, 10);
        o_c[i] = c;
        o_c_lbl[i] = w_label_at(c, &gunplay_40, f_text(), "0", 65, 42);
    }
    o_time = w_label_at(s, &gunplay_24, f_dim(), "", SCR_C, 50);
    badge_row(s, 344);
}

/* ---- 3: Minimal (AOD dostu) ---- */
static void build_minimal(lv_obj_t *s)
{
    lv_obj_set_style_bg_color(s, f_bg(), 0);
    o_time = w_label_at(s, &gunplay_big, f_text(), "--:--", SCR_C, 128); lv_obj_set_width(o_time, 420); lv_obj_set_x(o_time, SCR_C - 210);
    o_date = w_label_at(s, &gunplay_24, f_dim(), "", SCR_C, 240);
    o_b[0] = w_label_at(s, &gunplay_24, P->ok, "", SCR_C, 290);
}

/* ---- 4: Arac / Konsol ---- */
static void build_vehicle(lv_obj_t *s)
{
    lv_obj_set_style_bg_color(s, f_bg(), 0);
    o_time = w_label_at(s, &gunplay_40, f_dim(), "--:--", SCR_C, 44);
    o_spd  = w_label_at(s, &gunplay_72, f_text(), "0", SCR_C, 100);
    w_label_at(s, &gunplay_24, f_dim(), "KM/H", SCR_C, 182);
    o_hdg  = w_label_at(s, &gunplay_40, f_accent(), "---", SCR_C, 220);
    o_navbar = lv_obj_create(s);
    lv_obj_remove_flag(o_navbar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o_navbar, 300, 52); lv_obj_set_pos(o_navbar, SCR_C - 150, 326);
    lv_obj_set_style_radius(o_navbar, 16, 0); lv_obj_set_style_pad_all(o_navbar, 0, 0);
    lv_obj_set_style_bg_color(o_navbar, f_card(), 0); lv_obj_set_style_bg_opa(o_navbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o_navbar, 2, 0); lv_obj_set_style_border_color(o_navbar, f_line(), 0);
    o_sum = w_label(o_navbar, &barlow_med_20, f_text(), "");
    lv_obj_set_width(o_sum, 280); lv_label_set_long_mode(o_sum, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(o_sum, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(o_sum);
}

lv_obj_t *face_create(int idx)
{
    s_face = idx;
    s_cache_valid = false;
    memset(o_b, 0, sizeof o_b);
    memset(o_c, 0, sizeof o_c);
    memset(o_c_lbl, 0, sizeof o_c_lbl);
    o_time = o_date = o_bat = o_bat_fill = o_ble_lbl = NULL;
    o_sum = o_hdg = o_spd = o_alt = o_north = o_navbar = NULL;
    o_wx_temp = o_wx_sun = o_wx_cbase = o_wx_ctop = o_wx_drop1 = o_wx_drop2 = o_wx_dash = NULL;
    o_alert_pill = o_alert_lbl = NULL;

    lv_obj_t *s = w_screen();
    switch (idx) {
    case 0: build_main(s); break;
    case 1: build_compass(s); break;
    case 2: build_sar(s); break;
    case 3: build_minimal(s); break;
    default: build_vehicle(s); break;
    }
    face_update();
    return s;
}

void face_set_shift(int dx, int dy)
{
    s_dx = dx;
    s_dy = dy;
    s_cache_valid = false;
    face_update();
}

void face_update(void)
{
    char b[64];
    struct tm t;
    bool ok = now_tm(&t);
    bool time_changed = !s_cache_valid || ok != s_last_time_ok ||
                        (ok && (t.tm_min != s_last_min || t.tm_mday != s_last_mday ||
                                t.tm_mon != s_last_mon || t.tm_wday != s_last_wday ||
                                t.tm_year != s_last_year));

    if (o_time && time_changed) {
        fmt_time(b, sizeof b, ok, &t);
        lv_label_set_text(o_time, b);
    }

    if (o_date && time_changed) {
        if (s_face == 0) {
            if (ok && t.tm_mon >= 0 && t.tm_mon < 12 && t.tm_wday >= 0 && t.tm_wday < 7) {
                snprintf(b, sizeof b, "%d %s %s", t.tm_mday, MONTHS_SHORT[t.tm_mon], DAYS_SHORT[t.tm_wday]);
            } else {
                snprintf(b, sizeof b, "SAAT BEKLEN\xC4\xB0YOR");
            }
        } else {
            if (ok) snprintf(b, sizeof b, "%02d.%02d.%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
            else b[0] = '\0';
        }
        lv_label_set_text(o_date, b);
    }

    if (s_face == 0) {
        bool has_bat = (g_live.bat_mv > 0);
        uint8_t pct = g_live.bat_pct > 100 ? 100 : g_live.bat_pct;
        uint32_t mv = g_live.bat_mv;
        uint32_t mv_cv = mv / 10u;
        if (!s_cache_valid || has_bat != s_last_bat_has || pct != s_last_bat_pct || g_live.usb != s_last_usb || mv_cv != s_last_bat_mv_cv) {
            if (o_bat) {
                if (!has_bat) snprintf(b, sizeof b, "-.--V");
                else snprintf(b, sizeof b, "%lu.%02luV", (unsigned long)(mv / 1000u), (unsigned long)((mv % 1000u) / 10u));
                lv_label_set_text(o_bat, b);
                lv_obj_set_style_text_color(o_bat, g_live.usb ? P->ok : ((has_bat && mv <= 3250u) ? P->alert : f_dim()), 0);
            }
            if (o_bat_fill) {
                int w = has_bat ? (int)((pct * 18u + 50u) / 100u) : 0;
                if (has_bat && w < 2) w = 2;
                lv_obj_set_width(o_bat_fill, w);
                lv_color_t fc = (g_live.usb || mv >= 4150u) ? P->ok : ((mv <= 3250u) ? P->alert : f_accent());
                lv_obj_set_style_bg_color(o_bat_fill, fc, 0);
            }
            s_last_bat_has = has_bat;
            s_last_bat_pct = pct;
            s_last_bat_mv_cv = mv_cv;
            s_last_usb = g_live.usb;
        }

        if (!s_cache_valid || g_live.ble != s_last_ble) {
            if (o_ble_lbl) lv_obj_set_style_text_color(o_ble_lbl, g_live.ble ? f_accent() : f_line(), 0);
            s_last_ble = g_live.ble;
        }

        if (!s_cache_valid || g_live.weather_valid != s_last_wx_valid ||
            g_live.weather_temp_x10 != s_last_wx_tx10 ||
            g_live.weather_code != s_last_wx_code ||
            g_live.weather_is_day != s_last_wx_day) {
            if (o_wx_temp) {
                if (g_live.weather_valid) {
                    int16_t tx = g_live.weather_temp_x10;
                    int deg = (tx >= 0) ? (int)((tx + 5) / 10) : (int)((tx - 5) / 10);
                    snprintf(b, sizeof b, "%d\xC2\xB0" "C", deg);
                } else {
                    snprintf(b, sizeof b, "--\xC2\xB0" "C");
                }
                lv_label_set_text(o_wx_temp, b);
            }
            wx_icon_update(g_live.weather_valid, g_live.weather_code, g_live.weather_is_day);
            s_last_wx_valid = g_live.weather_valid;
            s_last_wx_tx10 = g_live.weather_temp_x10;
            s_last_wx_code = g_live.weather_code;
            s_last_wx_day = g_live.weather_is_day;
        }

        if (!s_cache_valid || g_live.alerts != s_last_alerts ||
            strncmp(g_live.last_alert, s_last_alert_txt, sizeof s_last_alert_txt) != 0) {
            if (o_alert_pill && o_alert_lbl) {
                if (g_live.alerts > 0 || g_live.last_alert[0] != '\0') {
                    if (g_live.last_alert[0] != '\0') snprintf(b, sizeof b, "%s", g_live.last_alert);
                    else snprintf(b, sizeof b, "ALARM %d", g_live.alerts);
                    lv_label_set_text(o_alert_lbl, b);
                    lv_obj_remove_flag(o_alert_pill, LV_OBJ_FLAG_HIDDEN);
                } else {
                    lv_obj_add_flag(o_alert_pill, LV_OBJ_FLAG_HIDDEN);
                }
            }
            s_last_alerts = g_live.alerts;
            snprintf(s_last_alert_txt, sizeof s_last_alert_txt, "%s", g_live.last_alert);
        }
    } else if (o_b[0] && s_face != 3) {
        if (!s_cache_valid || g_live.ble != s_last_ble || g_live.wifi != s_last_wifi ||
            g_live.mqtt != s_last_mqtt || g_live.fsk != s_last_fsk) {
            badge_set(o_b[0], g_live.ble);
            badge_set(o_b[1], g_live.wifi);
            badge_set(o_b[2], g_live.mqtt);
            badge_set(o_b[3], g_live.fsk);
            s_last_ble = g_live.ble;
            s_last_wifi = g_live.wifi;
            s_last_mqtt = g_live.mqtt;
            s_last_fsk = g_live.fsk;
        }
    }

    switch (s_face) {
    case 0:
        break;
    case 1: {
        int h = g_live.hdg_deg;
        if (h >= 0) snprintf(b, sizeof b, "%03d\xC2\xB0", h); else snprintf(b, sizeof b, "---");
        lv_label_set_text(o_hdg, b);
        snprintf(b, sizeof b, "%d KM/H", g_live.speed_kmh); lv_label_set_text(o_spd, b);
        snprintf(b, sizeof b, "%d M", g_live.alt_m); lv_label_set_text(o_alt, b);
        float a = (h >= 0 ? -h : 0) * (float)M_PI / 180.0f;
        int r = 196;
        lv_obj_set_pos(o_north, SCR_C + (int)(r * sinf(a)) - 8, SCR_C - (int)(r * cosf(a)) - 12);
        break; }
    case 2: {
        int v[4] = { g_live.teams, 0, g_live.msgs_unread, g_live.alerts };
        for (int i = 0; i < 4; i++) {
            if (i == 1) {
                if (g_live.poi_dist_m < 0) snprintf(b, sizeof b, "-");
                else snprintf(b, sizeof b, "%d M", g_live.poi_dist_m);
            } else snprintf(b, sizeof b, "%d", v[i]);
            lv_label_set_text(o_c_lbl[i], b);
            lv_obj_set_style_text_color(o_c_lbl[i], (i == 3 && v[3] > 0) ? P->alert : f_text(), 0);
        }
        break; }
    case 3:
        if (g_live.alerts > 0) { snprintf(b, sizeof b, "ALARM %d", g_live.alerts); lv_obj_set_style_text_color(o_b[0], P->alert, 0); }
        else if (!g_live.ble && !g_live.wifi) { snprintf(b, sizeof b, "NO LINK"); lv_obj_set_style_text_color(o_b[0], f_dim(), 0); }
        else b[0] = '\0';
        lv_label_set_text(o_b[0], b);
        lv_obj_set_pos(o_time, SCR_C - 150 + s_dx, 150 + s_dy);
        lv_obj_set_pos(o_date, SCR_C - 150 + s_dx, 240 + s_dy);
        break;
    default:
        snprintf(b, sizeof b, "%d", g_live.speed_kmh); lv_label_set_text(o_spd, b);
        if (g_live.hdg_deg >= 0) snprintf(b, sizeof b, "%03d\xC2\xB0", g_live.hdg_deg); else snprintf(b, sizeof b, "---");
        lv_label_set_text(o_hdg, b);
        lv_label_set_text(o_sum, g_live.nav_text[0] ? g_live.nav_text : "Navigasyon yok");
        break;
    }

    s_cache_valid = true;
    s_last_time_ok = ok;
    if (ok) {
        s_last_min = t.tm_min;
        s_last_mday = t.tm_mday;
        s_last_mon = t.tm_mon;
        s_last_wday = t.tm_wday;
        s_last_year = t.tm_year;
    }
}
