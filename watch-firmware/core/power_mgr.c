/* Ekran durumu: ON -> şarjdaysa SCR_AOD (yüzde ekranı), değilse SCR_OFF (tam siyah, 0). */
#include "power_mgr.h"
#include "app_state.h"
#include "battery.h"
#include "ui_nav.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"

static const char *TAG = "pm";
extern void watch_display_set_power(bool on);
static scr_state_t s_st = SCR_ON;
static int s_upd_tick;
static int s_shift_tick;
static int s_shift_k;

static const int8_t s_dx[4] = { 0, 4, 0, -4 };
static const int8_t s_dy[4] = { 0, 3, 6, 3 };

scr_state_t pm_state(void) { return s_st; }
bool pm_screen_is_on(void) { return s_st == SCR_ON; }

void pm_apply_brightness(void)
{
    int v = 0;
    if (s_st == SCR_ON) {
        v = (int)g_set.brightness;
        if (v < 5) v = 5;
        if (v > 100) v = 100;
    } else if (s_st == SCR_AOD) {
        v = (int)g_set.brightness;
        if (v > 15) v = 15;
        if (v < 6) v = 6;
    }
    ESP_LOGI(TAG, "brightness->%d (st=%d)", v, (int)s_st);
    bsp_display_lock(0);
    if (s_st == SCR_OFF) {
        bsp_display_brightness_set(0);
        watch_display_set_power(false);
    } else {
        watch_display_set_power(true);
        bsp_display_brightness_set(v);
    }
    bsp_display_unlock();
}

void pm_init(void)
{
    s_st = SCR_ON;
    s_upd_tick = 0;
    s_shift_tick = 0;
    s_shift_k = 0;
    bsp_display_lock(0);
    ui_charge_set(false, 0, 0);
    bsp_display_unlock();
    ESP_LOGI(TAG, "pm_init: b=%lu to=%lus", (unsigned long)g_set.brightness, (unsigned long)g_set.timeout_s);
    pm_apply_brightness();
}

void pm_wake(void)
{
    bool was_off = !pm_screen_is_on();
    ESP_LOGI(TAG, "pm_wake: was_off=%d st=%d", was_off ? 1 : 0, (int)s_st);
    s_st = SCR_ON;
    bsp_display_lock(0);
    ui_charge_set(false, 0, 0);
    ui_shield_set(false, false);
    lv_display_trigger_activity(NULL);
    bsp_display_unlock();
    pm_apply_brightness();
}

void pm_screen_off(void)
{
    bool chg = battery_is_charging();
    ESP_LOGI(TAG, "pm_screen_off: chg=%d prev_st=%d", chg ? 1 : 0, (int)s_st);
    s_upd_tick = 0;
    s_shift_tick = 0;
    s_shift_k = 0;
    bsp_display_lock(0);
    if (chg) {
        s_st = SCR_AOD;
        ui_charge_set(true, (uint8_t)g_live.bat_pct, (uint32_t)g_live.bat_mv);
        ui_shield_set(true, false);
    } else {
        s_st = SCR_OFF;
        ui_charge_set(false, 0, 0);
        ui_shield_set(true, true);
    }
    bsp_display_unlock();
    pm_apply_brightness();
}

void pm_on_double_tap(void)
{
    if (!pm_screen_is_on() && g_set.dbl_tap_wake) pm_wake();
}

void pm_poll(void)
{
    bool chg = battery_is_charging();

    if (s_st == SCR_ON) {
        if (g_set.timeout_s == 0) return;
        uint32_t idle;
        bsp_display_lock(0);
        idle = lv_display_get_inactive_time(NULL);
        bsp_display_unlock();
        uint32_t to = (uint32_t)g_set.timeout_s * 1000u;
        if (idle >= to) {
            ESP_LOGI(TAG, "pm_poll: ON->OFF idle=%lu to=%lu chg=%d",
                     (unsigned long)idle, (unsigned long)to, chg ? 1 : 0);
            pm_screen_off();
        }
        return;
    }

    if (s_st == SCR_OFF && chg) {
        s_st = SCR_AOD;
        s_upd_tick = 0;
        s_shift_tick = 0;
        s_shift_k = 0;
        ESP_LOGI(TAG, "pm_poll: OFF->CHARGE");
        bsp_display_lock(0);
        ui_charge_set(true, (uint8_t)g_live.bat_pct, (uint32_t)g_live.bat_mv);
        ui_shield_set(true, false);
        bsp_display_unlock();
        pm_apply_brightness();
        return;
    }

    if (s_st == SCR_AOD) {
        if (!chg) {
            s_st = SCR_OFF;
            ESP_LOGI(TAG, "pm_poll: CHARGE->OFF");
            bsp_display_lock(0);
            ui_charge_set(false, 0, 0);
            ui_shield_set(true, true);
            bsp_display_unlock();
            pm_apply_brightness();
            return;
        }
        s_upd_tick++;
        s_shift_tick++;
        bool do_upd = (s_upd_tick >= 10);       /* ~2 sn'de bir yüzde/voltaj tazele */
        bool do_shift = (s_shift_tick >= 150);  /* ~30 sn'de bir burn-in kaydır */
        if (do_upd || do_shift) {
            if (do_upd) s_upd_tick = 0;
            if (do_shift) { s_shift_tick = 0; s_shift_k = (s_shift_k + 1) & 3; }
            bsp_display_lock(0);
            ui_charge_update((uint8_t)g_live.bat_pct, (uint32_t)g_live.bat_mv,
                             s_dx[s_shift_k], s_dy[s_shift_k]);
            bsp_display_unlock();
        }
    }
}
