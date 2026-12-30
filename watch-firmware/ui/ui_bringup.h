#pragma once
#include <stdint.h>
void ui_bringup_create(void);
void ui_bringup_set_battery(uint32_t mv, uint8_t pct);
void ui_bringup_set_off_progress(int pct);   /* <0: gizle */
