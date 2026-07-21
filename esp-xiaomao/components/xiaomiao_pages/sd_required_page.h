#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "page_manager.h"

void sd_required_page_build(void);
void sd_required_page_on_key(uint32_t key);
void page_request_switch_sd(uint32_t page_id);
bool page_needs_sd_card(uint32_t page_id);

extern const page_interface_t page_sd_required_interface;
