#pragma once

#include "page_manager.h"
#include "lvgl.h"
#include <stdint.h>

extern const page_interface_t page_list_interface;

void list_page_build(const lv_font_t *font);
void list_page_enter(void);
void list_page_update(void);
void list_page_exit(void);
void list_page_sync(void);
void list_page_on_key(uint32_t key);

void list_page_refresh(uint32_t selected_id, uint32_t list_top);
uint32_t list_page_scroll_to(uint32_t track_id, uint32_t list_top);
