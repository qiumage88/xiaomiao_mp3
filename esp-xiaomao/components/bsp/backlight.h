#pragma once

#include <stdbool.h>
#include <stdint.h>

/** TFT backlight on GPIO14 (LEDC PWM). */
void backlight_init(void);
void backlight_set_enabled(bool on);
bool backlight_is_enabled(void);
/** Brightness 1..100 (percent). Applied immediately if backlight is on. */
void backlight_set_brightness(uint8_t percent);
uint8_t backlight_get_brightness(void);
/** Re-apply current on/off + brightness to hardware. */
void backlight_apply(void);
