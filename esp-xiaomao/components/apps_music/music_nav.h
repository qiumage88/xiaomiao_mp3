/**
 * @file music_nav.h
 * @brief Shared Song_End / Next / Prev / File navigation after a format player exits.
 */
#ifndef APPS_MUSIC_NAV_H
#define APPS_MUSIC_NAV_H

#include <stdint.h>

/** Call from format player cleanup branch (when status != Prepare/Playing). */
void music_nav_after_song(void);

/** Notify UI that a track finished naturally (Song_End path). */
void music_mark_track_finished(void);

#endif
