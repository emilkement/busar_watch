#pragma once
#include "lvgl.h"
#define FACE_COUNT 5
extern const char *const FACE_NAMES[FACE_COUNT];
/* Kadran ekranı oluşturur. update 1 sn'de bir çağrılır. */
lv_obj_t *face_create(int idx);
void      face_update(void);
void      face_set_shift(int dx, int dy);   /* AOD piksel kaydırma (burn-in) */
