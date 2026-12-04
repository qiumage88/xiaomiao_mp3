#pragma once

#include <stdbool.h>

/** Call once after keys/GPIO are configured. */
void board_sleep_init(void);

/**
 * While display is blanked: if !busy for BOARD_SLEEP_AFTER_BLANK_MS,
 * enter light sleep (GPIO key wake). Soft board_time keeps running.
 * @param blanked  display currently blanked
 * @param busy     true if audio/BT etc. should postpone sleep
 */
void board_sleep_tick(bool blanked, bool busy);
