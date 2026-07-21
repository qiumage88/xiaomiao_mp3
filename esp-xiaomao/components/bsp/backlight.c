#include "backlight.h"

#include "driver/ledc.h"
#include "esp_log.h"
#include "xiaomiao_board.h"

static const char *TAG = "backlight";

#define BL_LEDC_MODE      LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER     LEDC_TIMER_0
#define BL_LEDC_CHANNEL   LEDC_CHANNEL_0
#define BL_LEDC_DUTY_RES  LEDC_TIMER_10_BIT
#define BL_LEDC_FREQ_HZ   5000
#define BL_DUTY_MAX       ((1 << 10) - 1)

static bool s_inited;
static bool s_output_on = true; /* false while idle-blanked */
static uint8_t s_brightness = 80;

static uint32_t percent_to_duty(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    return ((uint32_t)percent * BL_DUTY_MAX) / 100u;
}

void backlight_init(void)
{
    if (s_inited) {
        return;
    }

    ledc_timer_config_t timer = {
        .speed_mode = BL_LEDC_MODE,
        .duty_resolution = BL_LEDC_DUTY_RES,
        .timer_num = BL_LEDC_TIMER,
        .freq_hz = BL_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t ch = {
        .gpio_num = XIAOMIAO_PIN_TFT_BL,
        .speed_mode = BL_LEDC_MODE,
        .channel = BL_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));

    s_inited = true;
    backlight_apply();
    ESP_LOGI(TAG, "BL GPIO%d PWM ready", XIAOMIAO_PIN_TFT_BL);
}

void backlight_set_enabled(bool on)
{
    s_output_on = on;
    backlight_apply();
}

bool backlight_is_enabled(void)
{
    return s_output_on;
}

void backlight_set_brightness(uint8_t percent)
{
    if (percent < 1) {
        percent = 1;
    }
    if (percent > 100) {
        percent = 100;
    }
    s_brightness = percent;
    backlight_apply();
}

uint8_t backlight_get_brightness(void)
{
    return s_brightness;
}

void backlight_apply(void)
{
    if (!s_inited) {
        return;
    }
    uint32_t duty = s_output_on ? percent_to_duty(s_brightness) : 0;
    ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty);
    ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
}
