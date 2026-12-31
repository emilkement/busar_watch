/* Ekran durumu: ON <-> OFF. Otomatik kısma yok; süre dolunca veya GPIO 17 kısa basışta kapanır. */
#include "power_mgr.h"
#include "app_state.h"
#include "ui_nav.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"

static const char *TAG = "pm";
static scr_state_t s_st = SCR_ON;

scr_state_t pm_state(void) { return s_st; }
bool pm_screen_is_on(void) { return s_st == SCR_ON; }

void pm_apply_brightness(void)
{
    int v = 0;
    if (s_st == SCR_ON) {
        v = (int)g_set.brightness;
        if (v < 5) v = 5;
        if (v > 100) v = 100;
    }
    ESP_LOGI(TAG, "brightness->%d (st=%d)", v, (int)s_st);
    bsp_display_lock(0);
    bsp_display_brightness_set(v);
    bsp_display_unlock();
}

void pm_init(void)
{
    s_st = SCR_ON;
    ESP_LOGI(TAG, "pm_init: b=%lu to=%lus", (unsigned long)g_set.brightness, (unsigned long)g_set.timeout_s);
    pm_apply_brightness();
}

void pm_wake(void)
{
    bool was_off = !pm_screen_is_on();
    ESP_LOGI(TAG, "pm_wake: was_off=%d st=%d", was_off ? 1 : 0, (int)s_st);
    s_st = SCR_ON;
    bsp_display_lock(0);
    ui_shield_set(false, false);
    lv_display_trigger_activity(NULL);
    bsp_display_unlock();
    pm_apply_brightness();
}

void pm_screen_off(void)
{
    ESP_LOGI(TAG, "pm_screen_off: prev_st=%d", (int)s_st);
    s_st = SCR_OFF;
    bsp_display_lock(0);
    ui_shield_set(true, true);
    bsp_display_unlock();
    pm_apply_brightness();
}

void pm_on_double_tap(void)
{
    if (!pm_screen_is_on() && g_set.dbl_tap_wake) pm_wake();
}

void pm_poll(void)
{
    if (s_st != SCR_ON || g_set.timeout_s == 0) return;
    uint32_t idle;
    bsp_display_lock(0);
    idle = lv_display_get_inactive_time(NULL);
    bsp_display_unlock();
    uint32_t to = (uint32_t)g_set.timeout_s * 1000u;
    if (idle >= to) {
        ESP_LOGI(TAG, "pm_poll: ON->OFF idle=%lu to=%lu", (unsigned long)idle, (unsigned long)to);
        pm_screen_off();
    }
}
