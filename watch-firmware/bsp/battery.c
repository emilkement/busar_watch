#include "battery.h"
#include "board_config.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_ch;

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
}

uint32_t battery_read_mv(void)
{
    int sum = 0;
    for (int i = 0; i < 8; i++) {
        int raw = 0, mv = 0;
        adc_oneshot_read(s_adc, s_ch, &raw);
        if (s_cali) adc_cali_raw_to_voltage(s_cali, raw, &mv); else mv = raw * 3100 / 4095;
        sum += mv;
    }
    return (uint32_t)(sum / 8) * BOARD_BAT_DIV_NUM / BOARD_BAT_DIV_DEN;
}

uint8_t battery_percent_from_mv(uint32_t mv)
{
    static const struct { uint16_t mv; uint8_t pct; } t[] = {
        {3300,0},{3500,5},{3600,15},{3700,35},{3750,50},{3800,60},{3900,72},{4000,85},{4100,95},{4200,100} };
    if (mv <= t[0].mv) return 0;
    for (unsigned i = 1; i < sizeof t / sizeof t[0]; i++)
        if (mv <= t[i].mv)
            return t[i-1].pct + (uint8_t)((mv - t[i-1].mv) * (t[i].pct - t[i-1].pct) / (t[i].mv - t[i-1].mv));
    return 100;
}
