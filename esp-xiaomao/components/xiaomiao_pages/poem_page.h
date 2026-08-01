#pragma once

#include "page_manager.h"

#include <stdint.h>

extern const page_interface_t page_poem_interface;

void poem_page_build(void);
void poem_page_on_key(uint32_t key);
