#pragma once

#include "page_manager.h"
#include <stdint.h>

extern const page_interface_t page_sensors_interface;

void sensors_page_build(void);
void sensors_page_on_key(uint32_t key);
