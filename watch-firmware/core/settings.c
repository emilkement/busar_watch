#include "app_state.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>

typedef struct {
    uint8_t  face;
    bool     night;
    bool     driving;
    bool     mute;
    bool     ble_on;
    uint8_t  wifi_mode;
    bool     fsk_listen;
    bool     aod;
    bool     dbl_tap_wake;
    bool     lock_enabled;
    uint8_t  brightness;
    uint8_t  timeout_s;
} settings_v1_t;

static bool valid_timeout(uint32_t t)
{
    return t == 0 || (t <= 60 && (t % 5) == 0);
}

static bool valid_radar_range(uint16_t r)
{
    return r == 250 || r == 500 || r == 1000 || r == 2000 || r == 5000;
}

settings_t g_set = {
    .face = 0, .night = false, .driving = false, .mute = false, .ble_on = true, .wifi_mode = 2,
    .fsk_listen = false, .aod = false, .dbl_tap_wake = true, .lock_enabled = false,
    .brightness = 80, .timeout_s = 15, .rotation = 0, .radar_range_m = 500,
};
live_t g_live = {
    .hdg_deg = -1, .poi_dist_m = -1,
    .weather_valid = false, .weather_temp_x10 = 0, .weather_code = 0, .weather_is_day = true,
};

void settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open("busar", NVS_READONLY, &h) != ESP_OK) return;

    size_t n = 0;
    if (nvs_get_blob(h, "set", NULL, &n) == ESP_OK) {
        if (n == sizeof(settings_t)) {
            settings_t s;
            if (nvs_get_blob(h, "set", &s, &n) == ESP_OK && s.face < 5 &&
                s.brightness >= 5 && s.brightness <= 100 && s.wifi_mode <= 2) {
                if (!valid_timeout((uint32_t)s.timeout_s)) s.timeout_s = 15;
                if (s.rotation > 3) s.rotation = 0;
                if (!valid_radar_range(s.radar_range_m)) s.radar_range_m = 500;
                s.lock_enabled = false;
                s.aod = false;
                s.wifi_mode = 2;
                g_set = s;
            }
        } else if (n == sizeof(settings_v1_t)) {
            settings_v1_t v1;
            if (nvs_get_blob(h, "set", &v1, &n) == ESP_OK && v1.face < 5 &&
                v1.brightness >= 5 && v1.brightness <= 100 && v1.wifi_mode <= 2) {
                g_set.face          = v1.face;
                g_set.night         = v1.night;
                g_set.driving       = v1.driving;
                g_set.mute          = v1.mute;
                g_set.ble_on        = v1.ble_on;
                g_set.wifi_mode     = 2;
                g_set.fsk_listen    = v1.fsk_listen;
                g_set.aod           = false;
                g_set.dbl_tap_wake  = v1.dbl_tap_wake;
                g_set.lock_enabled  = false;
                g_set.brightness    = v1.brightness;
                g_set.timeout_s     = valid_timeout((uint32_t)v1.timeout_s) ? v1.timeout_s : 15;
                g_set.rotation      = 0;
                g_set.radar_range_m = 500;
            }
        }
    }

    nvs_close(h);
}

void settings_save(void)
{
    nvs_handle_t h;
    if (nvs_open("busar", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "set", &g_set, sizeof g_set);
    nvs_commit(h);
    nvs_close(h);
}
