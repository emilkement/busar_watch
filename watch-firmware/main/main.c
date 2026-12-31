/* BUSAR Watch OS — ana giris. Guc tusu FSM, ekran/LVGL, BLE, Wi-Fi/MQTT, modem. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board_config.h"
#include "power_fsm.h"
#include "power_hw.h"
#include "power_mgr.h"
#include "battery.h"
#include "app_state.h"
#include "watch_data.h"
#include "ble_link.h"
#include "wifi_mqtt.h"
#include "fsk_modem.h"
#include "gpx.h"
#include "audio.h"
#include "ui_nav.h"
#include "ui_apps.h"
#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef PWR_REQUIRE_BOOT_HOLD
#define PWR_REQUIRE_BOOT_HOLD 0
#endif

static const char *TAG = "busar";
static inline uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static lv_display_rotation_t to_lv_rot(uint8_t rot)
{
    switch (rot & 3u) {
    case 1:  return LV_DISPLAY_ROTATION_90;
    case 2:  return LV_DISPLAY_ROTATION_180;
    case 3:  return LV_DISPLAY_ROTATION_270;
    default: return LV_DISPLAY_ROTATION_0;
    }
}

/* Normal flush beklemesini maksimum hizda tutar; takilma veya yogun akista IDLE WDT icin CPU'yu birakir */
static void watch_flush_wait_cb(lv_display_t *disp)
{
    static uint32_t s_wait_cnt = 0;
    static int64_t s_wait_start_us = 0;
    static int64_t s_last_call_us = 0;
    static int64_t s_last_yield_us = 0;
    static uint32_t s_last_log_ms = 0;
    (void)disp;

    s_wait_cnt++;
    int64_t now_us = esp_timer_get_time();
    if (now_us - s_last_call_us > 1500) {
        s_wait_start_us = now_us;
    }
    s_last_call_us = now_us;

    if ((now_us - s_wait_start_us >= 4000) || (now_us - s_last_yield_us >= 15000)) {
        s_last_yield_us = now_us;
        vTaskDelay(1);
    } else {
        esp_rom_delay_us(50);
    }

    uint32_t t = (uint32_t)(now_us / 1000);
    if (s_wait_cnt == 1 || t - s_last_log_ms >= 5000) {
        s_last_log_ms = t;
        ESP_LOGW(TAG, "flush_wait_cb count=%lu free_int=%lu dma_largest=%u",
                 (unsigned long)s_wait_cnt,
                 (unsigned long)esp_get_free_internal_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    }
}

static void on_ble_reply(int cid, bool ok, const char *msg)
{
    (void)cid;
    bsp_display_lock(0);
    if (msg && msg[0]) { if (ok && strchr(msg, ' ')) ptt_handle_text("cmd", msg); }
    if (!ok) app_toast(msg && msg[0] ? msg : "Komut ba\xC5\x9F" "ar\xC4\xB1s\xC4\xB1z", true);
    bsp_display_unlock();
}

/* saniyede bir: pil, konum, hava durumu, canli veri, iz, 24 saat temizligi */
static void live_task(void *a)
{
    (void)a; uint32_t n = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000)); n++;
        if (n % 5 == 1) { uint32_t mv = battery_read_mv(); g_live.bat_mv = mv; g_live.bat_pct = battery_percent_from_mv(mv); }
        wd_lock();
        g_live.ble = ble_link_connected();
        g_live.gps_fix = g_wd.self.valid;
        g_live.speed_kmh = g_wd.self.valid ? (int)(g_wd.self.spd * 3.6f + 0.5f) : 0;
        g_live.alt_m = g_wd.self.valid ? (int)g_wd.self.alt : 0;
        g_live.hdg_deg = g_wd.self.has_hdg ? (int)g_wd.self.hdg : -1;
        g_live.convoy = g_wd.convoy;
        g_live.msgs_unread = g_wd.unread; g_live.teams = g_wd.online_count;
        g_live.weather_valid = g_wd.weather.valid;
        g_live.weather_temp_x10 = g_wd.weather.temp_x10;
        g_live.weather_code = g_wd.weather.code;
        g_live.weather_is_day = g_wd.weather.is_day;
        snprintf(g_live.nav_text, sizeof g_live.nav_text, "%s", g_wd.nav.active ? g_wd.nav.dist : "");
        double la = g_wd.self.lat, lo = g_wd.self.lon; float al = g_wd.self.alt; bool v = g_wd.self.valid;
        wd_unlock();
        if (v && n % 5 == 0) gpx_log(la, lo, al, wd_now_ms());
        if (n % 30 == 0) mqtt_publish_pos();
        if (n % 2 == 0) mqtt_policy_poll();
        if (n % 600 == 0) wd_cleanup_24h();
    }
}

static void shutdown_sequence(void)
{
    ESP_LOGI(TAG, "kapanis: GPX, ayarlar, MQTT, BLE");
    settings_save(); gpx_close(); mqtt_shutdown(); ble_link_shutdown();
}

void app_main(void)
{
    power_hw_init();
    int pwr_key_raw = gpio_get_level(BOARD_PIN_PWR_KEY);
    ESP_LOGI(TAG, "boot: reset_reason=%d wakeup_cause=%d PWR_KEY(GPIO%d)_raw=%d (pressed=%d)",
             (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause(),
             BOARD_PIN_PWR_KEY, pwr_key_raw, power_hw_key_pressed() ? 1 : 0);
    if (pwr_key_raw == 0) {
        ESP_LOGW(TAG, "PWR_KEY (GPIO%d) acilista LOW: basili, sikismis, floating veya ters polarite olabilir (surekli LOW ise press_consumed=true kalir; HIGH->LOW ziplarsa 2.5 sn sonra PWR_ACT_BEGIN_SHUTDOWN/CUT_POWER tetiklenebilir)", BOARD_PIN_PWR_KEY);
    }

    power_fsm_t fsm; power_fsm_init(&fsm, now_ms(), power_hw_key_pressed());
    for (;;) {                                           /* 2 sn basili tutma dogrulamasi */
        power_event_t e = power_fsm_tick(&fsm, now_ms(), power_hw_key_pressed());
        if (e.action == PWR_ACT_LATCH_ON) { power_hw_latch(true); break; }
        if (e.action == PWR_ACT_ABORT_BOOT) {
#if PWR_REQUIRE_BOOT_HOLD
            ESP_LOGW(TAG, "PWR_KEY (GPIO%d) boot sirasinda basili degil; 5 sn sonra power_hw_cut()/deep sleep", BOARD_PIN_PWR_KEY);
            vTaskDelay(pdMS_TO_TICKS(5000));
            power_hw_cut();
#else
            power_hw_latch(true);
            bool key_now = power_hw_key_pressed();
            fsm.state = PWR_ST_ON_SCREEN_ON;
            fsm.key_raw_prev = key_now;
            fsm.key_stable = key_now;
            fsm.key_change_ms = now_ms();
            fsm.press_consumed = key_now;
            ESP_LOGW(TAG, "PWR_REQUIRE_BOOT_HOLD=0: PWR_KEY (GPIO%d) raw=%d, uyku/guc kesme kilidi atlandi; latch aktif, bsp_display_start() adimina devam ediliyor",
                     BOARD_PIN_PWR_KEY, gpio_get_level(BOARD_PIN_PWR_KEY));
            break;
#endif
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) { nvs_flash_erase(); nvs_flash_init(); }
    setenv("TZ", "<+03>-3", 1); tzset();                 /* Turkiye UTC+3 */
    settings_load(); wd_init(); battery_init(); gpx_init();

    ESP_LOGI(TAG, "bsp_display_start oncesi: free_int=%lu dma_largest=%u",
             (unsigned long)esp_get_free_internal_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    lv_display_t *disp = bsp_display_start();
    bool disp_ready = (disp != NULL);
    power_hw_set_display_ready(disp_ready);
    if (disp_ready) {
        /* Lock almadan kaydet: taskLVGL lock tutarken spin ediyorsa dongu hemen kirilir */
        lv_display_set_flush_wait_cb(disp, watch_flush_wait_cb);
        ESP_LOGI(TAG, "Ekran baslatildi (disp=%p, flush_wait_cb aktif): free_int=%lu dma_largest=%u",
                 (void *)disp,
                 (unsigned long)esp_get_free_internal_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
        bsp_display_lock(0);
        if (g_set.rotation > 3) g_set.rotation = 0;
        if (g_set.rotation != 0) {
            lv_display_set_rotation(disp, to_lv_rot(g_set.rotation));
            ESP_LOGI(TAG, "Kayitli ekran yonu uygulandi: %u derece", (unsigned)(g_set.rotation * 90u));
        }
        ui_nav_init();
        bsp_display_unlock();
        pm_init();
    } else {
        ESP_LOGE(TAG, "bsp_display_start() NULL dondu; ekran/parlaklik cagrilari atlandi");
    }

    audio_init(); fsk_init();
    ble_link_init(); ble_link_set_reply_cb(on_ble_reply);
    mqtt_init();
    xTaskCreate(live_task, "live", 6144, NULL, 3, NULL);

    uint32_t last_pm = 0;
    for (;;) {
        uint32_t t = now_ms();
        /* UI tarafindan (Ekrani Kapat / zaman asimi) degisen ekran durumunu FSM ile esle */
        bool on = pm_screen_is_on();
        if (fsm.state == PWR_ST_ON_SCREEN_ON && !on) fsm.state = PWR_ST_ON_SCREEN_OFF;
        else if (fsm.state == PWR_ST_ON_SCREEN_OFF && on) fsm.state = PWR_ST_ON_SCREEN_ON;

        power_event_t e = power_fsm_tick(&fsm, t, power_hw_key_pressed());
        switch (e.action) {
        case PWR_ACT_SCREEN_ON:  if (disp_ready) pm_wake(); break;
        case PWR_ACT_SCREEN_OFF: if (disp_ready) pm_screen_off(); break;
        case PWR_ACT_SHOW_OFF_PROGRESS: if (disp_ready) { if (!pm_screen_is_on()) pm_wake(); bsp_display_lock(0); ui_shutdown_overlay(e.arg); bsp_display_unlock(); } break;
        case PWR_ACT_HIDE_OFF_PROGRESS: if (disp_ready) { bsp_display_lock(0); ui_shutdown_overlay(-1); bsp_display_unlock(); } break;
        case PWR_ACT_BEGIN_SHUTDOWN:
            if (disp_ready) { bsp_display_lock(0); ui_shutdown_overlay(100); bsp_display_unlock(); }
            shutdown_sequence();
            if (disp_ready) { bsp_display_lock(0); bsp_display_brightness_set(0); bsp_display_unlock(); }
            power_fsm_shutdown_done(&fsm); break;
        case PWR_ACT_CUT_POWER: power_hw_cut(); break;
        default: break;
        }
        if (disp_ready && t - last_pm >= 200) { last_pm = t; pm_poll(); }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
