#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_about_interface;

void about_page_build(void);
void about_page_on_key(uint32_t key);
