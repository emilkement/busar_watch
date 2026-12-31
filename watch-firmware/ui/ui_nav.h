#pragma once
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>
/* Hepsi LVGL kilidi altında (veya LVGL görevinden) çağrılmalı. */
void ui_nav_init(void);
void ui_nav_rebuild(void);                 /* tema/kadran değişince aktif ekranı yeniden kur */
void ui_nav_aod(bool on);                  /* uyumluluk için tutulur */
void ui_nav_go_face(void);
void ui_nav_go_apps(void);
void ui_nav_go_quick(void);
void ui_nav_go_app(int app_id);
void ui_nav_go_app_opts(void);             /* aktif uygulamanın hızlı ayar çekmecesi */
void ui_nav_apply_rotation(void);          /* g_set.rotation (0..3) -> 0°/90°/180°/270° */
void ui_tick_1s(void);                     /* saniyede bir veri tazele */
/* kilit */
void ui_lock_show(void);
bool ui_is_locked(void);
/* kapatma ilerleme halkası (-1: gizle) */
void ui_shutdown_overlay(int pct);
/* ekran uyku kalkanı: kapalı/şarj ekranında dokunuşları yutar, çift dokunuşu sayar */
void ui_shield_set(bool on, bool opaque_black);
/* şarj ekranı: şarjdayken büyük yüzde + halka */
void ui_charge_set(bool on, uint8_t pct, uint32_t mv);
void ui_charge_update(uint8_t pct, uint32_t mv, int8_t dx, int8_t dy);
/* tekrar kullanılabilir Türkçe çember klavye */
typedef void (*ui_kbd_cb_t)(const char *text, bool ok);
void ui_kbd_open(const char *title, const char *initial, bool secret, ui_kbd_cb_t cb);
