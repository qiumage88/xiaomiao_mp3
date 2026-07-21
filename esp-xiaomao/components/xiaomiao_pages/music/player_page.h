#pragma once

#include "page_manager.h"
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

extern const page_interface_t page_player_interface;

void player_page_build(const lv_font_t *font);
void player_page_enter(void);
void player_page_update(void);
void player_page_exit(void);
void player_page_sync(void);
void player_page_on_key(uint32_t key);
/** Free LRC heap while music may keep playing (ebook / file browser). */
void player_page_release_lrc(void);

void player_page_set_title(const char *title);
void player_page_set_track_index(uint32_t one_based, uint32_t total);
void player_page_set_time(uint32_t cur_sec, uint32_t total_sec);
void player_page_set_playing(bool playing);
void player_page_set_volume(int pct);
