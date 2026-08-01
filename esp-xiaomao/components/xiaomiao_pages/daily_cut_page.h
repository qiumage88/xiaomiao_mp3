#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_daily_cut_interface;

void daily_cut_page_build(void);
void daily_cut_page_on_key(uint32_t key);
