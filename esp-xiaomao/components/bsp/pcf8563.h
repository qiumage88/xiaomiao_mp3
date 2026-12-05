/**
 * @file pcf8563.h
 * @brief NXP PCF8563T RTC (I2C 0x51) on the board I2C bus.
 */
#pragma once

#include "esp_err.h"

#include <stdbool.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Probe and configure chip. Safe if module missing (returns error). */
esp_err_t pcf8563_init(void);

/** True after successful init + ACK. */
bool pcf8563_is_present(void);

/**
 * Read calendar into local broken-down time (year = 2000 + YY).
 * Fails if VL (voltage-low / integrity) bit is set.
 */
esp_err_t pcf8563_get_time(struct tm *out);

/** Write calendar (uses tm_year as years since 1900; stores YY = year % 100). */
esp_err_t pcf8563_set_time(const struct tm *in);

#ifdef __cplusplus
}
#endif
