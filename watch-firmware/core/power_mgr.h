#pragma once
#include <stdbool.h>
typedef enum { SCR_ON, SCR_DIM, SCR_AOD, SCR_OFF } scr_state_t;
void        pm_init(void);
scr_state_t pm_state(void);
bool        pm_screen_is_on(void);        /* ON veya DIM */
void        pm_wake(void);                /* PWR kısa basış / çift dokunuş */
void        pm_screen_off(void);          /* "Ekranı Kapat": karart (AOD açıksa AOD'ye) — cihazı KAPATMAZ */
void        pm_apply_brightness(void);
void        pm_poll(void);                /* ~200 ms'de bir, LVGL kilidi dışında */
void        pm_on_double_tap(void);       /* UI kalkanından */
