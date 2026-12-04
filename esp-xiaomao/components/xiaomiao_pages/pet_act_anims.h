#pragma once

#include <stdint.h>

#define PET_ACT_ANIM_COUNT  15
#define PET_ACT_ANIM_FRAMES 12
#define PET_ACT_FRAME_W     56
#define PET_ACT_FRAME_H     56
#define PET_ACT_HOLD_TICKS  2

typedef struct {
    const uint8_t *frames[PET_ACT_ANIM_FRAMES]; /* RGB565 LE, chroma-keyed */
} pet_act_anim_t;

extern const pet_act_anim_t pet_act_anims[PET_ACT_ANIM_COUNT];
