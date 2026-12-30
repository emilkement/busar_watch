#pragma once
#include "lvgl.h"
#include <stdbool.h>
/* Hepsi LVGL kilidi altında (veya LVGL görevinden) çağrılmalı. */
void ui_nav_init(void);
void ui_nav_rebuild(void);                 /* tema/kadran değişince aktif ekranı yeniden kur */
void ui_nav_aod(bool on);                  /* AOD: Minimal kadranı göster/bırak */
void ui_nav_go_face(void);
void ui_nav_go_apps(void);
void ui_nav_go_quick(void);
void ui_nav_go_app(int app_id);
void ui_tick_1s(void);                     /* saniyede bir veri tazele */
/* kilit */
void ui_lock_show(void);
bool ui_is_locked(void);
/* kapatma ilerleme halkası (-1: gizle) */
void ui_shutdown_overlay(int pct);
/* ekran uyku kalkanı: kapalı/AOD iken dokunuşları yutar, çift dokunuşu sayar */
void ui_shield_set(bool on, bool opaque_black);
