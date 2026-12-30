#pragma once
#include <stdbool.h>
void power_hw_init(void);              /* GP17 giriş, GP18 çıkış(LOW) */
bool power_hw_key_pressed(void);       /* GP17 LOW => true */
void power_hw_latch(bool on);          /* GP18 */
void power_hw_set_display_ready(bool ready); /* bsp_display_start() basariliysa true */
/* Güç kesme: önce latch'i bırakır. Pil üzerindeyken cihaz burada ölür.
 * Hâlâ çalışıyorsa (USB takılı) çevre birimlerini kapatıp Deep Sleep'e girer; uyanma: GP17 LOW. */
void power_hw_cut(void);
