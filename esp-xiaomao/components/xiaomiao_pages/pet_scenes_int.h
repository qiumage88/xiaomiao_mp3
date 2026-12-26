/**
 * @file pet_scenes_int.h
 * @brief Internal glue between the base scene renderer and the tile-based
 *        farm / ranch / pond renderer (pet_scenes_farm.c).
 */
#pragma once

#include "lvgl.h"

#include "pet_scenes.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 160x128 RGB565 back buffer (may be NULL before pet_scenes_init). */
lv_color_t *pet_scenes_buf(void);

/** Force the next pet_scenes_show() to repaint and refresh the image object. */
void pet_scenes_invalidate(void);

/** Mark `id` as the scene currently in the buffer (used by view renderers). */
void pet_scenes_set_current(pet_scene_id_t id);

/** Night / dusk tint + rain overlay on the back buffer. */
void pet_scenes_apply_ambiance(int frame);

/** Menu-preview farm scene with demo data (PET_SCENE_FARM). */
void pet_scenes_farm_demo(int frame);

/** Calm pond without any fishing UI (PET_SCENE_RIVER, spot picker). */
void pet_scenes_fish_idle(int frame);

#ifdef __cplusplus
}
#endif
