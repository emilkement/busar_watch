#pragma once
#include "lvgl.h"
/* True-black AMOLED taktik palet. Balon/yuvarlak buton YOK: köşe yarıçapı 0, 1px çizgi. */
#define COL_BG     lv_color_hex(0x000000)
#define COL_PANEL  lv_color_hex(0x15181B)   /* mat antrasit */
#define COL_LINE   lv_color_hex(0x2C3238)
#define COL_TEXT   lv_color_hex(0xF2F2F2)
#define COL_DIM    lv_color_hex(0x8A9199)
#define COL_AMBER  lv_color_hex(0xFFB000)
#define COL_GREEN  lv_color_hex(0x3DDC84)
#define COL_RED    lv_color_hex(0xFF3B30)
/* 466 yuvarlak güvenli alan: merkezden r=233. Etkileşimli öğe kenarı r<=210 içinde kalmalı. */
#define SAFE_R     210
