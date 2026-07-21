#pragma once

#include "page_manager.h"

void ebook_page_build(void);
void ebook_page_on_key(uint32_t key);

extern const page_interface_t page_ebook_interface;
