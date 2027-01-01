#include "ui_apps.h"
#include "ui_widgets.h"
#include "ui_nav.h"
#include "watch_data.h"
#include "app_state.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static const char *TAG = "ui_radar";

static const float ZOOMS_M[] = { 100, 250, 500, 1000, 2500, 5000, 10000, 25000 };   /* görünür yarıçap (m) */
#define NZ ((int)(sizeof ZOOMS_M / sizeof ZOOMS_M[0]))
#define RAD_PX 200
static int s_zoom = 3;
static double s_pan_e, s_pan_n;           /* kullanıcı merkezine göre kayma (m) */
static bool s_follow = true;
static double s_c_lat, s_c_lon;           /* merkez referansı */
static lv_obj_t *s_canvas, *s_info, *s_scale;
static char s_sel[24];                    /* seçili nesne adı/id */

/* 2 sn halka animasyonu için ilk görülme zamanları */
typedef struct { char id[24]; uint32_t t0; } seen_t;
EXT_RAM_BSS_ATTR static seen_t s_seen[128]; static int s_nseen;
static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
static uint32_t first_seen(const char *id)
{
    for (int i = 0; i < s_nseen; i++) if (!strcmp(s_seen[i].id, id)) return s_seen[i].t0;
    if (s_nseen < 128) { snprintf(s_seen[s_nseen].id, 24, "%s", id); s_seen[s_nseen].t0 = now_ms(); return s_seen[s_nseen++].t0; }
    return 0;
}

static void ref_center(void)
{
    if (g_wd.self.valid) { s_c_lat = g_wd.self.lat; s_c_lon = g_wd.self.lon; return; }
    if (g_wd.n_people) { s_c_lat = g_wd.people[0].lat; s_c_lon = g_wd.people[0].lon; return; }
    if (g_wd.n_poi) { s_c_lat = g_wd.poi[0].lat; s_c_lon = g_wd.poi[0].lon; }
}
void ui_radar_center_on(double lat, double lon)
{
    ref_center();
    s_follow = false;
    s_pan_n = (lat - s_c_lat) * 110574.0; s_pan_e = (lon - s_c_lon) * 111320.0 * cos(s_c_lat * M_PI / 180.0);
}

static void project(double lat, double lon, float mpp, int cx, int cy, int *x, int *y)
{
    double e = (lon - s_c_lon) * 111320.0 * cos(s_c_lat * M_PI / 180.0) - s_pan_e;
    double n = (lat - s_c_lat) * 110574.0 - s_pan_n;
    *x = cx + (int)(e / mpp); *y = cy - (int)(n / mpp);
}

static void dline(lv_layer_t *l, int x1, int y1, int x2, int y2, lv_color_t c, int w)
{
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
    d.color = c; d.width = w; d.p1.x = x1; d.p1.y = y1; d.p2.x = x2; d.p2.y = y2;
    lv_draw_line(l, &d);
}
static void drect(lv_layer_t *l, int x, int y, int w, int h, lv_color_t c, bool fill, int bw)
{
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.radius = 0; d.bg_color = c; d.bg_opa = fill ? LV_OPA_COVER : LV_OPA_TRANSP;
    d.border_color = c; d.border_width = fill ? 0 : bw; d.border_opa = LV_OPA_COVER;
    lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    lv_draw_rect(l, &d, &a);
}
static void dring(lv_layer_t *l, int cx, int cy, int r, lv_color_t c, int w, lv_opa_t op)
{
    if (r < 1) return;
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.color = c; d.width = w; d.center.x = cx; d.center.y = cy; d.radius = r; d.start_angle = 0; d.end_angle = 360; d.opa = op;
    lv_draw_arc(l, &d);
}
static void dtext(lv_layer_t *l, const char *t, int x, int y, const lv_font_t *f, lv_color_t c)
{
    lv_draw_label_dsc_t d; lv_draw_label_dsc_init(&d);
    d.font = f; d.color = c; d.text = t; d.text_local = 1;
    lv_area_t a = { x, y, x + 160, y + 24 };
    lv_draw_label(l, &d, &a);
}
static void dtri(lv_layer_t *l, int x0, int y0, int x1, int y1, int x2, int y2, lv_color_t c)
{
    lv_draw_triangle_dsc_t d; lv_draw_triangle_dsc_init(&d);
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2; d.bg_color = c; d.bg_opa = LV_OPA_COVER;
    lv_draw_triangle(l, &d);
}
/* yön oku (üçgen) */
static void arrow(lv_layer_t *l, int x, int y, float deg, int sz, lv_color_t c)
{
    float a = deg * (float)M_PI / 180.0f, s = sinf(a), co = cosf(a);
    dtri(l, x + (int)(s * sz), y - (int)(co * sz),
            x + (int)(-co * sz * 0.6f - s * sz * 0.7f), y + (int)(-s * sz * 0.6f + co * sz * 0.7f),
            x + (int)(co * sz * 0.6f - s * sz * 0.7f),  y + (int)(s * sz * 0.6f + co * sz * 0.7f), c);
}
static lv_color_t rgb(uint32_t v) { return lv_color_hex(v); }

static void draw_cb(lv_event_t *e)
{
    uint32_t t0 = now_ms();
    static uint32_t s_draw_n;
    if ((++s_draw_n % 10u) == 1u) ESP_LOGI(TAG, "draw_cb #%lu shapes=%d poi=%d people=%d", (unsigned long)s_draw_n, g_wd.n_shapes, g_wd.n_poi, g_wd.n_people);
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
    float mpp = ZOOMS_M[s_zoom] / RAD_PX;
    wd_lock();
    ref_center();
    if (s_follow) { s_pan_e = s_pan_n = 0; }
    /* menzil halkaları */
    for (int i = 1; i <= 3; i++) {
        dring(l, cx, cy, RAD_PX * i / 3, P->line, 1, LV_OPA_COVER);
        char t[16]; float m = ZOOMS_M[s_zoom] * i / 3;
        if (m >= 1000) snprintf(t, sizeof t, "%.4g KM", m / 1000); else snprintf(t, sizeof t, "%.0f M", m);
        dtext(l, t, cx + 4, cy - RAD_PX * i / 3 - 18, &barlow_med_16, P->dim);
    }
    dline(l, cx - RAD_PX, cy, cx + RAD_PX, cy, P->line, 1); dline(l, cx, cy - RAD_PX, cx, cy + RAD_PX, P->line, 1);
    dtext(l, "N", cx - 5, cy - RAD_PX - 22, &barlow_bold_16, P->alert);
    int x, y; uint32_t t = now_ms();
    /* şekiller */
    for (int i = 0; i < g_wd.n_shapes; i++) {
        wd_shape_t *s = &g_wd.shapes[i]; lv_color_t c = rgb(s->rgb);
        int px[WD_SHAPE_PTS], py[WD_SHAPE_PTS];
        for (int k = 0; k < s->n; k++) project(s->pts[k][0], s->pts[k][1], mpp, cx, cy, &px[k], &py[k]);
        for (int k = 0; k + 1 < s->n; k++) dline(l, px[k], py[k], px[k + 1], py[k + 1], c, 2);
        if (s->kind == 0 && s->n > 2) dline(l, px[s->n - 1], py[s->n - 1], px[0], py[0], c, 2);
        if (s->kind == 2 && s->n == 2) arrow(l, px[1], py[1], (float)wd_bearing_deg(s->pts[0][0], s->pts[0][1], s->pts[1][0], s->pts[1][1]), 8, c);
    }
    /* POI */
    for (int i = 0; i < g_wd.n_poi; i++) {
        wd_poi_t *p = &g_wd.poi[i]; project(p->lat, p->lon, mpp, cx, cy, &x, &y);
        lv_color_t c = !strcmp(p->icon, "VICTIM") || !strcmp(p->icon, "HAZARD") ? P->alert : !strcmp(p->icon, "BASE_CAMP") || !strcmp(p->icon, "SHELTER") ? P->ok : P->accent;
        dtri(l, x, y - 7, x - 6, y + 5, x + 6, y + 5, c);
        uint32_t age = t - first_seen(p->id);
        if (age < 2000) dring(l, x, y, 6 + (int)(40 * (2000 - age) / 2000), c, 2, LV_OPA_COVER);   /* 2 sn küçülen halka */
        if (s_zoom <= 4) dtext(l, p->title, x + 8, y - 8, &barlow_med_16, P->text);
    }
    /* ekip */
    int64_t now = wd_now_ms();
    for (int i = 0; i < g_wd.n_people; i++) {
        wd_person_t *p = &g_wd.people[i];
        if (now && p->ts && now - p->ts > 24LL * 3600 * 1000) continue;            /* 24 saat dolmuş */
        project(p->lat, p->lon, mpp, cx, cy, &x, &y);
        bool fresh = now && p->ts && now - p->ts < 5 * 60 * 1000;
        lv_color_t c = fresh ? P->ok : P->dim;
        if (g_wd.convoy) { drect(l, x - 8, y - 5, 16, 10, c, true, 0); drect(l, x - 5, y - 8, 10, 4, c, true, 0); }   /* araç simgesi */
        else if (p->hdg >= 0) arrow(l, x, y, p->hdg, 8, c); else drect(l, x - 4, y - 4, 8, 8, c, true, 0);
        uint32_t age = t - first_seen(p->name);
        if (age < 2000) dring(l, x, y, 6 + (int)(40 * (2000 - age) / 2000), c, 2, LV_OPA_COVER);
        dtext(l, p->name, x + 9, y - 9, &barlow_bold_16, !strcmp(p->name, s_sel) ? P->accent : P->text);
    }
    /* ben */
    project(g_wd.self.valid ? g_wd.self.lat : s_c_lat, g_wd.self.valid ? g_wd.self.lon : s_c_lon, mpp, cx, cy, &x, &y);
    float hd = g_wd.self.has_hdg ? g_wd.self.hdg : 0;
    arrow(l, x, y, hd, 10, P->accent);
    wd_unlock();
    uint32_t dt = now_ms() - t0;
    if (dt >= 50) ESP_LOGI(TAG, "draw_cb slow: %lu ms", (unsigned long)dt);
}

static void tick_cb(lv_timer_t *tm)
{
    (void)tm;
    static uint32_t s_tm_n;
    if ((++s_tm_n % 10u) == 1u) ESP_LOGI(TAG, "radar tick_cb #%lu valid=%d", (unsigned long)s_tm_n, (s_canvas && lv_obj_is_valid(s_canvas)) ? 1 : 0);
    if (!s_canvas || !lv_obj_is_valid(s_canvas)) return;
    lv_obj_invalidate(s_canvas);
}

static void pan_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active(); lv_point_t v; lv_indev_get_vect(in, &v);
    float mpp = ZOOMS_M[s_zoom] / RAD_PX;
    if (v.x || v.y) { s_follow = false; s_pan_e -= v.x * mpp; s_pan_n += v.y * mpp; lv_obj_invalidate(s_canvas); }
    (void)e;
}
static void click_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active(); lv_point_t p; lv_indev_get_point(in, &p);
    lv_area_t a; lv_obj_get_coords(s_canvas, &a); int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
    float mpp = ZOOMS_M[s_zoom] / RAD_PX; int best = -1, bd = 28 * 28;
    wd_lock();
    for (int i = 0; i < g_wd.n_people; i++) {
        int x, y; project(g_wd.people[i].lat, g_wd.people[i].lon, mpp, cx, cy, &x, &y);
        int d = (x - p.x) * (x - p.x) + (y - p.y) * (y - p.y); if (d < bd) { bd = d; best = i; }
    }
    char b[96] = "";
    if (best >= 0 && g_wd.self.valid) {
        wd_person_t *q = &g_wd.people[best]; snprintf(s_sel, sizeof s_sel, "%s", q->name);
        double dm = wd_distance_m(g_wd.self.lat, g_wd.self.lon, q->lat, q->lon), br = wd_bearing_deg(g_wd.self.lat, g_wd.self.lon, q->lat, q->lon);
        int64_t now = wd_now_ms(); int mins = (now && q->ts) ? (int)((now - q->ts) / 60000) : -1;
        char age[24] = ""; if (mins >= 0) snprintf(age, sizeof age, " \xC2\xB7 %d dk \xC3\xB6nce", mins);
        snprintf(b, sizeof b, "%s  %d m  %03d\xC2\xB0%s", q->name, (int)dm, (int)br, age);
    } else s_sel[0] = 0;
    wd_unlock();
    lv_label_set_text(s_info, b);
    (void)e;
}

static void btn_cb(lv_event_t *e)
{
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (k == 0 && s_zoom > 0) s_zoom--;                 /* + yakınlaş */
    if (k == 1 && s_zoom < NZ - 1) s_zoom++;            /* - uzaklaş */
    if (k == 2) { s_follow = true; s_pan_e = s_pan_n = 0; s_sel[0] = 0; lv_label_set_text(s_info, ""); }   /* merkezle */
    lv_obj_invalidate(s_canvas);
}

static void convoy_cb(lv_event_t *e)
{
    lv_obj_t *lbl = lv_event_get_user_data(e);
    wd_lock(); g_wd.convoy = !g_wd.convoy; bool on = g_wd.convoy; wd_unlock();
    lv_obj_set_style_text_color(lbl, on ? P->accent : P->dim, 0);
    lv_obj_set_style_border_color(lv_obj_get_parent(lbl), on ? P->accent : P->line, 0);
    lv_obj_invalidate(s_canvas);
}

lv_obj_t *ui_radar_build(void)
{
    ESP_LOGI(TAG, "ui_radar_build");
    lv_obj_t *s = w_screen();
    s_canvas = lv_obj_create(s);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_canvas, SCR_W, SCR_W); lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_set_style_bg_opa(s_canvas, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(s_canvas, 0, 0); lv_obj_set_style_radius(s_canvas, 0, 0);
    lv_obj_add_event_cb(s_canvas, draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_canvas, pan_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_canvas, click_cb, LV_EVENT_CLICKED, NULL);
    s_info = w_label_at(s, &barlow_med_16, P->accent, "", SCR_C, 24);
    lv_obj_t *b0 = w_tile(s, 24, 200, 44, 44, "+", false), *b1 = w_tile(s, 24, 252, 44, 44, "\xE2\x88\x92", false);
    lv_obj_t *b2 = w_tile(s, SCR_C - 62, 408, 124, 36, "MERKEZLE", true);
    lv_obj_add_event_cb(b0, btn_cb, LV_EVENT_CLICKED, (void *)0); lv_obj_add_event_cb(b1, btn_cb, LV_EVENT_CLICKED, (void *)1); lv_obj_add_event_cb(b2, btn_cb, LV_EVENT_CLICKED, (void *)2);
    lv_obj_t *cv = w_tile(s, 398, 200, 44, 96, "", g_wd.convoy);                  /* konvoy açma/kapama */
    lv_obj_delete(lv_obj_get_child(cv, 0));
    lv_obj_t *cl = w_label(cv, &barlow_bold_16, g_wd.convoy ? P->accent : P->dim, "KONV\nOY"); lv_obj_center(cl);
    lv_obj_add_event_cb(cv, convoy_cb, LV_EVENT_CLICKED, cl);
    lv_timer_create(tick_cb, 200, NULL);
    return s;
}
