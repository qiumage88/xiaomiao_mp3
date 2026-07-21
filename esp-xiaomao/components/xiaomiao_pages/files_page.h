#pragma once

#include "page_manager.h"

void files_page_build(void);
void files_page_on_key(uint32_t key);

extern const page_interface_t page_files_interface;
