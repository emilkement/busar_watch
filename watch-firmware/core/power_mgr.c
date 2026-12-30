/* Ekran durumu: ON -> DIM (zaman aşımının %60'ı) -> AOD veya OFF. Cihaz çalışmaya devam eder
 * (BLE, alarm, M>=5.5 uyarısı aktif kalır); yalnız panel kısılır. */
#include "power_mgr.h"
#include "app_state.h"
#include "ui_nav.h"
#include "ui_faces.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"

static const char *TAG = "pm";
static scr_state_t s_st = SCR_ON;
static int s_shift_tick;

scr_state_t pm_state(void) { return s_st; }
bool pm_screen_is_on(void) { return s_st == SCR_ON || s_st == SCR_DIM; }

void pm_apply_brightness(void)
{
    int b = g_set.brightness, v;
    switch (s_st) {
    case SCR_ON:  v = b; break;
    case SCR_DIM: v = b > 25 ? 8 : 4; break;
    case SCR_AOD: v = 6; break;
    default:      v = 0; break;
    }
    /* Parlaklık komutu (QSPI tx_param) LVGL flush'ı ile aynı SPI hattında: LVGL görevi ile
     * sıralamak için display kilidi altında gönder (kilit yinelenebilir). */
    ESP_LOGI(TAG, "brightness->%d (st=%d)", v, (int)s_st);
    bsp_display_lock(0);
    bsp_display_brightness_set(v);
    bsp_display_unlock();
}

void pm_init(void) { s_st = SCR_ON; ESP_LOGI(TAG, "pm_init: b=%lu to=%lus aod=%d", (unsigned long)g_set.brightness, (unsigned long)g_set.timeout_s, g_set.aod ? 1 : 0); pm_apply_brightness(); }

void pm_wake(void)
{
    bool was_off = !pm_screen_is_on();
    ESP_LOGI(TAG, "pm_wake: was_off=%d st=%d", was_off ? 1 : 0, (int)s_st);
    s_st = SCR_ON;
    bsp_display_lock(0);
    ui_shield_set(false, false);
    if (was_off) {
        ui_nav_aod(false);
        if (g_set.lock_enabled) ui_lock_show();
    }
    lv_display_trigger_activity(NULL);
    bsp_display_unlock();
    pm_apply_brightness();
}

void pm_screen_off(void)
{
    ESP_LOGI(TAG, "pm_screen_off: aod=%d prev_st=%d", g_set.aod ? 1 : 0, (int)s_st);
    bsp_display_lock(0);
    if (g_set.aod) {
        s_st = SCR_AOD;
        ui_nav_aod(true);          /* Minimal kadran; kullanıcının kadran seçimi korunur */
        ui_shield_set(true, false);
    } else {
        s_st = SCR_OFF;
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
    uint32_t idle;
    bsp_display_lock(0);
    idle = lv_display_get_inactive_time(NULL);
    bsp_display_unlock();
    uint32_t to = (uint32_t)g_set.timeout_s * 1000u;

    if (s_st == SCR_ON && idle > to * 6 / 10) { ESP_LOGI(TAG, "pm_poll: ON->DIM idle=%lu to=%lu", (unsigned long)idle, (unsigned long)to); s_st = SCR_DIM; pm_apply_brightness(); }
    else if (s_st == SCR_DIM) {
        if (idle < to * 6 / 10) { ESP_LOGI(TAG, "pm_poll: DIM->ON idle=%lu", (unsigned long)idle); s_st = SCR_ON; pm_apply_brightness(); }
        else if (idle > to) { ESP_LOGI(TAG, "pm_poll: DIM->OFF idle=%lu", (unsigned long)idle); pm_screen_off(); }
    } else if (s_st == SCR_AOD && ++s_shift_tick >= 150) {   /* ~30 sn'de bir 3px kaydır (burn-in) */
        s_shift_tick = 0;
        static const int8_t dx[4] = { 0, 3, 0, -3 }, dy[4] = { 0, 2, 4, 2 };
        static int k; k = (k + 1) & 3;
        ESP_LOGI(TAG, "pm_poll: AOD shift k=%d", k);
        bsp_display_lock(0); face_set_shift(dx[k], dy[k]); bsp_display_unlock();
    }
}
