#pragma once

#include "page_manager.h"

#include <stdint.h>

extern const page_interface_t page_vocab_interface;

void vocab_page_build(void);
void vocab_page_on_key(uint32_t key);
