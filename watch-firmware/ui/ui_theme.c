#include "ui_theme.h"
#include <math.h>

static const pal_t DAY = {
    .bg = LV_COLOR_MAKE(0x00,0x00,0x00), .panel = LV_COLOR_MAKE(0x15,0x18,0x1B), .line = LV_COLOR_MAKE(0x2C,0x32,0x38),
    .text = LV_COLOR_MAKE(0xF2,0xF2,0xF2), .dim = LV_COLOR_MAKE(0x8A,0x91,0x99), .accent = LV_COLOR_MAKE(0xFF,0xB0,0x00),
    .ok = LV_COLOR_MAKE(0x3D,0xDC,0x84), .alert = LV_COLOR_MAKE(0xFF,0x3B,0x30) };
static const pal_t NIGHT = {
    .bg = LV_COLOR_MAKE(0x00,0x00,0x00), .panel = LV_COLOR_MAKE(0x16,0x06,0x06), .line = LV_COLOR_MAKE(0x4A,0x12,0x12),
    .text = LV_COLOR_MAKE(0xE0,0x2A,0x22), .dim = LV_COLOR_MAKE(0x7A,0x1C,0x18), .accent = LV_COLOR_MAKE(0xFF,0x30,0x20),
    .ok = LV_COLOR_MAKE(0xB0,0x20,0x18), .alert = LV_COLOR_MAKE(0xFF,0x50,0x40) };
const pal_t *P = &DAY;

void theme_set_night(bool night) { P = night ? &NIGHT : &DAY; }

int theme_safe_half_width(int y)
{
    float dy = (float)y - SCR_C;
    float r = SAFE_R + 10;                       /* kenara 13 px güvenlik payı */
    float v = r * r - dy * dy;
    return v <= 0 ? 0 : (int)sqrtf(v);
}
