/**
 * @file pet_life.h
 * @brief Pet economy: fish, warehouse, farm, shop, cooking.
 */
#pragma once

#include "app_prefs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_WH_SLOTS       APP_PET_WH_SLOTS
#define PET_FARM_PLOTS     APP_PET_FARM_PLOTS
#define PET_FARM_PENS      APP_PET_FARM_PENS
#define PET_RIVER_COUNT    4
#define PET_RECIPE_MAX     12
#define PET_SHOP_MAX       20
#define PET_CROP_STAGE_MAX  6

/** Set to 1 to use a fast 5-minute grow cycle while field-testing. */
#ifndef PET_FARM_TEST_FAST
#define PET_FARM_TEST_FAST  0
#endif

typedef app_pet_wh_slot_t pet_wh_slot_t;
typedef app_pet_plot_t    pet_plot_t;
typedef app_pet_pen_t     pet_pen_t;

/* Item ids (0 = empty). */
typedef enum {
    PET_IT_NONE = 0,
    PET_IT_FISH_CARP = 1,
    PET_IT_FISH_BREAM,
    PET_IT_FISH_CATFISH,
    PET_IT_FISH_TROUT,
    PET_IT_FISH_SALMON,
    PET_IT_FISH_SARDINE,
    PET_IT_FISH_TUNA,
    PET_IT_FISH_EEL,
    PET_IT_FISH_CRAB,
    PET_IT_FISH_LEGEND,
    PET_IT_POTATO = 20,
    PET_IT_TOMATO,
    PET_IT_WHEAT,
    PET_IT_CORN,
    PET_IT_SEED_POTATO = 30,
    PET_IT_SEED_TOMATO,
    PET_IT_SEED_WHEAT,
    PET_IT_SEED_CORN,
    PET_IT_EGG = 40,
    PET_IT_MILK,
    PET_IT_SAUCE = 50,
    PET_IT_OIL,
    PET_IT_SPICE,
    PET_IT_DISH_GRILL = 60,
    PET_IT_DISH_SOUP,
    PET_IT_DISH_SEA_RICE,
    PET_IT_DISH_TOMATO_EGG,
    PET_IT_DISH_MILK_PORRIDGE,
    PET_IT_DISH_CORN_SOUP,
    PET_IT_COUNT
} pet_item_id_t;

typedef enum {
    PET_KIND_NONE = 0,
    PET_KIND_FISH,
    PET_KIND_CROP,
    PET_KIND_SEED,
    PET_KIND_ANIMAL_PROD,
    PET_KIND_SAUCE,
    PET_KIND_DISH,
} pet_item_kind_t;

typedef enum {
    PET_ANIMAL_NONE = 0,
    PET_ANIMAL_CHICKEN = 1,
    PET_ANIMAL_COW = 2,
} pet_animal_id_t;

typedef struct {
    uint8_t id;
    const char *name_zh;
    const char *name_en;
    pet_item_kind_t kind;
    uint8_t rarity;
    int16_t sell;
    int16_t buy;
} pet_item_def_t;

typedef struct {
    uint8_t id;
    const char *name_zh;
    const char *name_en;
    const char *hint_zh;
    const char *hint_en;
    uint8_t fish[6];
    uint8_t weight[6];
    uint8_t difficulty;
} pet_river_def_t;

typedef struct {
    uint8_t id;
    const char *name_zh;
    const char *name_en;
    uint8_t need[3];
    uint8_t need_n[3];
    uint8_t out_id;
    uint8_t out_n;
    uint8_t free_recipe;
} pet_recipe_def_t;

typedef struct {
    uint8_t kind; /* 0 item, 1 animal, 2 recipe, 3 kitchen */
    uint8_t ref;
    int16_t price;
    const char *name_zh;
    const char *name_en;
} pet_shop_def_t;

void pet_life_eco_reset(app_pet_eco_t *eco);
void pet_life_eco_load(app_pet_eco_t *eco);
void pet_life_eco_save(const app_pet_eco_t *eco);

const pet_item_def_t *pet_life_item(uint8_t id);
const char *pet_life_item_name(uint8_t id, bool zh);
const pet_river_def_t *pet_life_river(uint8_t id);
int pet_life_river_count(void);
const pet_recipe_def_t *pet_life_recipe(uint8_t id);
int pet_life_recipe_count(void);
const pet_shop_def_t *pet_life_shop(int index);
int pet_life_shop_count(void);

bool pet_life_wh_add(app_pet_eco_t *eco, uint8_t id, uint8_t n);
bool pet_life_wh_add_q(app_pet_eco_t *eco, uint8_t id, uint8_t n, uint8_t quality);
bool pet_life_wh_take(app_pet_eco_t *eco, uint8_t id, uint8_t n);
int pet_life_wh_count(const app_pet_eco_t *eco, uint8_t id);
int pet_life_wh_count_kind(const app_pet_eco_t *eco, pet_item_kind_t kind);
bool pet_life_wh_take_kind(app_pet_eco_t *eco, pet_item_kind_t kind, uint8_t n);
int pet_life_wh_filled(const app_pet_eco_t *eco);
int pet_life_wh_list(const app_pet_eco_t *eco, uint8_t *out_idx, int max);
int pet_life_item_sell_price(uint8_t id, uint8_t quality);
/** Sell fish/crops/animal products; returns coins gained. */
int pet_life_ship_bin(app_pet_eco_t *eco);

uint8_t pet_life_roll_fish(uint8_t river_id);
uint8_t pet_life_roll_fish_tod(uint8_t river_id, int hm_min);
uint8_t pet_life_roll_quality(uint8_t fish_id);
int pet_life_fish_zone_w(uint8_t river_id);

bool pet_life_recipe_unlocked(const app_pet_eco_t *eco, uint8_t recipe_id);
void pet_life_recipe_unlock(app_pet_eco_t *eco, uint8_t recipe_id);
bool pet_life_can_cook(const app_pet_eco_t *eco, uint8_t recipe_id);
bool pet_life_cook(app_pet_eco_t *eco, uint8_t recipe_id);

/**
 * Advance crop/animal timers. `now` is epoch seconds; elapsed time comes from
 * the last tick stamp stored in eco->reserved so growth continues while the
 * farm page was closed (capped at 12h). Rain auto-waters dry plots.
 * Returns true on visible state changes (stage up, watering, animal ready);
 * plain elapsed time keeps accumulating silently so callers can throttle saves.
 */
bool pet_life_farm_tick(app_pet_eco_t *eco, uint32_t now, uint8_t day_key, bool rainy);
/** True while any plot is still growing or any pen still owes produce. */
bool pet_life_farm_active(const app_pet_eco_t *eco);
bool pet_life_plant(app_pet_eco_t *eco, int plot, uint8_t seed_id, uint32_t now, uint8_t day_key);
bool pet_life_water(app_pet_eco_t *eco, int plot, uint8_t day_key);
/**
 * Harvest a ripe plot. The harvested crop id / quantity (1-2) / quality
 * (0 normal, 1 silver, 2 gold) are returned through the optional out pointers.
 * Returns false when the plot is not ripe or the warehouse is full.
 */
bool pet_life_harvest(app_pet_eco_t *eco, int plot, uint8_t *out_crop, uint8_t *out_n, uint8_t *out_quality);
/** Number of ripe crop plots + pens with collectable produce. */
int pet_life_farm_ready_count(const app_pet_eco_t *eco);
bool pet_life_place_animal(app_pet_eco_t *eco, int pen, uint8_t animal, uint32_t now);
bool pet_life_collect_animal(app_pet_eco_t *eco, int pen, uint32_t now);
/** List owned seed item ids into out[]; returns count. */
int pet_life_list_seeds(const app_pet_eco_t *eco, uint8_t *out, int max);

uint8_t pet_life_seed_to_crop(uint8_t seed_id);
uint32_t pet_life_grow_sec(uint8_t seed_id);
uint8_t pet_life_animal_product(uint8_t animal);
uint32_t pet_life_animal_period_sec(uint8_t animal);
int pet_life_dish_feed_pct(uint8_t dish_id);

#ifdef __cplusplus
}
#endif
