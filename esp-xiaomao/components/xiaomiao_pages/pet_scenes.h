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
    uint8_t plot_pct[PET_FARM_VIEW_PLOTS]; /* 0..100 growth progress bar */
    uint8_t pen_animal[2];
    uint8_t pen_ready[2];
    uint8_t pen_pct[2];        /* 0..100 produce progress bar */
    int8_t sel;
    int32_t money;             /* shown in top-left coin bar */
    uint8_t day;               /* day of month 1..31 */
    uint8_t ranch;             /* 0 = field crops, 1 = ranch animals */
    uint8_t hour;              /* local hour 0..23 (top-right clock) */
    uint8_t minute;            /* local minute 0..59 */
    uint8_t rain;              /* 1 while the afternoon shower is active */
    uint8_t ready_count;       /* ripe plots + ready pens, top badge */
    int8_t pending_pen;        /* -1 none, 0/1 = pen waiting for a bought animal */
} pet_farm_view_t;

/** Always redraws full farm HUD (ignores scene frame cache). */
void pet_scenes_show_farm_view(const pet_farm_view_t *view, int frame);

/* Fishing mini-game phases (pet_fish_view_t::phase). */
#define PET_FISH_WAIT    0  /* bobber floating, waiting for a bite */
#define PET_FISH_BITE    1  /* bite window: press B to hook */
#define PET_FISH_REEL    2  /* Stardew-style vertical bar minigame */
#define PET_FISH_CAUGHT  3  /* fish jumps out of the pond */
#define PET_FISH_ESCAPED 4  /* fish got away */

/* Geometry of the reel track, in screen pixels (below the 22px care HUD). */
#define PET_FISH_TRACK_X  133
#define PET_FISH_TRACK_Y  26
#define PET_FISH_TRACK_W  18
#define PET_FISH_TRACK_H  60

typedef struct {
    uint8_t phase;     /* PET_FISH_* */
    uint8_t bar_y;     /* top of the green bar inside the track */
    uint8_t zone_h;    /* green bar height (px) */
    uint8_t fish_y;    /* top of the fish icon inside the track */
    uint8_t progress;  /* 0..100, fills from the middle of the side gauge */
    uint8_t fish_icon; /* pet_sv_id_t shown when caught */
} pet_fish_view_t;

/** Pond + fishing UI. Always repaints (called every animation tick). */
void pet_scenes_show_fish_view(const pet_fish_view_t *view, int frame);

/** Screen position of the bobber (the fishing line on the pet canvas ends here). */
#define PET_FISH_BOB_X  110
#define PET_FISH_BOB_Y  52
/* Pet canvas origin while fishing (angler stands on the jetty). */
#define PET_FISH_CANVAS_Y  20

/** Optional world tint: hour 0..23, rain 0/1. Applied after scene draw. */
void pet_scenes_set_ambiance(int hour, bool rain);

#ifdef __cplusplus
}
#endif
