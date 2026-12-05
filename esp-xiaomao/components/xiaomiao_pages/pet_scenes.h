/**
 * @file pet_scenes.h
 * @brief Full-screen (160x128) pet life scenes.
 */
#pragma once

#include "lvgl.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PET_SCENE_HOME = 0,
    PET_SCENE_SLEEP,
    PET_SCENE_SCHOOL,
    PET_SCENE_SHOP,
    PET_SCENE_PARK,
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

#ifdef __cplusplus
}
#endif
