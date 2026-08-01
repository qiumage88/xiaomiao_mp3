#pragma once

#include "page_manager.h"

#include <stdint.h>

extern const page_interface_t page_idiom_interface;

void idiom_page_build(void);
void idiom_page_on_key(uint32_t key);
