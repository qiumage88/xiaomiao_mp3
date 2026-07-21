#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "st7735.h"

#ifndef DISP_IDLE_TIMEOUT_MS
#define DISP_IDLE_TIMEOUT_MS 60000
#endif

void disp_idle_init(st7735_t *lcd);
void disp_idle_on_activity(void);
void disp_idle_set_inhibited(bool inhibited);
bool disp_idle_is_blanked(void);
/** Enable/disable automatic blank after idle timeout. */
void disp_idle_set_auto_blank(bool enabled);
bool disp_idle_get_auto_blank(void);
/** Idle timeout before blanking (milliseconds). */
void disp_idle_set_timeout_ms(uint32_t timeout_ms);
uint32_t disp_idle_get_timeout_ms(void);
/** Call periodically from UI loop; blank on timeout, wake handled via on_activity. */
void disp_idle_tick(void);
