#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_menu_interface;

void menu_page_build(void);
void menu_page_on_key(uint32_t key);
