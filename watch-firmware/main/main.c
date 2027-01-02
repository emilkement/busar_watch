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
#include "esp_lcd_touch.h"
#include "esp_lvgl_port_touch.h"
#include "bsp/esp-bsp.h"
#include "bsp/touch.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#ifndef PWR_REQUIRE_BOOT_HOLD
#define PWR_REQUIRE_BOOT_HOLD 0
#endif

static const char *TAG = "busar";
static inline uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void log_heap(const char *stage)
{
    ESP_LOGI(TAG, "heap[%s]: free_int=%lu largest_int=%u dma=%u psram=%u",
             stage,
             (unsigned long)esp_get_free_internal_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static lv_display_rotation_t to_lv_rot(uint8_t rot)
{
    switch (rot & 3u) {
    case 1:  return LV_DISPLAY_ROTATION_90;
    case 2:  return LV_DISPLAY_ROTATION_180;
    case 3:  return LV_DISPLAY_ROTATION_270;
    default: return LV_DISPLAY_ROTATION_0;
    }
}

#ifndef CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT
#define CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT 12
#endif

static SemaphoreHandle_t s_flush_sem = NULL;
static volatile bool s_tx_in_flight = false;
static esp_lcd_panel_handle_t s_panel = NULL;
static bool s_panel_on = true;

void watch_display_set_power(bool on)
{
    if (!s_panel || s_panel_on == on) return;
    s_panel_on = on;
    esp_err_t err = esp_lcd_panel_disp_on_off(s_panel, on);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "disp_on_off(%d) hata: %s", on ? 1 : 0, esp_err_to_name(err));
    }
}

static void co5300_rounder_event_cb(lv_event_t *e)
{
    lv_area_t *area = (lv_area_t *)lv_event_get_param(e);
    if (!area) return;
    int32_t x1 = area->x1 < 0 ? 0 : area->x1;
    int32_t y1 = area->y1 < 0 ? 0 : area->y1;
    int32_t x2 = area->x2 >= BOARD_LCD_H_RES ? (BOARD_LCD_H_RES - 1) : area->x2;
    int32_t y2 = area->y2 >= BOARD_LCD_V_RES ? (BOARD_LCD_V_RES - 1) : area->y2;
    area->x1 = (x1 >> 1) << 1;
    area->y1 = (y1 >> 1) << 1;
    area->x2 = ((x2 >> 1) << 1) + 1;
    area->y2 = ((y2 >> 1) << 1) + 1;
    if (area->x2 >= BOARD_LCD_H_RES) area->x2 = BOARD_LCD_H_RES - 1;
    if (area->y2 >= BOARD_LCD_V_RES) area->y2 = BOARD_LCD_V_RES - 1;
}

static bool on_lcd_color_trans_done(esp_lcd_panel_io_handle_t panel_io,
                                    esp_lcd_panel_io_event_data_t *edata,
                                    void *user_ctx)
{
    (void)panel_io;
    (void)edata;
    lv_display_t *disp = (lv_display_t *)user_ctx;
    s_tx_in_flight = false;
    BaseType_t high_prio_woken = pdFALSE;
    if (s_flush_sem != NULL) {
        xSemaphoreGiveFromISR(s_flush_sem, &high_prio_woken);
    }
    if (disp != NULL) {
        lv_display_flush_ready(disp);
    }
    return (high_prio_woken == pdTRUE);
}

static void on_flush_start_cb(lv_event_t *e)
{
    (void)e;
    if (s_flush_sem != NULL) {
        xSemaphoreTake(s_flush_sem, 0);
    }
    s_tx_in_flight = true;
}

/* Gercek DMA bitisini bekler; WDT icin CPU'yu bloklar ve hata halinde 50 ms'de kirilir */
static void watch_flush_wait_cb(lv_display_t *disp)
{
    static uint32_t s_timeout_cnt = 0;
    static uint32_t s_last_log_ms = 0;
    (void)disp;

    if (!s_flush_sem) {
        vTaskDelay(1);
        return;
    }
    if (!s_tx_in_flight) {
        return;
    }
    if (xSemaphoreTake(s_flush_sem, pdMS_TO_TICKS(50)) == pdTRUE) {
        return;
    }

    s_tx_in_flight = false;
    s_timeout_cnt++;
    uint32_t t = now_ms();
    if (s_timeout_cnt == 1 || t - s_last_log_ms >= 5000) {
        s_last_log_ms = t;
        ESP_LOGW(TAG, "flush_wait timeout count=%lu free_int=%lu dma_largest=%u",
                 (unsigned long)s_timeout_cnt,
                 (unsigned long)esp_get_free_internal_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    }
}

/* Managed BSP'ye dokunmadan LVGL cizim ve sw_rotate tamponlarini dahili DMA SRAM'e alir */
static lv_display_t *watch_display_start(void)
{
    const lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    esp_err_t err = lvgl_port_init(&port_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init hata: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
        return NULL;
    }

    bsp_display_config_t disp_cfg = { 0 };
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    err = bsp_display_new(&disp_cfg, &panel, &io);
    if (err != ESP_OK || !panel || !io) {
        ESP_LOGE(TAG, "bsp_display_new hata: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
        return NULL;
    }
    s_panel = panel;

    uint32_t buf_h = (uint32_t)CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT;
    if (buf_h < 4u) buf_h = 4u;
    if (buf_h & 1u) buf_h--;
    size_t buf_bytes = (size_t)BOARD_LCD_H_RES * buf_h * 2u;
    size_t dma_largest = heap_caps_get_largest_free_block(MALLOC_CAP_DMA);
    size_t dma_free = heap_caps_get_free_size(MALLOC_CAP_DMA);
    bool use_dma = (dma_largest >= buf_bytes * 2u + 4096u) && (dma_free >= buf_bytes * 2u + 32768u);
    if (!use_dma && buf_h > 8u) {
        buf_h = 8u;
        buf_bytes = (size_t)BOARD_LCD_H_RES * buf_h * 2u;
        use_dma = (dma_largest >= buf_bytes * 2u + 4096u) && (dma_free >= buf_bytes * 2u + 32768u);
    }

    const lvgl_port_display_cfg_t lv_cfg = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = (uint32_t)BOARD_LCD_H_RES * buf_h,
        .double_buffer = false,
        .monochrome = false,
        .hres = BOARD_LCD_H_RES,
        .vres = BOARD_LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .flags = {
            .sw_rotate = true,
            .buff_dma = use_dma,
            .buff_spiram = false,
            .swap_bytes = true,
        },
    };
    lv_display_t *disp = lvgl_port_add_disp(&lv_cfg);
    if (!disp) {
        ESP_LOGE(TAG, "lvgl_port_add_disp NULL dondu (use_dma=%d buf_h=%lu)",
                 use_dma ? 1 : 0, (unsigned long)buf_h);
        return NULL;
    }

    if (!s_flush_sem) {
        s_flush_sem = xSemaphoreCreateBinary();
    }
    bsp_display_lock(0);
    lv_display_add_event_cb(disp, co5300_rounder_event_cb, LV_EVENT_INVALIDATE_AREA, NULL);
    if (s_flush_sem) {
        const esp_lcd_panel_io_callbacks_t io_cbs = {
            .on_color_trans_done = on_lcd_color_trans_done,
        };
        err = esp_lcd_panel_io_register_event_callbacks(io, &io_cbs, disp);
        if (err == ESP_OK) {
            lv_display_add_event_cb(disp, on_flush_start_cb, LV_EVENT_FLUSH_START, NULL);
            lv_display_set_flush_wait_cb(disp, watch_flush_wait_cb);
        } else {
            ESP_LOGW(TAG, "on_color_trans_done kayit hata: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
        }
    } else {
        ESP_LOGW(TAG, "s_flush_sem olusturulamadi; varsayilan flush beklemesi kullanilacak");
    }
    bsp_display_unlock();

    ESP_LOGI(TAG, "Ekran yapilandirildi: buf_h=%lu bytes=%u dma=%d sem=%d",
             (unsigned long)buf_h, (unsigned)buf_bytes, use_dma ? 1 : 0, s_flush_sem ? 1 : 0);

    esp_lcd_touch_handle_t tp = NULL;
    err = bsp_touch_new(NULL, &tp);
    if (err == ESP_OK && tp != NULL) {
        const lvgl_port_touch_cfg_t touch_cfg = {
            .disp = disp,
            .handle = tp,
        };
        if (!lvgl_port_add_touch(&touch_cfg)) {
            ESP_LOGW(TAG, "lvgl_port_add_touch NULL dondu");
        }
    } else {
        ESP_LOGW(TAG, "bsp_touch_new hata: %s (0x%x)", esp_err_to_name(err), (unsigned)err);
    }

    (void)bsp_display_brightness_init();
    return disp;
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
    (void)a;
    uint32_t last_bat_ms = 0, last_gpx_ms = 0, last_mqtt_ms = 0, last_pol_ms = 0, last_clean_ms = 0;
    bool bat_done = false;
    for (;;) {
        bool scr_on = pm_screen_is_on();
        vTaskDelay(pdMS_TO_TICKS(scr_on ? 1000 : 5000));
        scr_on = pm_screen_is_on();
        uint32_t t = now_ms();

        uint32_t bat_iv = (scr_on || g_live.usb) ? 5000u : 60000u;
        if (!bat_done || t - last_bat_ms >= bat_iv) {
            uint32_t mv = battery_read_mv();
            g_live.bat_mv = mv;
            g_live.bat_pct = battery_percent_from_mv(mv);
            g_live.usb = battery_is_charging();
            last_bat_ms = t;
            bat_done = true;
        }

        wd_lock();
        g_live.ble = ble_link_connected();
        g_live.gps_fix = g_wd.self.valid;
        g_live.speed_kmh = g_wd.self.valid ? (int)(g_wd.self.spd * 3.6f + 0.5f) : 0;
        g_live.alt_m = g_wd.self.valid ? (int)g_wd.self.alt : 0;
        g_live.hdg_deg = g_wd.self.has_hdg ? (int)g_wd.self.hdg : -1;
        g_live.convoy = g_wd.convoy;
        g_live.msgs_unread = g_wd.unread;
        g_live.teams = g_wd.online_count;
        g_live.weather_valid = g_wd.weather.valid;
        g_live.weather_temp_x10 = g_wd.weather.temp_x10;
        g_live.weather_code = g_wd.weather.code;
        g_live.weather_is_day = g_wd.weather.is_day;
        snprintf(g_live.nav_text, sizeof g_live.nav_text, "%s", g_wd.nav.active ? g_wd.nav.dist : "");
        double la = g_wd.self.lat, lo = g_wd.self.lon;
        float al = g_wd.self.alt;
        bool v = g_wd.self.valid;
        wd_unlock();

        if (v && t - last_gpx_ms >= 5000u) { last_gpx_ms = t; gpx_log(la, lo, al, wd_now_ms()); }
        if (t - last_mqtt_ms >= 30000u) { last_mqtt_ms = t; mqtt_publish_pos(); }
        uint32_t pol_iv = scr_on ? 2000u : 10000u;
        if (t - last_pol_ms >= pol_iv) { last_pol_ms = t; mqtt_policy_poll(); }
        if (t - last_clean_ms >= 600000u) { last_clean_ms = t; wd_cleanup_24h(); }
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
    esp_pm_config_t pm_cfg = { .max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = false };
    esp_err_t pm_e = esp_pm_configure(&pm_cfg);
    if (pm_e != ESP_OK) ESP_LOGW(TAG, "esp_pm_configure hata: %s", esp_err_to_name(pm_e));
    else ESP_LOGI(TAG, "PM aktif: 40-160 MHz DFS");

    log_heap("disp_pre");
    lv_display_t *disp = watch_display_start();
    bool disp_ready = (disp != NULL);
    power_hw_set_display_ready(disp_ready);
    if (disp_ready) {
        log_heap("disp_post");
        ESP_LOGI(TAG, "Ekran baslatildi (disp=%p, flush_wait_cb=%s)",
                 (void *)disp, s_flush_sem ? "sem" : "off");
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
        log_heap("disp_fail");
        ESP_LOGE(TAG, "bsp_display_start() NULL dondu; ekran/parlaklik cagrilari atlandi");
    }

    gpio_set_direction(BOARD_PIN_PA_CTRL, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_PIN_PA_CTRL, 0);
    gpio_set_direction(BOARD_PIN_CODEC_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_PIN_CODEC_EN, 0);
    log_heap("audio_lazy");

    log_heap("fsk_pre");
    fsk_init();
    log_heap("fsk_post");

    log_heap("ble_pre");
    ble_link_init(); ble_link_set_reply_cb(on_ble_reply);
    log_heap("ble_post");

    log_heap("mqtt_lazy");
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
        if (disp_ready && t - last_pm >= (pm_state() == SCR_OFF ? 1000u : 200u)) { last_pm = t; pm_poll(); }
        vTaskDelay(pdMS_TO_TICKS((!disp_ready || pm_screen_is_on() || power_hw_key_pressed()) ? 10 : 50));
    }
}
