#pragma once
#include "lvgl.h"
#include <stdbool.h>
/* Gün: antrasit + amber/yeşil/kırmızı. Gece: kırmızı-siyah (mevcut SAR RadioMap gece mantığı).
 * Köşe yarıçapı HER YERDE 0 (balon buton yok); ayırıcılar 1px. */
typedef struct { lv_color_t bg, panel, line, text, dim, accent, ok, alert; } pal_t;
extern const pal_t *P;
void theme_set_night(bool night);

/* 466 yuvarlak güvenli alan: etkileşimli öğeler merkezden r<=210 içinde kalmalı. */
#define SCR_W 466
#define SCR_C 233
#define SAFE_R 210
/* verilen y'de (üst kenardan) güvenli yarı genişlik (px) */
int theme_safe_half_width(int y);
