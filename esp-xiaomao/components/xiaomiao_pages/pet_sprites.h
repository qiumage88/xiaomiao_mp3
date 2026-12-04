#pragma once

#include <stdint.h>

#define PET_SPRITE_W  56
#define PET_SPRITE_H  56

typedef enum {
    PET_SPR_IDLE,
    PET_SPR_BLINK,
    PET_SPR_PLAY,
    PET_SPR_FEED,
    PET_SPR_CLEAN,
    PET_SPR_SAD,
    PET_SPR_COUNT
} pet_sprite_id_t;

typedef struct {
    const uint8_t *rgb;   /* RGB565 LE, W*H*2 */
    const uint8_t *alpha; /* 1bit MSB-first packed */
} pet_sprite_t;

extern const pet_sprite_t pet_sprites[PET_SPR_COUNT];
