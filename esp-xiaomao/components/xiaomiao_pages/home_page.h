#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_home_interface;

void home_page_build(void);
void home_page_on_key(uint32_t key);
