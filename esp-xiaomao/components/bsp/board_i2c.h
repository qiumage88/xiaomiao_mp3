/**
 * @file board_i2c.h
 * @brief Shared I2C master bus (SCL/SDA on board header).
 */
#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Init I2C0 on XIAOMIAO_PIN_I2C_* (idempotent). */
esp_err_t board_i2c_init(void);

/** Bus handle after successful init, else NULL. */
i2c_master_bus_handle_t board_i2c_bus(void);

/**
 * Add a 7-bit device on the shared bus.
 * @param addr_7bit  e.g. 0x51 for PCF8563
 * @param out        device handle
 */
esp_err_t board_i2c_add_device(uint8_t addr_7bit, i2c_master_dev_handle_t *out);

#ifdef __cplusplus
}
#endif
