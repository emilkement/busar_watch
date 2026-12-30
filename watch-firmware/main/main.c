/* BUSAR Watch — Faz 1 bring-up: güç tuşu/latch, ekran, dokunmatik, pil, fontlar. */
#include "board_config.h"
#include "power_fsm.h"
#include "power_hw.h"
#include "battery.h"
#include "ui_bringup.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "busar";
static inline uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void shutdown_sequence(void)
{
    ESP_LOGI(TAG, "shutdown: NVS/GPX/MQTT/BLE temizliği (sonraki fazlarda doldurulur)");
    /* Faz 2+: NVS commit, GPX kapat, MQTT offline status + DISCONNECT, BLE disconnect */
}

void app_main(void)
{
    power_hw_init();
    power_fsm_t fsm;
    power_fsm_init(&fsm, now_ms(), power_hw_key_pressed());

    /* 1) Açılış doğrulaması: 2 sn basılı mı? (ekran/radyo açılmadan, en düşük güç) */
    for (;;) {
        power_event_t e = power_fsm_tick(&fsm, now_ms(), power_hw_key_pressed());
        if (e.action == PWR_ACT_LATCH_ON) { power_hw_latch(true); break; }
        if (e.action == PWR_ACT_ABORT_BOOT) {
            ESP_LOGW(TAG, "açılış basışı yetersiz");
            vTaskDelay(pdMS_TO_TICKS(5000));   /* USB ile programlama için kısa tolerans */
            power_hw_cut();                    /* pil: ölür; USB: deep sleep */
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* 2) Donanım */
    battery_init();
    bsp_display_start();
    bsp_display_lock(0);
    ui_bringup_create();
    bsp_display_unlock();

    /* 3) Ana döngü: güç tuşu + pil */
    bool screen_on = true; uint32_t last_bat = 0;
    for (;;) {
        uint32_t t = now_ms();
        power_event_t e = power_fsm_tick(&fsm, t, power_hw_key_pressed());
        switch (e.action) {
        case PWR_ACT_SCREEN_ON:  bsp_display_brightness_set(80); screen_on = true;  break;
        case PWR_ACT_SCREEN_OFF: bsp_display_brightness_set(0);  screen_on = false; break;
        case PWR_ACT_SHOW_OFF_PROGRESS:
            if (!screen_on) { bsp_display_brightness_set(80); screen_on = true; }
            bsp_display_lock(0); ui_bringup_set_off_progress(e.arg); bsp_display_unlock(); break;
        case PWR_ACT_HIDE_OFF_PROGRESS:
            bsp_display_lock(0); ui_bringup_set_off_progress(-1); bsp_display_unlock(); break;
        case PWR_ACT_BEGIN_SHUTDOWN:
            bsp_display_lock(0); ui_bringup_set_off_progress(100); bsp_display_unlock();
            shutdown_sequence();
            bsp_display_brightness_set(0);
            power_fsm_shutdown_done(&fsm); break;
        case PWR_ACT_CUT_POWER: power_hw_cut(); break;   /* geri dönmez (pil) / deep sleep (USB) */
        default: break;
        }
        if (t - last_bat > 5000 || last_bat == 0) {
            last_bat = t;
            uint32_t mv = battery_read_mv();
            bsp_display_lock(0); ui_bringup_set_battery(mv, battery_percent_from_mv(mv)); bsp_display_unlock();
            ESP_LOGI(TAG, "vbat=%u mV", (unsigned)mv);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
