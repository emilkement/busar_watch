#pragma once
#include "lvgl.h"
#include "ui_theme.h"
#include "ui_fonts.h"
lv_obj_t *w_label(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t);
lv_obj_t *w_label_at(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t, int cx, int y);  /* yatayda cx'e ortalı */
lv_obj_t *w_screen(void);                                     /* siyah, kaydırmasız, 0 radius */
lv_obj_t *w_tile(lv_obj_t *p, int x, int y, int w, int h, const char *txt, bool on);  /* keskin köşeli dokunmatik kutu */
void      w_tile_set(lv_obj_t *tile, bool on);
lv_obj_t *w_hline(lv_obj_t *p, int x, int y, int w);
