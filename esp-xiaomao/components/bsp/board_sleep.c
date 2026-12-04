#include "board_sleep.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "xiaomiao_board.h"

#include <stddef.h>

static const char *TAG = "board_sleep";

/** Extra idle after 息屏 before light sleep (ms). */
#ifndef BOARD_SLEEP_AFTER_BLANK_MS
#define BOARD_SLEEP_AFTER_BLANK_MS 60000
#endif

static const gpio_num_t s_wake_pins[] = {
    XIAOMIAO_PIN_KEY_UP,
    XIAOMIAO_PIN_KEY_DOWN,
    XIAOMIAO_PIN_KEY_LEFT,
    XIAOMIAO_PIN_KEY_RIGHT,
    XIAOMIAO_PIN_KEY_A,
    XIAOMIAO_PIN_KEY_B,
};

static bool s_inited;
static bool s_was_blank;
static int64_t s_eligible_since_us;

static bool any_key_down(void)
{
    for (size_t i = 0; i < sizeof(s_wake_pins) / sizeof(s_wake_pins[0]); i++) {
        if (gpio_get_level(s_wake_pins[i]) == 0) {
            return true;
        }
    }
    return false;
}

static void gpio_wake_enable(void)
{
    for (size_t i = 0; i < sizeof(s_wake_pins) / sizeof(s_wake_pins[0]); i++) {
        gpio_wakeup_enable(s_wake_pins[i], GPIO_INTR_LOW_LEVEL);
    }
    esp_sleep_enable_gpio_wakeup();
}

static void gpio_wake_disable(void)
{
    for (size_t i = 0; i < sizeof(s_wake_pins) / sizeof(s_wake_pins[0]); i++) {
        gpio_wakeup_disable(s_wake_pins[i]);
    }
}

static void enter_light_sleep(void)
{
    /* Keep RTC peripherals powered so GPIO wakeup works. */
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);

    gpio_wake_enable();
    ESP_LOGI(TAG, "light sleep (key wake)");
    esp_err_t err = esp_light_sleep_start();
    gpio_wake_disable();

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "light sleep failed: %s", esp_err_to_name(err));
        return;
    }

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ESP_LOGI(TAG, "woke cause=%d", (int)cause);
}

void board_sleep_init(void)
{
    s_inited = true;
    s_was_blank = false;
    s_eligible_since_us = 0;
    ESP_LOGI(TAG, "idle sleep after blank+%u ms", (unsigned)BOARD_SLEEP_AFTER_BLANK_MS);
}

void board_sleep_tick(bool blanked, bool busy)
{
    if (!s_inited) {
        return;
    }

    if (!blanked) {
        s_was_blank = false;
        s_eligible_since_us = 0;
        return;
    }

    if (!s_was_blank) {
        s_was_blank = true;
        s_eligible_since_us = 0;
    }

    if (busy || any_key_down()) {
        /* Playing / BT / key held — keep postponing. */
        s_eligible_since_us = 0;
        return;
    }

    int64_t now = esp_timer_get_time();
    if (s_eligible_since_us == 0) {
        s_eligible_since_us = now;
        return;
    }

    if (now - s_eligible_since_us < (int64_t)BOARD_SLEEP_AFTER_BLANK_MS * 1000LL) {
        return;
    }

    enter_light_sleep();

    /* After wake: require another full blank+idle window before re-sleep. */
    s_eligible_since_us = 0;
}
