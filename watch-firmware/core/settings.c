#include "app_state.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>

static bool valid_timeout(uint32_t t)
{
    return t == 0 || (t <= 60 && (t % 5) == 0);
}

settings_t g_set = {
    .face = 0, .night = false, .driving = false, .mute = false, .ble_on = true, .wifi_mode = 0,
    .fsk_listen = false, .aod = false, .dbl_tap_wake = true, .lock_enabled = false,
    .brightness = 80, .timeout_s = 15,
};
live_t g_live = { .hdg_deg = -1, .poi_dist_m = -1 };

void settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open("busar", NVS_READONLY, &h) != ESP_OK) return;
    settings_t s;
    size_t n = sizeof s;
    if (nvs_get_blob(h, "set", &s, &n) == ESP_OK && n == sizeof s && s.face < 5 &&
        s.brightness >= 5 && s.brightness <= 100 && s.wifi_mode <= 2) {
        if (!valid_timeout((uint32_t)s.timeout_s)) s.timeout_s = 15;
        s.lock_enabled = false;
        s.aod = false;
        g_set = s;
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
