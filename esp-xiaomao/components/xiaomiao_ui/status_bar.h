#pragma once

#include "lvgl.h"

/** Status bar height (no divider line under the bar). */
#define STATUS_BAR_H         18
#define STATUS_BAR_ICON_SIZE  16

typedef enum {
    STATUS_BAR_MUSIC_OFF = 0,
    STATUS_BAR_MUSIC_PLAYING,
    STATUS_BAR_MUSIC_PAUSED,
} status_bar_music_state_t;

typedef enum {
    STATUS_BAR_BT_OFF = 0,
    STATUS_BAR_BT_ON,
    STATUS_BAR_BT_CONNECTED,
} status_bar_bt_state_t;

typedef enum {
    STATUS_BAR_LOCK_OFF = 0,   /**< Auto-lock disabled — hide icon. */
    STATUS_BAR_LOCK_OPEN,      /**< Auto-lock on, keys unlocked. */
    STATUS_BAR_LOCK_CLOSED,    /**< Keys locked. */
} status_bar_lock_state_t;

typedef enum {
    STATUS_BAR_BATTERY_HIDDEN = 0,
    STATUS_BAR_BATTERY_FULL,
    STATUS_BAR_BATTERY_MID,
    STATUS_BAR_BATTERY_LOW,
    STATUS_BAR_BATTERY_CHARGE,
} status_bar_battery_state_t;

void status_bar_create(lv_obj_t *parent, const lv_font_t *font);
void status_bar_destroy(void);
void status_bar_apply_theme(void);
void status_bar_set_music_state(status_bar_music_state_t state);
void status_bar_set_bluetooth_state(status_bar_bt_state_t state);
void status_bar_set_lock_state(status_bar_lock_state_t state);
/** Volume level 1..8 shown left of battery; pass 0 to hide. */
void status_bar_set_volume_level(int level);
/** Battery icon at far right; HIDDEN until first valid ADC sample. */
void status_bar_set_battery_state(status_bar_battery_state_t state);
/** Convenience: map 0..100% → icon state (no charge detect). */
void status_bar_set_battery_percent(int pct);
