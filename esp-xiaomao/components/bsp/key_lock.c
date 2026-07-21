/**
 * @file key_lock.c
 * @brief Auto key-lock after idle; tip 2s on lock/wrong key; long-press A unlocks.
 */
#include "key_lock.h"

#include "app_i18n.h"
#include "disp_idle.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "xiaomiao_board.h"

static const char *TAG = "key_lock";

#define KEY_LOCK_HOLD_MS   1500
#define KEY_LOCK_TIP_MS    2000
#define KEY_LOCK_OVERLAY_W 148
#define KEY_LOCK_OVERLAY_H 52

static bool s_locked;
static uint16_t s_timeout_sec;
static int64_t s_last_activity_us;
static int64_t s_a_down_us;
static int64_t s_tip_until_us;
static lv_obj_t *s_overlay;
static lv_obj_t *s_overlay_title;
static lv_obj_t *s_overlay_hint;

static const lv_font_t *lock_font(void)
{
#if LV_FONT_SIMSUN_12_CJK
    return &lv_font_simsun_12_cjk;
#else
    return &lv_font_montserrat_12;
#endif
}

static void overlay_ensure(void)
{
    const lv_font_t *font = lock_font();

    if (s_overlay) {
        return;
    }

    s_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_overlay, KEY_LOCK_OVERLAY_W, KEY_LOCK_OVERLAY_H);
    lv_obj_center(s_overlay);
    lv_obj_set_style_bg_color(s_overlay, lv_color_hex(0x1a1a22), 0);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_overlay, lv_color_hex(0x4fc3f7), 0);
    lv_obj_set_style_border_width(s_overlay, 2, 0);
    lv_obj_set_style_radius(s_overlay, 4, 0);
    lv_obj_set_style_pad_all(s_overlay, 6, 0);
    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);

    s_overlay_title = lv_label_create(s_overlay);
    lv_obj_set_style_text_font(s_overlay_title, font, 0);
    lv_obj_set_style_text_color(s_overlay_title, lv_color_hex(0x4fc3f7), 0);
    lv_obj_align(s_overlay_title, LV_ALIGN_TOP_MID, 0, 0);

    s_overlay_hint = lv_label_create(s_overlay);
    lv_obj_set_style_text_font(s_overlay_hint, font, 0);
    lv_obj_set_style_text_color(s_overlay_hint, lv_color_hex(0xe8e8e8), 0);
    lv_obj_set_width(s_overlay_hint, KEY_LOCK_OVERLAY_W - 12);
    lv_label_set_long_mode(s_overlay_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_overlay_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_overlay_hint, LV_ALIGN_BOTTOM_MID, 0, 0);
}

static void tip_show(void)
{
    overlay_ensure();
    lv_label_set_text(s_overlay_title, i18n_set_key_lock());
    lv_label_set_text(s_overlay_hint, i18n_key_lock_hint());
    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_overlay);
    s_tip_until_us = esp_timer_get_time() + ((int64_t)KEY_LOCK_TIP_MS * 1000);
}

static void tip_hide(void)
{
    s_tip_until_us = 0;
    if (s_overlay) {
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void enter_lock(void)
{
    if (s_locked) {
        return;
    }
    s_locked = true;
    s_a_down_us = 0;
    tip_show();
    disp_idle_on_activity();
    ESP_LOGI(TAG, "auto-locked (timeout=%us)", (unsigned)s_timeout_sec);
}

static void leave_lock(void)
{
    s_locked = false;
    s_a_down_us = 0;
    s_last_activity_us = esp_timer_get_time();
    tip_hide();
    disp_idle_on_activity();
    ESP_LOGI(TAG, "unlocked by long-press A");
}

void key_lock_set_timeout_sec(uint16_t sec)
{
    s_timeout_sec = sec;
    s_last_activity_us = esp_timer_get_time();
    if (sec == 0 && s_locked) {
        leave_lock();
    }
    ESP_LOGI(TAG, "auto-lock timeout -> %us", (unsigned)sec);
}

uint16_t key_lock_get_timeout_sec(void)
{
    return s_timeout_sec;
}

void key_lock_on_activity(void)
{
    if (!s_locked) {
        s_last_activity_us = esp_timer_get_time();
    }
}

void key_lock_on_locked_key(void)
{
    if (!s_locked) {
        return;
    }
    /* Wrong / short press: re-show unlock tip for 2s. */
    tip_show();
}

bool key_lock_is_locked(void)
{
    return s_locked;
}

bool key_lock_tick(void)
{
    const int64_t now = esp_timer_get_time();

    if (s_locked) {
        if (s_tip_until_us != 0 && now >= s_tip_until_us) {
            tip_hide();
        }

        const bool a_down = (gpio_get_level(XIAOMIAO_PIN_KEY_A) == 0);
        if (!a_down) {
            s_a_down_us = 0;
            return false;
        }
        if (s_a_down_us == 0) {
            s_a_down_us = now;
            return false;
        }
        if ((now - s_a_down_us) < ((int64_t)KEY_LOCK_HOLD_MS * 1000)) {
            return false;
        }
        leave_lock();
        return true;
    }

    if (s_timeout_sec == 0) {
        return false;
    }
    if (s_last_activity_us == 0) {
        s_last_activity_us = now;
        return false;
    }
    if ((now - s_last_activity_us) >= ((int64_t)s_timeout_sec * 1000000LL)) {
        enter_lock();
    }
    return false;
}
