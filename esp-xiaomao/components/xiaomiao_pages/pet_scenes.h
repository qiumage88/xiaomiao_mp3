/**
 * @file pet_scenes.h
 * @brief Full-screen (160x128) pet life scenes.
 */
#pragma once

#include "lvgl.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PET_SCENE_HOME = 0,
    PET_SCENE_SLEEP,
    PET_SCENE_SCHOOL,
    PET_SCENE_SHOP,
    PET_SCENE_PARK,
    PET_SCENE_FARM,
    PET_SCENE_RIVER,
    PET_SCENE_COUNT
} pet_scene_id_t;

/** Allocate scene buffer (SPIRAM preferred). */
bool pet_scenes_init(void);
void pet_scenes_deinit(void);

/** Create bottom-layer image on screen; returns the image obj. */
lv_obj_t *pet_scenes_attach(lv_obj_t *scr);

/** Redraw scene when id changes, or every few frames for motion. */
void pet_scenes_show(pet_scene_id_t id, int frame);

pet_scene_id_t pet_scenes_current(void);

/**
 * Interactive farm map (Stardew / QQ-Farm style).
 * plot_stage: 0 empty, 1..6 growth (6 = ripe)
 * plot_seed: PET_IT_SEED_* (0 if empty)
 * pen_animal: 0 none, 1 chicken, 2 cow
 * sel: 0..14 plots (3x5), 15..16 pens; -1 no cursor
 */
#define PET_FARM_VIEW_PLOTS  15
#define PET_FARM_VIEW_COLS   5
#define PET_FARM_VIEW_ROWS   3

typedef struct {
    uint8_t plot_stage[PET_FARM_VIEW_PLOTS];
    uint8_t plot_seed[PET_FARM_VIEW_PLOTS];
    uint8_t plot_watered[PET_FARM_VIEW_PLOTS];
    uint8_t pen_animal[2];
    uint8_t pen_ready[2];
    int8_t sel;
    int32_t money;    /* shown in top-left coin bar */
    uint8_t day;      /* day badge 1..255 */
    uint8_t ranch;    /* 0 = farm crops, 1 = ranch animals */
} pet_farm_view_t;

/** Always redraws full farm HUD (ignores scene frame cache). */
void pet_scenes_show_farm_view(const pet_farm_view_t *view, int frame);

/** Optional world tint: hour 0..23, rain 0/1. Applied after scene draw. */
void pet_scenes_set_ambiance(int hour, bool rain);

#ifdef __cplusplus
}
#endif
