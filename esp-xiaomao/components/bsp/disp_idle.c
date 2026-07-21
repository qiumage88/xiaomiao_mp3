#include "disp_idle.h"

#include "backlight.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "key_lock.h"
#include "lv_port_disp.h"
#include "lvgl.h"

static const char *TAG = "disp_idle";

/** Faster blank while keys are locked (pocket / lock mode). */
#define DISP_IDLE_LOCK_TIMEOUT_MS 10000

static st7735_t *s_lcd;
static int64_t s_last_activity_us;
static bool s_blanked;
static bool s_inhibited;
static bool s_auto_blank = true;
static uint32_t s_timeout_ms = DISP_IDLE_TIMEOUT_MS;

void disp_idle_init(st7735_t *lcd)
{
    s_lcd = lcd;
    s_blanked = false;
    s_inhibited = false;
    s_last_activity_us = esp_timer_get_time();
}

void disp_idle_set_auto_blank(bool enabled)
{
    s_auto_blank = enabled;
    if (!enabled && s_blanked) {
        disp_idle_on_activity();
    }
    s_last_activity_us = esp_timer_get_time();
}

bool disp_idle_get_auto_blank(void)
{
    return s_auto_blank;
}

void disp_idle_set_timeout_ms(uint32_t timeout_ms)
{
    if (timeout_ms < 5000) {
        timeout_ms = 5000;
    }
    if (timeout_ms > 600000) {
        timeout_ms = 600000;
    }
    s_timeout_ms = timeout_ms;
    s_last_activity_us = esp_timer_get_time();
}

uint32_t disp_idle_get_timeout_ms(void)
{
    return s_timeout_ms;
}

void disp_idle_on_activity(void)
{
    s_last_activity_us = esp_timer_get_time();

    if (!s_blanked || !s_lcd) {
        return;
    }

    st7735_wake(s_lcd);
    lv_port_disp_set_active(true);
    backlight_set_enabled(true);
    s_blanked = false;

    lv_obj_t *scr = lv_scr_act();
    if (scr) {
        lv_obj_invalidate(scr);
    }
    lv_refr_now(lv_disp_get_default());
    ESP_LOGI(TAG, "display woke");
}

void disp_idle_set_inhibited(bool inhibited)
{
    s_inhibited = inhibited;
    if (inhibited && s_blanked) {
        /* Someone else owns the panel; clear our blank flag only. */
        s_blanked = false;
    }
    if (inhibited) {
        s_last_activity_us = esp_timer_get_time();
    }
}

bool disp_idle_is_blanked(void)
{
    return s_blanked;
}

void disp_idle_tick(void)
{
    if (!s_lcd || s_blanked || s_inhibited) {
        return;
    }

    const bool locked = key_lock_is_locked();
    if (!s_auto_blank && !locked) {
        return;
    }

    uint32_t timeout_ms = s_timeout_ms;
    if (locked) {
        timeout_ms = DISP_IDLE_LOCK_TIMEOUT_MS;
    }

    int64_t idle_us = esp_timer_get_time() - s_last_activity_us;
    if (idle_us < (int64_t)timeout_ms * 1000) {
        return;
    }

    lv_port_disp_set_active(false);
    backlight_set_enabled(false);
    st7735_sleep(s_lcd);
    s_blanked = true;
    ESP_LOGI(TAG, "display blanked after %lu ms idle%s",
             (unsigned long)timeout_ms, locked ? " (key lock)" : "");
}
