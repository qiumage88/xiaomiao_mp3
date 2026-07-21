#pragma once

#include <stddef.h>
#include <stdbool.h>

#include "esp_err.h"

esp_err_t sd_card_init(void);
bool sd_card_is_mounted(void);
esp_err_t sd_card_list_root(void);
esp_err_t sd_card_find_wav(char *out_path, size_t out_len);
