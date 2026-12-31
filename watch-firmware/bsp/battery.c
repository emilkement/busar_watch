#include "battery.h"
#include "board_config.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_timer.h"
#if __has_include("soc/soc.h") && __has_include("soc/usb_serial_jtag_reg.h")
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#endif

static const char *TAG = "bat";

/* Multimetre karsilastirmasindan sonra buradan ince ayar yapilabilir */
#ifndef BOARD_BAT_CAL_NUM
#define BOARD_BAT_CAL_NUM   1000u
#define BOARD_BAT_CAL_DEN   1000u
#endif
#ifndef BOARD_BAT_OFFSET_MV
#define BOARD_BAT_OFFSET_MV 0
#endif

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_ch;

static uint32_t s_ema_mv;
static int64_t  s_last_log_us;

static uint32_t s_base_mv;
static int64_t  s_base_us;
static int      s_drop_cnt;
static bool     s_vbat_chg;

static uint32_t s_last_fr;
static int64_t  s_last_fr_change_us;
static bool     s_fr_init;

void battery_init(void)
{
    adc_unit_t unit;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(BOARD_PIN_BAT_ADC, &unit, &s_ch));
    adc_oneshot_unit_init_cfg_t u = { .unit_id = unit };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&u, &s_adc));
    adc_oneshot_chan_cfg_t c = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_ch, &c));
    adc_cali_curve_fitting_config_t cc = { .unit_id = unit, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT };
    if (adc_cali_create_scheme_curve_fitting(&cc, &s_cali) != ESP_OK) s_cali = NULL;
    ESP_LOGI(TAG, "ADC hazir (cali=%s)", s_cali ? "curve" : "lineer");
}

uint32_t battery_read_mv(void)
{
    if (!s_adc) return 0;

    uint32_t vals[16];
    for (int i = 0; i < 16; i++) {
        int raw = 0, mv = 0;
        adc_oneshot_read(s_adc, s_ch, &raw);
        if (s_cali) adc_cali_raw_to_voltage(s_cali, raw, &mv);
        else mv = raw * 3100 / 4095;
        vals[i] = (mv > 0) ? (uint32_t)mv : 0u;
    }
    /* Sirala ve en dusuk 2 / en yuksek 2 ornegi at (anlik dip/sicramalari bastir) */
    for (int i = 1; i < 16; i++) {
        uint32_t k = vals[i];
        int j = i - 1;
        while (j >= 0 && vals[j] > k) { vals[j + 1] = vals[j]; j--; }
        vals[j + 1] = k;
    }
    uint32_t sum = 0;
    for (int i = 2; i < 14; i++) sum += vals[i];
    uint32_t adc_mv = (sum + 6u) / 12u;

    int32_t raw_vbat = (int32_t)(((uint64_t)adc_mv * BOARD_BAT_DIV_NUM * BOARD_BAT_CAL_NUM +
                                  ((uint64_t)BOARD_BAT_DIV_DEN * BOARD_BAT_CAL_DEN) / 2u) /
                                 ((uint64_t)BOARD_BAT_DIV_DEN * BOARD_BAT_CAL_DEN));
    raw_vbat += BOARD_BAT_OFFSET_MV;
    if (raw_vbat < 0) raw_vbat = 0;
    uint32_t v_cur = (uint32_t)raw_vbat;

    if (s_ema_mv == 0 || (v_cur > s_ema_mv ? v_cur - s_ema_mv : s_ema_mv - v_cur) > 200u) {
        s_ema_mv = v_cur;
    } else {
        s_ema_mv = (s_ema_mv * 3u + v_cur + 2u) / 4u;
    }
    uint32_t vbat = s_ema_mv;

    int64_t now = esp_timer_get_time();
    if (s_last_log_us == 0 || now - s_last_log_us >= 10000000LL) {
        s_last_log_us = now;
        ESP_LOGI(TAG, "adc=%lumV raw=%lumV ema=%lumV pct=%u%%",
                 (unsigned long)adc_mv, (unsigned long)v_cur,
                 (unsigned long)vbat, (unsigned)battery_percent_from_mv(vbat));
    }

    /* 5V duvar adaptoru icin voltaj egilimi algilamasi (ETA6098 STAT pini yok) */
    if (vbat >= 4215u) {
        s_vbat_chg = true;
        s_drop_cnt = 0;
        s_base_mv = vbat;
        s_base_us = now;
    } else if (vbat >= 3200u) {
        if (s_base_mv == 0) {
            s_base_mv = vbat;
            s_base_us = now;
        } else if (now - s_base_us >= 15000000LL) {
            if (vbat >= s_base_mv + 20u) {
                s_vbat_chg = true;
                s_drop_cnt = 0;
                s_base_mv = vbat;
                s_base_us = now;
            } else if (vbat + 12u <= s_base_mv) {
                if (++s_drop_cnt >= 2) s_vbat_chg = false;
                s_base_mv = vbat;
                s_base_us = now;
            } else if (now - s_base_us >= 45000000LL) {
                s_vbat_chg = false;
                s_base_mv = vbat;
                s_base_us = now;
            }
        }
    }
    return vbat;
}

bool battery_usb_connected(void)
{
#ifdef USB_SERIAL_JTAG_FRAM_NUM_REG
    int64_t now = esp_timer_get_time();
    uint32_t fr = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG) & 0x7FFu;
    if (!s_fr_init) {
        s_last_fr = fr;
        s_last_fr_change_us = 0;
        s_fr_init = true;
        return false;
    }
    if (fr != s_last_fr) {
        s_last_fr = fr;
        s_last_fr_change_us = now;
    }
    return (s_last_fr_change_us > 0) && ((now - s_last_fr_change_us) < 1500000LL);
#else
    return false;
#endif
}

bool battery_is_charging(void)
{
    return battery_usb_connected() || s_vbat_chg;
}

uint8_t battery_percent_from_mv(uint32_t mv)
{
    static const struct { uint16_t mv; uint8_t pct; } t[] = {
        {3300,0},{3500,5},{3600,15},{3700,35},{3750,50},{3800,60},{3900,72},{4000,85},{4100,95},{4200,100}
    };
    if (mv <= t[0].mv) return 0;
    for (unsigned i = 1; i < sizeof t / sizeof t[0]; i++)
        if (mv <= t[i].mv)
            return t[i-1].pct + (uint8_t)((mv - t[i-1].mv) * (t[i].pct - t[i-1].pct) / (t[i].mv - t[i-1].mv));
    return 100;
}
