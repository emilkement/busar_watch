/* Liste: ekip / POI / sektör — mesafeye göre, seçilen nesne radarda merkezlenir. Konvoy açıkken sıra + hız. */
#include "ui_apps.h"
#include "ui_widgets.h"
#include "ui_nav.h"
#include "watch_data.h"
#include "esp_attr.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char name[28]; char tag; double lat, lon, dist, brg; int64_t ts; float spd; } row_t;
EXT_RAM_BSS_ATTR static row_t s_rows[WD_MAX_PEOPLE + WD_MAX_POI + WD_MAX_SHAPES];
static int s_n;

static int cmp(const void *a, const void *b) { double d = ((const row_t *)a)->dist - ((const row_t *)b)->dist; return d < 0 ? -1 : d > 0; }

static void row_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    ui_radar_center_on(s_rows[i].lat, s_rows[i].lon);
    ui_nav_go_app(0);
}

lv_obj_t *ui_list_build(void)
{
    lv_obj_t *s = w_screen();
    w_label_at(s, &barlow_bold_20, P->text, g_wd.convoy ? "KONVOY" : "L\xC4\xB0STE", SCR_C, 26);
    s_n = 0;
    wd_lock();
    bool have = g_wd.self.valid; double la = g_wd.self.lat, lo = g_wd.self.lon; int64_t now = wd_now_ms();
    for (int i = 0; i < g_wd.n_people && s_n < (int)(sizeof s_rows / sizeof s_rows[0]); i++) {
        row_t *r = &s_rows[s_n++]; snprintf(r->name, sizeof r->name, "%s", g_wd.people[i].name); r->tag = 'E';
        r->lat = g_wd.people[i].lat; r->lon = g_wd.people[i].lon; r->ts = g_wd.people[i].ts; r->spd = g_wd.people[i].spd;
    }
    if (!g_wd.convoy) {
        for (int i = 0; i < g_wd.n_poi; i++) { row_t *r = &s_rows[s_n++]; snprintf(r->name, sizeof r->name, "%s", g_wd.poi[i].title); r->tag = 'P'; r->lat = g_wd.poi[i].lat; r->lon = g_wd.poi[i].lon; r->ts = g_wd.poi[i].ts; r->spd = 0; }
        for (int i = 0; i < g_wd.n_shapes; i++) { wd_shape_t *sh = &g_wd.shapes[i]; if (sh->kind == 2 || !sh->n) continue;
            row_t *r = &s_rows[s_n++]; snprintf(r->name, sizeof r->name, "%s", sh->title); r->tag = 'S'; r->lat = sh->pts[0][0]; r->lon = sh->pts[0][1]; r->ts = 0; r->spd = 0; }
    }
    wd_unlock();
    for (int i = 0; i < s_n; i++) {
        s_rows[i].dist = have ? wd_distance_m(la, lo, s_rows[i].lat, s_rows[i].lon) : 1e12;
        s_rows[i].brg = have ? wd_bearing_deg(la, lo, s_rows[i].lat, s_rows[i].lon) : 0;
    }
    qsort(s_rows, s_n, sizeof s_rows[0], cmp);

    lv_obj_t *box = lv_obj_create(s);
    lv_obj_set_size(box, 340, 350); lv_obj_set_pos(box, SCR_C - 170, 60);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0); lv_obj_set_style_border_width(box, 0, 0); lv_obj_set_style_pad_all(box, 0, 0); lv_obj_set_style_radius(box, 0, 0);
    lv_obj_set_scroll_dir(box, LV_DIR_VER); lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    if (!s_n) w_label_at(box, &barlow_med_20, P->dim, "Kay\xC4\xB1t yok", 170, 100);
    for (int i = 0; i < s_n; i++) {
        lv_obj_t *t = w_tile(box, 0, i * 62, 340, 56, "", false); lv_obj_delete(lv_obj_get_child(t, 0));
        char tg[2] = { s_rows[i].tag, 0 };
        w_label_at(t, &barlow_bold_20, s_rows[i].tag == 'E' ? P->ok : s_rows[i].tag == 'P' ? P->accent : P->dim, tg, 20, 14);
        lv_obj_t *nm = w_label(t, &barlow_bold_20, P->text, s_rows[i].name); lv_obj_set_pos(nm, 40, 4); lv_obj_set_width(nm, 170); lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        char age[24] = ""; if (now && s_rows[i].ts) snprintf(age, sizeof age, "%d dk \xC3\xB6nce", (int)((now - s_rows[i].ts) / 60000));
        char sp[16] = ""; if (g_wd.convoy && s_rows[i].spd > 0) snprintf(sp, sizeof sp, " %d km/h", (int)s_rows[i].spd);
        char b[48]; snprintf(b, sizeof b, "%s%s", age, sp); lv_obj_t *l2 = w_label(t, &barlow_med_16, P->dim, b); lv_obj_set_pos(l2, 40, 30);
        char d[28]; if (s_rows[i].dist > 1e11) snprintf(d, sizeof d, "-"); else if (s_rows[i].dist >= 1000) snprintf(d, sizeof d, "%.1f km", s_rows[i].dist / 1000); else snprintf(d, sizeof d, "%d m", (int)s_rows[i].dist);
        lv_obj_t *dl = w_label(t, &barlow_bold_20, P->accent, d); lv_obj_align(dl, LV_ALIGN_TOP_RIGHT, -8, 4);
        if (s_rows[i].dist < 1e11) { char br[8]; snprintf(br, sizeof br, "%03d\xC2\xB0", (int)s_rows[i].brg); lv_obj_t *bl = w_label(t, &barlow_bold_20, P->dim, br); lv_obj_align(bl, LV_ALIGN_BOTTOM_RIGHT, -8, -4); }
        lv_obj_add_event_cb(t, row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    return s;
}
