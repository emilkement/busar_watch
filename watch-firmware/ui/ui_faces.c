/* 5 taktik kadran. Saat/tarih/voltaj/telemetri = Gunplay; etiket/özet = Barlow. */
#include "ui_faces.h"
#include "ui_widgets.h"
#include "app_state.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

const char *const FACE_NAMES[FACE_COUNT] = { "Taktik Ana", "Saha Pusula", "SAR Operasyon", "Minimal", "Ara\xC3\xA7 / Konsol" };
static const char *const DAYS[7] = { "PAZAR", "PAZARTES\xC4\xB0", "SALI", "\xC3\x87" "AR\xC5\x9E" "AMBA", "PER\xC5\x9E" "EMBE", "CUMA", "CUMARTES\xC4\xB0" };

static int s_face = -1;
static int s_dx, s_dy;
static lv_obj_t *o_time, *o_date, *o_day, *o_bat, *o_b[4], *o_sum, *o_hdg, *o_spd, *o_alt;
static lv_obj_t *o_ring, *o_north;
static lv_obj_t *o_c[4], *o_c_lbl[4];
static lv_obj_t *o_navbar;

static bool now_tm(struct tm *t)
{
    time_t n = time(NULL);
    if (n < 1735689600) return false;            /* 2025-01-01 öncesi = saat henüz senkron değil */
    localtime_r(&n, t);
    return true;
}

static void fmt_time(char *b, size_t n)
{
    struct tm t;
    if (now_tm(&t)) snprintf(b, n, "%02d:%02d", t.tm_hour, t.tm_min); else snprintf(b, n, "--:--");
}

static void badge_set(lv_obj_t *l, bool on) { lv_obj_set_style_text_color(l, on ? P->ok : P->line, 0); }

static lv_obj_t *badge_row(lv_obj_t *s, int y)
{
    static const char *const N[4] = { "BLE", "WIFI", "MQTT", "FSK" };
    for (int i = 0; i < 4; i++) {
        o_b[i] = w_label(s, &gunplay_24, P->line, N[i]);
        lv_obj_set_pos(o_b[i], 78 + i * 86 - (i == 1 ? 6 : 0), y);
    }
    return s;
}

static void ring(lv_obj_t *s, int r, lv_color_t c)
{
    lv_obj_t *a = lv_arc_create(s);
    lv_obj_set_size(a, r * 2, r * 2);
    lv_obj_center(a);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_remove_style(a, NULL, LV_PART_INDICATOR);
    lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(a, 1, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, c, LV_PART_MAIN);
}

/* ---- 0: Taktik Ana ---- */
static void build_main(lv_obj_t *s)
{
    o_day  = w_label_at(s, &barlow_bold_16, P->dim, "", SCR_C, 52);
    o_time = w_label_at(s, &gunplay_72, P->text, "--:--", SCR_C, 74);
    o_date = w_label_at(s, &gunplay_24, P->accent, "", SCR_C, 168);
    o_bat  = w_label_at(s, &gunplay_24, P->text, "", SCR_C, 204);
    w_hline(s, SCR_C - 110, 246, 220);
    badge_row(s, 262);
    o_sum  = w_label_at(s, &barlow_med_20, P->text, "", SCR_C, 318);
    lv_obj_set_width(o_sum, 280); lv_obj_set_x(o_sum, SCR_C - 140);
    lv_label_set_long_mode(o_sum, LV_LABEL_LONG_DOT); lv_obj_set_height(o_sum, 28);
}

/* ---- 1: Saha Pusula ---- */
static void build_compass(lv_obj_t *s)
{
    ring(s, 222, P->line);
    ring(s, 170, P->line);
    o_north = w_label(s, &barlow_bold_20, P->alert, "N");
    o_hdg = w_label_at(s, &gunplay_40, P->text, "---", SCR_C, 150);
    o_spd = w_label_at(s, &gunplay_24, P->accent, "", SCR_C, 218);
    o_alt = w_label_at(s, &gunplay_24, P->dim, "", SCR_C, 252);
    o_time = w_label_at(s, &gunplay_24, P->dim, "", SCR_C, 300);
}

/* ---- 2: SAR Operasyon ---- */
static void build_sar(lv_obj_t *s)
{
    static const char *const T[4] = { "EK\xC4\xB0P", "POI", "MESAJ", "ALARM" };
    for (int i = 0; i < 4; i++) {
        int x = 98 + (i % 2) * 140, y = 100 + (i / 2) * 120;
        lv_obj_t *c = lv_obj_create(s);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(c, 130, 110); lv_obj_set_pos(c, x, y);
        lv_obj_set_style_radius(c, 0, 0); lv_obj_set_style_pad_all(c, 0, 0);
        lv_obj_set_style_bg_color(c, P->panel, 0); lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c, 1, 0); lv_obj_set_style_border_color(c, P->line, 0);
        w_label_at(c, &barlow_bold_16, P->dim, T[i], 65, 8);
        o_c[i] = c;
        o_c_lbl[i] = w_label_at(c, &gunplay_40, P->text, "0", 65, 40);
    }
    o_time = w_label_at(s, &gunplay_24, P->dim, "", SCR_C, 52);
    badge_row(s, 340);
}

/* ---- 3: Minimal (AOD dostu) ---- */
static void build_minimal(lv_obj_t *s)
{
    o_time = w_label_at(s, &gunplay_72, P->text, "--:--", SCR_C, 150);
    o_date = w_label_at(s, &gunplay_24, P->dim, "", SCR_C, 240);
    o_b[0] = w_label_at(s, &gunplay_24, P->ok, "", SCR_C, 290);   /* kritik: yalnızca sorun varsa görünür */
}

/* ---- 4: Araç / Konsol ---- */
static void build_vehicle(lv_obj_t *s)
{
    o_time = w_label_at(s, &gunplay_40, P->dim, "--:--", SCR_C, 44);
    o_spd  = w_label_at(s, &gunplay_72, P->text, "0", SCR_C, 100);
    w_label_at(s, &gunplay_24, P->dim, "KM/H", SCR_C, 182);
    o_hdg  = w_label_at(s, &gunplay_40, P->accent, "---", SCR_C, 220);
    o_navbar = lv_obj_create(s);
    lv_obj_remove_flag(o_navbar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o_navbar, 300, 50); lv_obj_set_pos(o_navbar, SCR_C - 150, 330);
    lv_obj_set_style_radius(o_navbar, 0, 0); lv_obj_set_style_pad_all(o_navbar, 0, 0);
    lv_obj_set_style_bg_color(o_navbar, P->panel, 0); lv_obj_set_style_bg_opa(o_navbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o_navbar, 1, 0); lv_obj_set_style_border_color(o_navbar, P->line, 0);
    o_sum = w_label(o_navbar, &barlow_med_20, P->text, "");
    lv_obj_set_width(o_sum, 280); lv_label_set_long_mode(o_sum, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(o_sum, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(o_sum);
}

lv_obj_t *face_create(int idx)
{
    s_face = idx;
    memset(o_b, 0, sizeof o_b);
    o_time = o_date = o_day = o_bat = o_sum = o_hdg = o_spd = o_alt = o_ring = o_north = o_navbar = NULL;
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

void face_set_shift(int dx, int dy) { s_dx = dx; s_dy = dy; face_update(); }

void face_update(void)
{
    char b[64]; struct tm t; bool ok = now_tm(&t);
    if (o_time) { fmt_time(b, sizeof b); lv_label_set_text(o_time, b); }
    if (o_day) lv_label_set_text(o_day, ok ? DAYS[t.tm_wday] : "SAAT SENKRON DE\xC4\x9E\xC4\xB0L");
    if (o_date) {
        if (ok) snprintf(b, sizeof b, "%02d.%02d.%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900); else b[0] = 0;
        lv_label_set_text(o_date, b);
    }
    if (o_bat) {
        snprintf(b, sizeof b, "%u.%02uV  %u%%", (unsigned)(g_live.bat_mv / 1000), (unsigned)(g_live.bat_mv % 1000 / 10), g_live.bat_pct);
        lv_obj_set_style_text_color(o_bat, g_live.bat_pct <= 15 && !g_live.usb ? P->alert : P->text, 0);
        lv_label_set_text(o_bat, b);
    }
    if (o_b[0] && s_face != 3) {
        badge_set(o_b[0], g_live.ble); badge_set(o_b[1], g_live.wifi);
        badge_set(o_b[2], g_live.mqtt); badge_set(o_b[3], g_live.fsk);
    }
    switch (s_face) {
    case 0:
        snprintf(b, sizeof b, "%s", g_live.last_alert[0] ? g_live.last_alert : "Aktif uyar\xC4\xB1 yok");
        lv_label_set_text(o_sum, b);
        break;
    case 1: {
        int h = g_live.hdg_deg;
        if (h >= 0) snprintf(b, sizeof b, "%03d\xC2\xB0", h); else snprintf(b, sizeof b, "---");
        lv_label_set_text(o_hdg, b);
        snprintf(b, sizeof b, "%d KM/H", g_live.speed_kmh); lv_label_set_text(o_spd, b);
        snprintf(b, sizeof b, "%d M", g_live.alt_m); lv_label_set_text(o_alt, b);
        /* N işareti: kuzey, cihaz yönüne göre; yön yoksa tepede sabit */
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
            lv_obj_set_style_text_color(o_c_lbl[i], (i == 3 && v[3] > 0) ? P->alert : P->text, 0);
        }
        break; }
    case 3:
        if (g_live.alerts > 0) { snprintf(b, sizeof b, "ALARM %d", g_live.alerts); lv_obj_set_style_text_color(o_b[0], P->alert, 0); }
        else if (!g_live.ble && !g_live.wifi) { snprintf(b, sizeof b, "NO LINK"); lv_obj_set_style_text_color(o_b[0], P->dim, 0); }
        else b[0] = 0;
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
}
