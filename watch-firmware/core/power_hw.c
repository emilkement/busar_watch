#include "power_hw.h"
#include "board_config.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp/esp-bsp.h"

void power_hw_init(void)
{
    gpio_config_t in = { .pin_bit_mask = 1ULL << BOARD_PIN_PWR_KEY, .mode = GPIO_MODE_INPUT };
    gpio_config(&in);
    gpio_set_direction(BOARD_PIN_BAT_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_PIN_BAT_EN, 0);   /* latch'i yalnız 2 sn basış doğrulanınca tut */
}

bool power_hw_key_pressed(void) { return gpio_get_level(BOARD_PIN_PWR_KEY) == 0; }

void power_hw_latch(bool on) { gpio_set_level(BOARD_PIN_BAT_EN, on ? 1 : 0); }

void power_hw_cut(void)
{
    power_hw_latch(false);
    vTaskDelay(pdMS_TO_TICKS(400));        /* pil üzerinde: VSYS düşer, burası çalışmaz */

    /* Buraya geldiysek VBUS (USB) VSYS'i besliyor: en düşük akımlı Deep Sleep. */
    bsp_display_brightness_set(0);
    gpio_set_direction(BOARD_PIN_PA_CTRL, GPIO_MODE_OUTPUT);  gpio_set_level(BOARD_PIN_PA_CTRL, 0);
    gpio_set_direction(BOARD_PIN_CODEC_EN, GPIO_MODE_OUTPUT); gpio_set_level(BOARD_PIN_CODEC_EN, 0);
    while (power_hw_key_pressed()) vTaskDelay(pdMS_TO_TICKS(20));   /* bırakılmadan uyuma: anında uyanma olmasın */
    esp_sleep_enable_ext1_wakeup(1ULL << BOARD_PIN_PWR_KEY, ESP_EXT1_WAKEUP_ANY_LOW);
    esp_deep_sleep_start();
}
