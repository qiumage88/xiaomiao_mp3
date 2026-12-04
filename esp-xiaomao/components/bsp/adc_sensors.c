#include "adc_sensors.h"

#include "xiaomiao_board.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

static const char *TAG = "adc_sensors";

/*
 * Battery sense (GPIO39 / ADC1_CH3), same divider topology as the old NTC pad:
 *   VBAT — diode — 10k — ADC tap — 10k — GND
 *
 *   V_adc = (VBAT - Vf) / 2
 *   VBAT  = 2 * V_adc + Vf
 *
 * Board trim (multimeter):
 *   VBAT=4.00V, after-diode/tap-top=3.65V → Vf≈350mV
 *   Old linear 3300mV FS + Vf=300 showed ~3.58V (ADC under-read).
 *   BAT_ADC_VREF_MV scaled so that point reconstructs ~4.00V.
 */
#define ADC_RAW_MAX          4095
#define ADC_SAMPLE_COUNT     8
#define BAT_R_TOP_OHM        10000
#define BAT_R_BOT_OHM        10000
#define BAT_DIODE_VF_MV      350
#define BAT_ADC_VREF_MV      3672
#define BAT_MV_OFFSET        (-50) /* fine trim: UI was +50mV at 4.00V cell */

static adc_oneshot_unit_handle_t s_adc;
static bool s_inited;
static bool s_bat_logged;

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

static int clamp_pct(int pct)
{
    if (pct < 0) {
        return 0;
    }
    if (pct > 100) {
        return 100;
    }
    return pct;
}

/** Piecewise Li-ion curve (mV → %). */
static int bat_mv_to_pct(int mv)
{
    static const struct {
        int mv;
        int pct;
    } curve[] = {
        {3300, 0},
        {3450, 5},
        {3600, 20},
        {3700, 40},
        {3800, 60},
        {3900, 75},
        {4000, 88},
        {4100, 96},
        {4200, 100},
    };
    const int n = (int)(sizeof(curve) / sizeof(curve[0]));

    if (mv <= curve[0].mv) {
        return 0;
    }
    if (mv >= curve[n - 1].mv) {
        return 100;
    }

    for (int i = 1; i < n; i++) {
        if (mv <= curve[i].mv) {
            int dmv = curve[i].mv - curve[i - 1].mv;
            int dpct = curve[i].pct - curve[i - 1].pct;
            if (dmv <= 0) {
                return curve[i].pct;
            }
            return curve[i - 1].pct + (mv - curve[i - 1].mv) * dpct / dmv;
        }
    }
    return 100;
}

static int raw_to_adc_mv(int raw)
{
    return (raw * BAT_ADC_VREF_MV + ADC_RAW_MAX / 2) / ADC_RAW_MAX;
}

static int adc_mv_to_bat_mv(int adc_mv)
{
    /* Reconstruct VBAT through 1:1 divider + diode drop. */
    int after_diode = adc_mv * (BAT_R_TOP_OHM + BAT_R_BOT_OHM) / BAT_R_BOT_OHM;
    return after_diode + BAT_DIODE_VF_MV + BAT_MV_OFFSET;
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
    ESP_LOGI(TAG, "ADC sensors ready (light CH0, battery CH3)");
}

adc_sensor_reading_t adc_sensors_read(void)
{
    adc_sensor_reading_t r = {0};
    if (!s_inited) {
        return r;
    }

    int light_raw = clamp_raw(read_raw_avg(ADC_CHANNEL_0));
    int bat_raw = clamp_raw(read_raw_avg(ADC_CHANNEL_3));

    /* LDR on VCC side: brighter → higher ADC. Match board % = raw/4095. */
    r.light_pct = (light_raw * 100) / ADC_RAW_MAX;

    int adc_mv = raw_to_adc_mv(bat_raw);
    int bat_mv = adc_mv_to_bat_mv(adc_mv);
    if (bat_mv < 0) {
        bat_mv = 0;
    }

    r.bat_raw = bat_raw;
    r.bat_mv = bat_mv;
    r.bat_pct = clamp_pct(bat_mv_to_pct(bat_mv));
    r.valid = true;

    if (!s_bat_logged) {
        ESP_LOGI(TAG, "battery raw=%d adc=%dmV vbat=%dmV pct=%d (trim VF/OFFSET if off)",
                 bat_raw, adc_mv, bat_mv, r.bat_pct);
        s_bat_logged = true;
    }
    return r;
}
