#pragma once

#include "driver/spi_master.h"
#include "driver/sdspi_host.h"
#include "xiaomiao_board.h"

esp_err_t board_spi_bus_init(void);
esp_err_t board_spi_init_tft(void);
void board_spi_prepare_sd(void);
void board_spi_lock(void);
void board_spi_unlock(void);
spi_device_handle_t board_spi_get_tft(void);
