file(GLOB FONT_SRCS "../ui/fonts/*.c")
file(GLOB UI_SRCS "../ui/*.c")
idf_component_register(
    SRCS "main.c"
         "../core/power_fsm.c" "../core/power_hw.c" "../core/power_mgr.c" "../core/settings.c"
         "../bsp/battery.c"
         "../proto/crc16.c" "../proto/ble_frame.c"
         "../data/watch_data.c"
         "../net/ble_link.c" "../net/wifi_mqtt.c"
         "../modem/rs32_20.c" "../modem/fsk_modem.c"
         "../audio/audio_out.c" "../audio/ptt.c"
         "../storage/gpx.c"
         ${UI_SRCS} ${FONT_SRCS}
    INCLUDE_DIRS "." "../bsp" "../core" "../ui" "../proto" "../data" "../net" "../modem" "../audio" "../storage"
    REQUIRES json bt mqtt esp_wifi esp_netif esp_event nvs_flash esp_adc esp_timer esp_pm esp-tls mbedtls esp_http_client esp_driver_gpio driver esp_lcd espressif__esp_lcd_touch spiffs esp_partition app_update
)
