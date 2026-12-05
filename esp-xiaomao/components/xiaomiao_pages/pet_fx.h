/**
 * @file pet_fx.h
 * @brief Stardew-style buff icons + emote bubbles for the pet page.
 */
#pragma once

#include "lvgl.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_FX_CELL        16
#define PET_BUFF_COLS      12
#define PET_BUFF_ROWS      2
#define PET_BUFF_COUNT     (PET_BUFF_COLS * PET_BUFF_ROWS)
#define PET_EMOTE_FRAMES   4
#define PET_EMOTE_COUNT    16

typedef enum {
    PET_BUFF_FARM = 0,
    PET_BUFF_FISH,
    PET_BUFF_MINE,
    PET_BUFF_DIG,
    PET_BUFF_COFFEE,
    PET_BUFF_TREE,
    PET_BUFF_LIGHT,
    PET_BUFF_UNSTONE,
    PET_BUFF_MAGNET,
    PET_BUFF_SPEED,
    PET_BUFF_SHIELD,
    PET_BUFF_ATTACK,
    PET_BUFF_MONSTER,
    PET_BUFF_DARK,
    PET_BUFF_EYE,
    PET_BUFF_BURROW,
    PET_BUFF_LEVELUP,
    PET_BUFF_BUBBLE,
    PET_BUFF_SHADOW,
    PET_BUFF_WATER,
    PET_BUFF_SWORDS,
    PET_BUFF_GLOW,
    PET_BUFF_STINK,
    PET_BUFF_STINK2,
} pet_buff_id_t;

typedef enum {
    PET_EMOTE_SWEAT = 0,
    PET_EMOTE_QUESTION,
    PET_EMOTE_ANGRY,
    PET_EMOTE_BANG,
    PET_EMOTE_HEART,
    PET_EMOTE_SLEEP,
    PET_EMOTE_TEAR,
    PET_EMOTE_SMILE,
    PET_EMOTE_NO,
    PET_EMOTE_DOTS,
    PET_EMOTE_HOOK,
    PET_EMOTE_COIN,
    PET_EMOTE_GAME,
    PET_EMOTE_MUSIC,
    PET_EMOTE_BLUSH,
} pet_emote_id_t;

#define PET_EMOTE_NONE  0xFFu

extern const uint8_t pet_fx_buffs[];
extern const int pet_fx_buffs_w;
extern const int pet_fx_buffs_h;
extern const uint8_t pet_fx_emotes[];
extern const int pet_fx_emotes_w;
extern const int pet_fx_emotes_h;

/** Blit one 16x16 buff into RGB565 canvas buffer (chroma skipped). */
void pet_fx_blit_buff(lv_color_t *buf, int bw, int bh, int dx, int dy, pet_buff_id_t id);

/** Blit emote bubble frame (0..3) into canvas buffer. */
void pet_fx_blit_emote(lv_color_t *buf, int bw, int bh, int dx, int dy,
                       pet_emote_id_t id, int frame);

#ifdef __cplusplus
}
#endif
