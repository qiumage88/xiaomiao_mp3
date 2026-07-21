#include "adc_sensors.h"

#include "xiaomiao_board.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

#include <math.h>

static const char *TAG = "adc_sensors";

/* Board divider (see schematic): sensor to VCC, 10k to GND on both channels. */
#define ADC_RAW_MAX          4095
#define R_FIXED_OHM          10000.0f
#define NTC_R0_OHM           10000.0f
#define NTC_BETA             3950.0f
#define NTC_T0_K             298.15f
#define ADC_SAMPLE_COUNT     8

/* Fine trim after beta conversion (room-temp calibration). */
#define TEMP_SCALE           1.0f
#define TEMP_OFFSET_C        0.0f

static adc_oneshot_unit_handle_t s_adc;
static bool s_inited;

static int read_raw_avg(adc_channel_t ch)
{
    if (!s_inited) {
        return 0;
    }

    int sum = 0;
    int n = 0;
    for (int i = 0; i < ADC_SAMPLE_COUNT; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_adc, ch, &raw) == ESP_OK) {
            sum += raw;
            n++;
        }
    }
    if (n == 0) {
        return 0;
    }
    return (sum + n / 2) / n;
}

static int clamp_raw(int raw)
{
    if (raw < 0) {
        return 0;
    }
    if (raw > ADC_RAW_MAX) {
        return ADC_RAW_MAX;
    }
    return raw;
}

void adc_sensors_init(void)
{
    if (s_inited) {
        return;
    }

    adc_oneshot_unit_init_cfg_t init_cfg = {
        .unit_id = ADC_UNIT_1,
    };
    if (adc_oneshot_new_unit(&init_cfg, &s_adc) != ESP_OK) {
        ESP_LOGW(TAG, "ADC init failed");
        return;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = ADC_ATTEN_DB_12,
    };
    adc_oneshot_config_channel(s_adc, ADC_CHANNEL_0, &chan_cfg);
    adc_oneshot_config_channel(s_adc, ADC_CHANNEL_3, &chan_cfg);
    s_inited = true;
    ESP_LOGI(TAG, "ADC sensors ready");
}

adc_sensor_reading_t adc_sensors_read(void)
{
    adc_sensor_reading_t r = {0};
    if (!s_inited) {
        return r;
    }

    int light_raw = clamp_raw(read_raw_avg(ADC_CHANNEL_0));
    int temp_raw = clamp_raw(read_raw_avg(ADC_CHANNEL_3));

    /* LDR on VCC side: brighter → higher ADC. Match board % = raw/4095. */
    r.light_pct = (light_raw * 100) / ADC_RAW_MAX;

    /* NTC on VCC, 10k to GND: R_ntc = R_fixed * (ADC_MAX - raw) / raw */
    float raw_f = (float)temp_raw;
    if (raw_f < 1.0f) {
        raw_f = 1.0f;
    } else if (raw_f > (float)(ADC_RAW_MAX - 1)) {
        raw_f = (float)(ADC_RAW_MAX - 1);
    }
    float r_ntc = R_FIXED_OHM * ((float)ADC_RAW_MAX - raw_f) / raw_f;
    float inv_t = (1.0f / NTC_T0_K) + (1.0f / NTC_BETA) * logf(r_ntc / NTC_R0_OHM);
    float temp_c = (1.0f / inv_t) - 273.15f;
    r.temp_c = temp_c * TEMP_SCALE + TEMP_OFFSET_C;
    r.valid = true;
    return r;
}
