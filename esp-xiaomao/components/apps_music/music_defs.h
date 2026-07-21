/**
 * @file music_defs.h
 * @brief MuseCube Apps_Music status / play-mode defines (ESP port).
 */
#ifndef APPS_MUSIC_DEFS_H
#define APPS_MUSIC_DEFS_H

#include <stdint.h>

/* Music_Status — matches MuseCube defines.h */
#define Music_None     0
#define Music_Init     1
#define Song_Prepare   2
#define Song_Playing   3
#define Song_End       4
#define Song_Next      5
#define Song_Previous  6
#define Song_File      7
#define Song_Error     8
#define Music_Exit     9

/* Play switch method */
#define Play_In_Order  0
#define Play_Randomly  1
#define Play_Repeatly  2

extern volatile uint8_t Music_Status;
extern volatile uint8_t Music_Suspend_Flag;
extern uint8_t          Music_Switch_Method;

/** Optional path for Song_File (set by UI, freed after consume). */
extern char *chosen_file_path;
void chosen_file_path_free(void);

#endif /* APPS_MUSIC_DEFS_H */
