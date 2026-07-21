#pragma once

#include <stdbool.h>
#include <time.h>

void board_time_init(void);
bool board_time_get_local(struct tm *out);
void board_time_set_local(const struct tm *in);
void board_time_set_tz_offset_min(int minutes);
void board_time_adjust_minutes(int delta);
void board_time_adjust_hours(int delta);
