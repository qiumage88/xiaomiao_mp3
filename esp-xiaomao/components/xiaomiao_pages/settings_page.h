#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_settings_interface;

void settings_page_build(void);
void settings_page_on_key(uint32_t key);
