/* Faz 1 doğrulama ekranı: fontlar, Türkçe glifler, çizimli ✓ / →, pil, kapatma halkası. */
#include "ui_bringup.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include <stdio.h>

static lv_obj_t *s_bat, *s_arc;

static lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t, lv_align_t a, int x, int y)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    lv_obj_align(l, a, x, y);
    return l;
}

/* ✓ (fontta yok) -> iki çizgi */
static void draw_check(lv_obj_t *p, int x, int y, lv_color_t c)
{
    static lv_point_precise_t pts[] = { {0, 8}, {6, 14}, {16, 0} };
    lv_obj_t *ln = lv_line_create(p);
    lv_line_set_points(ln, pts, 3);
    lv_obj_set_style_line_width(ln, 3, 0);
    lv_obj_set_style_line_color(ln, c, 0);
    lv_obj_align(ln, LV_ALIGN_TOP_LEFT, x, y);
}

/* → (fontta yok) -> ok çizimi */
static void draw_arrow(lv_obj_t *p, int x, int y, lv_color_t c)
{
    static lv_point_precise_t pts[] = { {0, 8}, {22, 8}, {15, 1}, {22, 8}, {15, 15} };
    lv_obj_t *ln = lv_line_create(p);
    lv_line_set_points(ln, pts, 5);
    lv_obj_set_style_line_width(ln, 3, 0);
    lv_obj_set_style_line_color(ln, c, 0);
    lv_obj_align(ln, LV_ALIGN_TOP_LEFT, x, y);
}

void ui_bringup_create(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    label(scr, &gunplay_72, COL_TEXT, "12:34", LV_ALIGN_TOP_MID, 0, 46);
    s_bat = label(scr, &gunplay_24, COL_AMBER, "4.10V  95%", LV_ALIGN_TOP_MID, 0, 130);
    label(scr, &gunplay_24, COL_DIM, "BUSAR  M5.6  048" "\xC2\xB0", LV_ALIGN_TOP_MID, 0, 164);

    label(scr, &barlow_bold_28, COL_TEXT, "SEKT\xC3\x96R DI\xC5\x9EI", LV_ALIGN_TOP_MID, 0, 205);         /* SEKTÖR DIŞI */
    label(scr, &barlow_med_20, COL_TEXT, "\xC4\x9F\xC5\x9F\xC4\xB1\xC3\xB6\xC3\xBC\xC3\xA7 \xC4\x9E\xC5\x9E\xC4\xB0\xC3\x96\xC3\x9C\xC3\x87  \xE2\x89\xA5 5.5  \xE2\x80\xA2",
          LV_ALIGN_TOP_MID, 0, 245);                                                                       /* ğşıöüç ĞŞİÖÜÇ ≥ 5.5 • */
    label(scr, &barlow_med_16, COL_DIM, "230 m d\xC4\xB1\xC5\x9Far\xC4\xB1da, d\xC3\xB6n\xC3\xBC\xC5\x9F", LV_ALIGN_TOP_MID, 0, 278);
    draw_check(scr, 190, 312, COL_GREEN);
    draw_arrow(scr, 230, 310, COL_AMBER);

    /* kapatma ilerleme halkası (çubuk değil, ince keskin halka) */
    s_arc = lv_arc_create(scr);
    lv_obj_set_size(s_arc, 450, 450);
    lv_obj_center(s_arc);
    lv_arc_set_rotation(s_arc, 270);
    lv_arc_set_bg_angles(s_arc, 0, 360);
    lv_arc_set_range(s_arc, 0, 100);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 4, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, COL_LINE, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, COL_RED, LV_PART_INDICATOR);
    lv_obj_add_flag(s_arc, LV_OBJ_FLAG_HIDDEN);
}

void ui_bringup_set_battery(uint32_t mv, uint8_t pct)
{
    char b[24];
    snprintf(b, sizeof b, "%u.%02uV  %u%%", (unsigned)(mv / 1000), (unsigned)((mv % 1000) / 10), pct);
    lv_label_set_text(s_bat, b);
}

void ui_bringup_set_off_progress(int pct)
{
    if (pct < 0) { lv_obj_add_flag(s_arc, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_HIDDEN);
    lv_arc_set_value(s_arc, pct);
}
