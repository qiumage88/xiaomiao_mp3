#pragma once

#include "page_manager.h"

void midi_page_build(void);
void midi_page_on_key(uint32_t key);

extern const page_interface_t page_midi_interface;
