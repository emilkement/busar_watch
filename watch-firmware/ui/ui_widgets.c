#include "ui_widgets.h"

lv_obj_t *w_label(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, t);
    return l;
}

lv_obj_t *w_label_at(lv_obj_t *p, const lv_font_t *f, lv_color_t c, const char *t, int cx, int y)
{
    lv_obj_t *l = w_label(p, f, c, t);
    lv_obj_set_width(l, 300);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, cx - 150, y);
    return l;
}

lv_obj_t *w_screen(void)
{
    lv_obj_t *s = lv_obj_create(NULL);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s, P->bg, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s, 0, 0);
    lv_obj_set_style_border_width(s, 0, 0);
    lv_obj_set_style_pad_all(s, 0, 0);
    return s;
}

lv_obj_t *w_tile(lv_obj_t *p, int x, int y, int w, int h, const char *txt, bool on)
{
    lv_obj_t *t = lv_obj_create(p);
    lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(t, w, h);
    lv_obj_set_pos(t, x, y);
    lv_obj_set_style_radius(t, 0, 0);
    lv_obj_set_style_bg_color(t, P->panel, 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(t, 1, 0);
    lv_obj_set_style_pad_all(t, 0, 0);
    lv_obj_t *l = w_label(t, &barlow_bold_16, P->text, txt);
    lv_obj_center(l);
    w_tile_set(t, on);
    return t;
}

void w_tile_set(lv_obj_t *t, bool on)
{
    lv_obj_set_style_border_color(t, on ? P->accent : P->line, 0);
    lv_obj_t *l = lv_obj_get_child(t, 0);
    if (l) lv_obj_set_style_text_color(l, on ? P->accent : P->dim, 0);
}

lv_obj_t *w_hline(lv_obj_t *p, int x, int y, int w)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, 1);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_bg_color(o, P->line, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}
