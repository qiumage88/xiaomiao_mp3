#include "pet_life.h"

#include "app_prefs.h"
#include "esp_random.h"

#include <string.h>

static const pet_item_def_t s_items[] = {
    { PET_IT_FISH_CARP,    "鲤鱼",   "Carp",     PET_KIND_FISH, 1, 8,  0 },
    { PET_IT_FISH_BREAM,   "鳊鱼",   "Bream",    PET_KIND_FISH, 2, 12, 0 },
    { PET_IT_FISH_CATFISH, "鲶鱼",   "Catfish",  PET_KIND_FISH, 2, 15, 0 },
    { PET_IT_FISH_TROUT,   "鳟鱼",   "Trout",    PET_KIND_FISH, 3, 22, 0 },
    { PET_IT_FISH_SALMON,  "鲑鱼",   "Salmon",   PET_KIND_FISH, 3, 28, 0 },
    { PET_IT_FISH_SARDINE, "沙丁鱼", "Sardine",  PET_KIND_FISH, 1, 10, 0 },
    { PET_IT_FISH_TUNA,    "金枪鱼", "Tuna",     PET_KIND_FISH, 4, 40, 0 },
    { PET_IT_FISH_EEL,     "鳗鱼",   "Eel",      PET_KIND_FISH, 3, 26, 0 },
    { PET_IT_FISH_CRAB,    "螃蟹",   "Crab",     PET_KIND_FISH, 3, 30, 0 },
    { PET_IT_FISH_LEGEND,  "传说鱼", "Legend",   PET_KIND_FISH, 5, 80, 0 },
    { PET_IT_POTATO,       "土豆",   "Potato",   PET_KIND_CROP, 1, 16, 0 },
    { PET_IT_TOMATO,       "番茄",   "Tomato",   PET_KIND_CROP, 1, 22, 0 },
    { PET_IT_WHEAT,        "小麦",   "Wheat",    PET_KIND_CROP, 1, 20, 0 },
    { PET_IT_CORN,         "玉米",   "Corn",     PET_KIND_CROP, 1, 26, 0 },
    { PET_IT_SEED_POTATO,  "土豆种", "Potato Sd", PET_KIND_SEED, 1, 2, 6 },
    { PET_IT_SEED_TOMATO,  "番茄种", "Tomato Sd", PET_KIND_SEED, 1, 2, 8 },
    { PET_IT_SEED_WHEAT,   "小麦种", "Wheat Sd",  PET_KIND_SEED, 1, 2, 7 },
    { PET_IT_SEED_CORN,    "玉米种", "Corn Sd",   PET_KIND_SEED, 1, 2, 10 },
    { PET_IT_EGG,          "鸡蛋",   "Egg",      PET_KIND_ANIMAL_PROD, 1, 8,  0 },
    { PET_IT_MILK,         "牛奶",   "Milk",     PET_KIND_ANIMAL_PROD, 1, 12, 0 },
    { PET_IT_SAUCE,        "酱料",   "Sauce",    PET_KIND_SAUCE, 1, 4,  10 },
    { PET_IT_OIL,          "食用油", "Oil",      PET_KIND_SAUCE, 1, 4,  12 },
    { PET_IT_SPICE,        "香料",   "Spice",    PET_KIND_SAUCE, 1, 5,  14 },
    { PET_IT_DISH_GRILL,   "烤鱼",   "GrillFish", PET_KIND_DISH, 2, 28, 0 },
    { PET_IT_DISH_SOUP,    "鱼汤",   "FishSoup",  PET_KIND_DISH, 2, 36, 0 },
    { PET_IT_DISH_SEA_RICE,"海鲜饭", "SeaRice",   PET_KIND_DISH, 3, 72, 0 },
    { PET_IT_DISH_TOMATO_EGG,"番茄蛋","TomaEgg",  PET_KIND_DISH, 2, 48, 0 },
    { PET_IT_DISH_MILK_PORRIDGE,"牛奶粥","MilkPorr", PET_KIND_DISH, 2, 40, 0 },
    { PET_IT_DISH_CORN_SOUP,"玉米汤","CornSoup",  PET_KIND_DISH, 2, 48, 0 },
};

static const pet_river_def_t s_rivers[] = {
    {
        0, "清溪", "Creek", "小鱼多", "Many small",
        { PET_IT_FISH_CARP, PET_IT_FISH_BREAM, PET_IT_FISH_SARDINE, PET_IT_FISH_TROUT, 0, 0 },
        { 40, 25, 20, 15, 0, 0 },
        1
    },
    {
        1, "大河", "River", "鲶鱼常见", "Catfish often",
        { PET_IT_FISH_CARP, PET_IT_FISH_CATFISH, PET_IT_FISH_BREAM, PET_IT_FISH_EEL, PET_IT_FISH_SALMON, 0 },
        { 25, 30, 20, 15, 10, 0 },
        2
    },
    {
        2, "海边", "Shore", "海鲜出没", "Saltwater",
        { PET_IT_FISH_SARDINE, PET_IT_FISH_TUNA, PET_IT_FISH_CRAB, PET_IT_FISH_SALMON, PET_IT_FISH_LEGEND, 0 },
        { 30, 20, 25, 20, 5, 0 },
        3
    },
    {
        3, "山涧", "Mountain", "稀有鳟鱼", "Rare trout",
        { PET_IT_FISH_TROUT, PET_IT_FISH_SALMON, PET_IT_FISH_EEL, PET_IT_FISH_LEGEND, PET_IT_FISH_CARP, 0 },
        { 35, 25, 20, 10, 10, 0 },
        4
    },
};

/* Fish needs: PET_IT_FISH_CARP means "any fish"; specific ids stay exact. */
static const pet_recipe_def_t s_recipes[] = {
    { 0, "烤鱼", "Grill Fish",
      { PET_IT_FISH_CARP, PET_IT_SAUCE, 0 }, { 1, 1, 0 },
      PET_IT_DISH_GRILL, 1, 1 },
    { 1, "鱼汤", "Fish Soup",
      { PET_IT_FISH_CARP, PET_IT_WHEAT, 0 }, { 1, 1, 0 },
      PET_IT_DISH_SOUP, 1, 1 },
    { 2, "海鲜饭", "Sea Rice",
      { PET_IT_FISH_CRAB, PET_IT_WHEAT, PET_IT_SAUCE }, { 1, 1, 1 },
      PET_IT_DISH_SEA_RICE, 1, 0 },
    { 3, "番茄炒蛋", "Tomato Egg",
      { PET_IT_TOMATO, PET_IT_EGG, PET_IT_OIL }, { 1, 1, 1 },
      PET_IT_DISH_TOMATO_EGG, 1, 1 },
    { 4, "牛奶粥", "Milk Porridge",
      { PET_IT_MILK, PET_IT_WHEAT, 0 }, { 1, 1, 0 },
      PET_IT_DISH_MILK_PORRIDGE, 1, 0 },
    { 5, "玉米汤", "Corn Soup",
      { PET_IT_CORN, PET_IT_SPICE, 0 }, { 1, 1, 0 },
      PET_IT_DISH_CORN_SOUP, 1, 0 },
    { 6, "香烤鱼", "Spice Grill",
      { PET_IT_FISH_CARP, PET_IT_OIL, PET_IT_SPICE }, { 1, 1, 1 },
      PET_IT_DISH_GRILL, 2, 0 },
    { 7, "土豆鱼汤", "Potato Soup",
      { PET_IT_FISH_CARP, PET_IT_POTATO, PET_IT_SAUCE }, { 1, 1, 1 },
      PET_IT_DISH_SOUP, 2, 0 },
};

static const pet_shop_def_t s_shop[] = {
    { 0, PET_IT_SEED_POTATO, 6,  "土豆种", "Potato seed" },
    { 0, PET_IT_SEED_TOMATO, 8,  "番茄种", "Tomato seed" },
    { 0, PET_IT_SEED_WHEAT,  7,  "小麦种", "Wheat seed" },
    { 0, PET_IT_SEED_CORN,   10, "玉米种", "Corn seed" },
    { 0, PET_IT_SAUCE,       10, "酱料", "Sauce" },
    { 0, PET_IT_OIL,         12, "食用油", "Oil" },
    { 0, PET_IT_SPICE,       14, "香料", "Spice" },
    { 1, PET_ANIMAL_CHICKEN, 45, "小鸡", "Chicken" },
    { 1, PET_ANIMAL_COW,     80, "小牛", "Cow" },
    { 2, 2, 35, "海鲜饭谱", "Sea rice recipe" },
    { 2, 4, 30, "牛奶粥谱", "Milk porridge recipe" },
    { 2, 5, 28, "玉米汤谱", "Corn soup recipe" },
    { 2, 6, 40, "金枪烤谱", "Tuna grill recipe" },
    { 2, 7, 38, "鲑鱼汤谱", "Salmon soup recipe" },
    { 3, 1, 25, "厨房套装", "Kitchen kit" },
};

void pet_life_eco_reset(app_pet_eco_t *eco)
{
    if (!eco) {
        return;
    }
    memset(eco, 0, sizeof(*eco));
    eco->magic = APP_PET_ECO_MAGIC;
    /* Starter kitchen + one free sauce; basic recipes unlocked via free_recipe. */
    eco->unlocked_sauce = 1;
    pet_life_wh_add(eco, PET_IT_SAUCE, 2);
    pet_life_wh_add(eco, PET_IT_SEED_POTATO, 2);
}

void pet_life_eco_load(app_pet_eco_t *eco)
{
    if (!eco) {
        return;
    }
    app_prefs_pet_eco_get(eco);
    if (eco->magic != APP_PET_ECO_MAGIC) {
        pet_life_eco_reset(eco);
        pet_life_eco_save(eco);
    }
}

void pet_life_eco_save(const app_pet_eco_t *eco)
{
    if (!eco) {
        return;
    }
    app_prefs_pet_eco_set(eco);
}

const pet_item_def_t *pet_life_item(uint8_t id)
{
    for (size_t i = 0; i < sizeof(s_items) / sizeof(s_items[0]); i++) {
        if (s_items[i].id == id) {
            return &s_items[i];
        }
    }
    return NULL;
}

const char *pet_life_item_name(uint8_t id, bool zh)
{
    const pet_item_def_t *d = pet_life_item(id);
    if (!d) {
        return zh ? "未知" : "???";
    }
    return zh ? d->name_zh : d->name_en;
}

const pet_river_def_t *pet_life_river(uint8_t id)
{
    if (id >= PET_RIVER_COUNT) {
        return NULL;
    }
    return &s_rivers[id];
}

int pet_life_river_count(void)
{
    return PET_RIVER_COUNT;
}

const pet_recipe_def_t *pet_life_recipe(uint8_t id)
{
    if (id >= sizeof(s_recipes) / sizeof(s_recipes[0])) {
        return NULL;
    }
    return &s_recipes[id];
}

int pet_life_recipe_count(void)
{
    return (int)(sizeof(s_recipes) / sizeof(s_recipes[0]));
}

const pet_shop_def_t *pet_life_shop(int index)
{
    if (index < 0 || index >= pet_life_shop_count()) {
        return NULL;
    }
    return &s_shop[index];
}

int pet_life_shop_count(void)
{
    return (int)(sizeof(s_shop) / sizeof(s_shop[0]));
}


static bool need_is_any_fish(uint8_t need_id)
{
    return need_id == PET_IT_FISH_CARP;
}

static bool have_need(const app_pet_eco_t *eco, uint8_t need_id, uint8_t n)
{
    if (need_is_any_fish(need_id)) {
        return pet_life_wh_count_kind(eco, PET_KIND_FISH) >= n;
    }
    return pet_life_wh_count(eco, need_id) >= n;
}

static bool take_need(app_pet_eco_t *eco, uint8_t need_id, uint8_t n)
{
    if (need_is_any_fish(need_id)) {
        return pet_life_wh_take_kind(eco, PET_KIND_FISH, n);
    }
    return pet_life_wh_take(eco, need_id, n);
}

bool pet_life_wh_add(app_pet_eco_t *eco, uint8_t id, uint8_t n)
{
    return pet_life_wh_add_q(eco, id, n, 0);
}

bool pet_life_wh_add_q(app_pet_eco_t *eco, uint8_t id, uint8_t n, uint8_t quality)
{
    if (!eco || id == PET_IT_NONE || n == 0) {
        return false;
    }
    if (quality > 2) {
        quality = 2;
    }
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (eco->slots[i].id == id && eco->slots[i].quality == quality
            && eco->slots[i].count < 99) {
            int space = 99 - eco->slots[i].count;
            int add = n < space ? n : space;
            eco->slots[i].count = (uint8_t)(eco->slots[i].count + add);
            n = (uint8_t)(n - add);
            if (n == 0) {
                return true;
            }
        }
    }
    while (n > 0) {
        int free_i = -1;
        for (int i = 0; i < PET_WH_SLOTS; i++) {
            if (eco->slots[i].id == PET_IT_NONE || eco->slots[i].count == 0) {
                free_i = i;
                break;
            }
        }
        if (free_i < 0) {
            return false;
        }
        uint8_t put = n > 99 ? 99 : n;
        eco->slots[free_i].id = id;
        eco->slots[free_i].count = put;
        eco->slots[free_i].quality = quality;
        eco->slots[free_i].pad = 0;
        n = (uint8_t)(n - put);
    }
    return true;
}

bool pet_life_wh_take(app_pet_eco_t *eco, uint8_t id, uint8_t n)
{
    if (!eco || id == PET_IT_NONE || n == 0) {
        return false;
    }
    if (pet_life_wh_count(eco, id) < n) {
        return false;
    }
    for (int i = 0; i < PET_WH_SLOTS && n > 0; i++) {
        if (eco->slots[i].id != id || eco->slots[i].count == 0) {
            continue;
        }
        if (eco->slots[i].count <= n) {
            n = (uint8_t)(n - eco->slots[i].count);
            eco->slots[i].id = PET_IT_NONE;
            eco->slots[i].count = 0;
            eco->slots[i].quality = 0;
        } else {
            eco->slots[i].count = (uint8_t)(eco->slots[i].count - n);
            n = 0;
        }
    }
    return true;
}

int pet_life_wh_count(const app_pet_eco_t *eco, uint8_t id)
{
    if (!eco || id == PET_IT_NONE) {
        return 0;
    }
    int sum = 0;
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (eco->slots[i].id == id) {
            sum += eco->slots[i].count;
        }
    }
    return sum;
}

int pet_life_wh_count_kind(const app_pet_eco_t *eco, pet_item_kind_t kind)
{
    if (!eco || kind == PET_KIND_NONE) {
        return 0;
    }
    int sum = 0;
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (eco->slots[i].count == 0) {
            continue;
        }
        const pet_item_def_t *it = pet_life_item(eco->slots[i].id);
        if (it && it->kind == kind) {
            sum += eco->slots[i].count;
        }
    }
    return sum;
}

bool pet_life_wh_take_kind(app_pet_eco_t *eco, pet_item_kind_t kind, uint8_t n)
{
    if (!eco || kind == PET_KIND_NONE || n == 0) {
        return false;
    }
    if (pet_life_wh_count_kind(eco, kind) < n) {
        return false;
    }
    for (int i = 0; i < PET_WH_SLOTS && n > 0; i++) {
        if (eco->slots[i].count == 0) {
            continue;
        }
        const pet_item_def_t *it = pet_life_item(eco->slots[i].id);
        if (!it || it->kind != kind) {
            continue;
        }
        if (eco->slots[i].count <= n) {
            n = (uint8_t)(n - eco->slots[i].count);
            eco->slots[i].id = PET_IT_NONE;
            eco->slots[i].count = 0;
            eco->slots[i].quality = 0;
        } else {
            eco->slots[i].count = (uint8_t)(eco->slots[i].count - n);
            n = 0;
        }
    }
    return true;
}

int pet_life_wh_filled(const app_pet_eco_t *eco)
{
    if (!eco) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (eco->slots[i].id != PET_IT_NONE && eco->slots[i].count > 0) {
            n++;
        }
    }
    return n;
}

int pet_life_wh_list(const app_pet_eco_t *eco, uint8_t *out_idx, int max)
{
    if (!eco || !out_idx || max <= 0) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < PET_WH_SLOTS && n < max; i++) {
        if (eco->slots[i].id != PET_IT_NONE && eco->slots[i].count > 0) {
            out_idx[n++] = (uint8_t)i;
        }
    }
    return n;
}

int pet_life_item_sell_price(uint8_t id, uint8_t quality)
{
    const pet_item_def_t *it = pet_life_item(id);
    if (!it) {
        return 1;
    }
    int p = it->sell;
    if (p < 1) {
        p = 1;
    }
    if (quality > 2) {
        quality = 2;
    }
    return p * (1 + (int)quality);
}

int pet_life_ship_bin(app_pet_eco_t *eco)
{
    if (!eco) {
        return 0;
    }
    int coins = 0;
    for (int i = 0; i < PET_WH_SLOTS; i++) {
        if (eco->slots[i].count == 0) {
            continue;
        }
        const pet_item_def_t *it = pet_life_item(eco->slots[i].id);
        if (!it) {
            continue;
        }
        if (it->kind != PET_KIND_FISH && it->kind != PET_KIND_CROP
            && it->kind != PET_KIND_ANIMAL_PROD) {
            continue;
        }
        coins += pet_life_item_sell_price(eco->slots[i].id, eco->slots[i].quality)
            * eco->slots[i].count;
        eco->slots[i].id = PET_IT_NONE;
        eco->slots[i].count = 0;
        eco->slots[i].quality = 0;
    }
    return coins;
}

uint8_t pet_life_roll_fish(uint8_t river_id)
{
    return pet_life_roll_fish_tod(river_id, 12 * 60);
}

uint8_t pet_life_roll_fish_tod(uint8_t river_id, int hm_min)
{
    const pet_river_def_t *r = pet_life_river(river_id);
    if (!r) {
        return PET_IT_FISH_CARP;
    }
    int boost = 0;
    if (hm_min < 10 * 60) {
        boost = 0; /* morning: prefer early slots */
    } else if (hm_min >= 17 * 60) {
        boost = 2; /* evening: prefer rarer later slots */
    } else {
        boost = 1;
    }
    int total = 0;
    int w[6];
    for (int i = 0; i < 6; i++) {
        w[i] = r->fish[i] ? (int)r->weight[i] : 0;
        if (w[i] && i >= boost) {
            w[i] += 5;
        }
        total += w[i];
    }
    if (total <= 0) {
        return PET_IT_FISH_CARP;
    }
    int roll = (int)(esp_random() % (uint32_t)total);
    for (int i = 0; i < 6; i++) {
        if (!r->fish[i]) {
            continue;
        }
        roll -= w[i];
        if (roll < 0) {
            return r->fish[i];
        }
    }
    return r->fish[0];
}

uint8_t pet_life_roll_quality(uint8_t fish_id)
{
    const pet_item_def_t *it = pet_life_item(fish_id);
    int rarity = it ? it->rarity : 1;
    uint32_t r = esp_random() % 100u;
    int chance_gold = rarity * 4;
    int chance_silver = 15 + rarity * 8;
    if ((int)r < chance_gold) {
        return 2;
    }
    if ((int)r < chance_silver) {
        return 1;
    }
    return 0;
}

int pet_life_fish_zone_w(uint8_t river_id)
{
    const pet_river_def_t *r = pet_life_river(river_id);
    int diff = r ? r->difficulty : 1;
    int w = 22 - diff * 3;
    if (w < 8) {
        w = 8;
    }
    return w;
}

bool pet_life_recipe_unlocked(const app_pet_eco_t *eco, uint8_t recipe_id)
{
    const pet_recipe_def_t *rc = pet_life_recipe(recipe_id);
    if (!eco || !rc) {
        return false;
    }
    if (rc->free_recipe) {
        return true;
    }
    unsigned byte = recipe_id / 8;
    unsigned bit = recipe_id % 8;
    if (byte >= sizeof(eco->recipe_bits)) {
        return false;
    }
    return (eco->recipe_bits[byte] & (1u << bit)) != 0;
}

void pet_life_recipe_unlock(app_pet_eco_t *eco, uint8_t recipe_id)
{
    if (!eco || !pet_life_recipe(recipe_id)) {
        return;
    }
    unsigned byte = recipe_id / 8;
    unsigned bit = recipe_id % 8;
    if (byte < sizeof(eco->recipe_bits)) {
        eco->recipe_bits[byte] |= (uint8_t)(1u << bit);
    }
}

bool pet_life_can_cook(const app_pet_eco_t *eco, uint8_t recipe_id)
{
    const pet_recipe_def_t *rc = pet_life_recipe(recipe_id);
    if (!eco || !rc || !pet_life_recipe_unlocked(eco, recipe_id)) {
        return false;
    }
    if (!eco->unlocked_sauce && !rc->free_recipe) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (rc->need[i] == 0 || rc->need_n[i] == 0) {
            continue;
        }
        if (!have_need(eco, rc->need[i], rc->need_n[i])) {
            return false;
        }
    }
    return true;
}

bool pet_life_cook(app_pet_eco_t *eco, uint8_t recipe_id)
{
    const pet_recipe_def_t *rc = pet_life_recipe(recipe_id);
    if (!pet_life_can_cook(eco, recipe_id) || !rc) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (rc->need[i] && rc->need_n[i]) {
            if (!take_need(eco, rc->need[i], rc->need_n[i])) {
                return false;
            }
        }
    }
    return pet_life_wh_add(eco, rc->out_id, rc->out_n ? rc->out_n : 1);
}

uint8_t pet_life_seed_to_crop(uint8_t seed_id)
{
    switch (seed_id) {
    case PET_IT_SEED_POTATO: return PET_IT_POTATO;
    case PET_IT_SEED_TOMATO: return PET_IT_TOMATO;
    case PET_IT_SEED_WHEAT:  return PET_IT_WHEAT;
    case PET_IT_SEED_CORN:   return PET_IT_CORN;
    default: return PET_IT_NONE;
    }
}

uint32_t pet_life_grow_sec(uint8_t seed_id)
{
#if PET_FARM_TEST_FAST
    (void)seed_id;
    return 5 * 60; /* fast test cycle: 1 minute per stage */
#else
    switch (seed_id) {
    case PET_IT_SEED_POTATO: return 25 * 60;
    case PET_IT_SEED_TOMATO: return 35 * 60;
    case PET_IT_SEED_WHEAT:  return 30 * 60;
    case PET_IT_SEED_CORN:   return 45 * 60;
    default: return 30 * 60;
    }
#endif
}

uint8_t pet_life_animal_product(uint8_t animal)
{
    if (animal == PET_ANIMAL_CHICKEN) {
        return PET_IT_EGG;
    }
    if (animal == PET_ANIMAL_COW) {
        return PET_IT_MILK;
    }
    return PET_IT_NONE;
}

uint32_t pet_life_animal_period_sec(uint8_t animal)
{
    if (animal == PET_ANIMAL_CHICKEN) {
        return 3 * 3600;
    }
    if (animal == PET_ANIMAL_COW) {
        return 4 * 3600;
    }
    return 4 * 3600;
}

/* Farm tick stamp lives in eco->reserved (bytes 0..3, little endian) so the
 * layout of app_pet_eco_t and existing NVS blobs stay unchanged. */
#define PET_FARM_OFFLINE_MAX_SEC  (12u * 3600u)

static uint32_t farm_stamp_get(const app_pet_eco_t *eco)
{
    return (uint32_t)eco->reserved[0]
        | ((uint32_t)eco->reserved[1] << 8)
        | ((uint32_t)eco->reserved[2] << 16)
        | ((uint32_t)eco->reserved[3] << 24);
}

static void farm_stamp_set(app_pet_eco_t *eco, uint32_t t)
{
    eco->reserved[0] = (uint8_t)(t & 0xFFu);
    eco->reserved[1] = (uint8_t)((t >> 8) & 0xFFu);
    eco->reserved[2] = (uint8_t)((t >> 16) & 0xFFu);
    eco->reserved[3] = (uint8_t)((t >> 24) & 0xFFu);
}

bool pet_life_farm_tick(app_pet_eco_t *eco, uint32_t now, uint8_t day_key, bool rainy)
{
    if (!eco || now == 0) {
        return false;
    }
    bool dirty = false;

    uint32_t prev = farm_stamp_get(eco);
    uint32_t dt = 0;
    if (prev != 0 && now > prev) {
        dt = now - prev;
        if (dt > PET_FARM_OFFLINE_MAX_SEC) {
            dt = PET_FARM_OFFLINE_MAX_SEC;
        }
    }
    /* Keep the tick stamp fresh without flagging a save: callers persist it
     * when a stage changes or on a slow periodic / exit save. */
    if (prev != now) {
        farm_stamp_set(eco, now);
    }

    for (int i = 0; i < PET_FARM_PLOTS; i++) {
        pet_plot_t *p = &eco->plots[i];
        if (p->crop_seed == 0 || p->stage == 0) {
            continue;
        }
        bool ripe = (p->stage >= PET_CROP_STAGE_MAX);
        /* The plot was already carrying water for today before this tick. */
        bool active_prev = (p->watered && p->water_day == day_key);

        if (p->water_day != day_key) {
            if (rainy && !ripe) {
                /* Afternoon shower waters every growing plot for free. */
                p->watered = 1;
                p->water_day = day_key;
                dirty = true;
            } else if (p->watered) {
                p->watered = 0;
                dirty = true;
            }
        } else if (rainy && !ripe && !p->watered) {
            p->watered = 1;
            dirty = true;
        }
        if (ripe) {
            continue;
        }
        if (dt > 0 && active_prev) {
            uint32_t need = pet_life_grow_sec(p->crop_seed);
            uint32_t acc = p->grow_accum + dt;
            if (need > 0 && acc > need) {
                acc = need;
            }
            if (acc != p->grow_accum) {
                p->grow_accum = acc;
            }
        }
        uint32_t need = pet_life_grow_sec(p->crop_seed);
        uint8_t want = 1;
        if (need > 0) {
            want = (uint8_t)(1 + (p->grow_accum * (PET_CROP_STAGE_MAX - 1)) / need);
        }
        if (p->grow_accum >= need) {
            want = PET_CROP_STAGE_MAX;
        }
        if (want > PET_CROP_STAGE_MAX) {
            want = PET_CROP_STAGE_MAX;
        }
        if (want != p->stage) {
            p->stage = want;
            dirty = true;
        }
    }
    for (int i = 0; i < PET_FARM_PENS; i++) {
        pet_pen_t *pen = &eco->pens[i];
        if (pen->animal == PET_ANIMAL_NONE || pen->ready) {
            continue;
        }
        uint32_t period = pet_life_animal_period_sec(pen->animal);
        if (pen->last_epoch == 0) {
            pen->last_epoch = now;
            dirty = true;
            continue;
        }
        if (now >= pen->last_epoch + period) {
            pen->ready = 1;
            dirty = true;
        }
    }
    return dirty;
}

bool pet_life_farm_active(const app_pet_eco_t *eco)
{
    if (!eco) {
        return false;
    }
    for (int i = 0; i < PET_FARM_PLOTS; i++) {
        const pet_plot_t *p = &eco->plots[i];
        if (p->crop_seed != 0 && p->stage > 0 && p->stage < PET_CROP_STAGE_MAX) {
            return true;
        }
    }
    for (int i = 0; i < PET_FARM_PENS; i++) {
        const pet_pen_t *p = &eco->pens[i];
        if (p->animal != PET_ANIMAL_NONE && !p->ready) {
            return true;
        }
    }
    return false;
}

bool pet_life_plant(app_pet_eco_t *eco, int plot, uint8_t seed_id, uint32_t now, uint8_t day_key)
{
    if (!eco || plot < 0 || plot >= PET_FARM_PLOTS || now == 0) {
        return false;
    }
    if (pet_life_seed_to_crop(seed_id) == PET_IT_NONE) {
        return false;
    }
    (void)day_key; /* water_day is filled by pet_life_water / rain */
    if (eco->plots[plot].stage != 0 && eco->plots[plot].crop_seed != 0) {
        return false;
    }
    if (!pet_life_wh_take(eco, seed_id, 1)) {
        return false;
    }
    eco->plots[plot].crop_seed = seed_id;
    eco->plots[plot].stage = 1;
    eco->plots[plot].plant_epoch = now;
    eco->plots[plot].grow_accum = 0;
    eco->plots[plot].watered = 0;
    eco->plots[plot].water_day = 0;
    return true;
}

bool pet_life_water(app_pet_eco_t *eco, int plot, uint8_t day_key)
{
    if (!eco || plot < 0 || plot >= PET_FARM_PLOTS) {
        return false;
    }
    pet_plot_t *p = &eco->plots[plot];
    if (p->crop_seed == 0 || p->stage == 0 || p->stage >= PET_CROP_STAGE_MAX) {
        return false;
    }
    if (p->watered && p->water_day == day_key) {
        return false; /* already watered today */
    }
    p->watered = 1;
    p->water_day = day_key;
    return true;
}

static int crop_double_pct(uint8_t seed_id)
{
    switch (seed_id) {
    case PET_IT_SEED_POTATO: return 20;
    case PET_IT_SEED_TOMATO: return 15;
    case PET_IT_SEED_WHEAT:  return 10;
    case PET_IT_SEED_CORN:   return 10;
    default: return 10;
    }
}

bool pet_life_harvest(app_pet_eco_t *eco, int plot, uint8_t *out_crop,
                      uint8_t *out_n, uint8_t *out_quality)
{
    if (out_crop) {
        *out_crop = PET_IT_NONE;
    }
    if (out_n) {
        *out_n = 0;
    }
    if (out_quality) {
        *out_quality = 0;
    }
    if (!eco || plot < 0 || plot >= PET_FARM_PLOTS) {
        return false;
    }
    pet_plot_t *p = &eco->plots[plot];
    if (p->stage < PET_CROP_STAGE_MAX || p->crop_seed == 0) {
        return false;
    }
    uint8_t crop = pet_life_seed_to_crop(p->crop_seed);
    if (crop == PET_IT_NONE) {
        return false;
    }
    /* 8% gold, 22% silver, rest normal. */
    uint32_t roll = esp_random() % 100u;
    uint8_t quality = 0;
    if (roll < 8u) {
        quality = 2;
    } else if (roll < 30u) {
        quality = 1;
    }
    uint8_t n = 1;
    if ((int)(esp_random() % 100u) < crop_double_pct(p->crop_seed)) {
        n = 2;
    }
    if (!pet_life_wh_add_q(eco, crop, n, quality)) {
        /* Warehouse nearly full: keep one instead of failing the harvest. */
        if (n > 1 && pet_life_wh_add_q(eco, crop, 1, quality)) {
            n = 1;
        } else {
            return false;
        }
    }
    memset(p, 0, sizeof(*p));
    if (out_crop) {
        *out_crop = crop;
    }
    if (out_n) {
        *out_n = n;
    }
    if (out_quality) {
        *out_quality = quality;
    }
    return true;
}

int pet_life_farm_ready_count(const app_pet_eco_t *eco)
{
    if (!eco) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < PET_FARM_PLOTS; i++) {
        if (eco->plots[i].crop_seed != 0 && eco->plots[i].stage >= PET_CROP_STAGE_MAX) {
            n++;
        }
    }
    for (int i = 0; i < PET_FARM_PENS; i++) {
        if (eco->pens[i].animal != PET_ANIMAL_NONE && eco->pens[i].ready) {
            n++;
        }
    }
    return n;
}

bool pet_life_place_animal(app_pet_eco_t *eco, int pen, uint8_t animal, uint32_t now)
{
    if (!eco || pen < 0 || pen >= PET_FARM_PENS || now == 0) {
        return false;
    }
    if (animal != PET_ANIMAL_CHICKEN && animal != PET_ANIMAL_COW) {
        return false;
    }
    if (eco->pens[pen].animal != PET_ANIMAL_NONE) {
        return false;
    }
    eco->pens[pen].animal = animal;
    eco->pens[pen].ready = 0;
    eco->pens[pen].last_epoch = now;
    return true;
}

bool pet_life_collect_animal(app_pet_eco_t *eco, int pen, uint32_t now)
{
    if (!eco || pen < 0 || pen >= PET_FARM_PENS) {
        return false;
    }
    pet_pen_t *p = &eco->pens[pen];
    if (!p->ready || p->animal == PET_ANIMAL_NONE) {
        return false;
    }
    uint8_t prod = pet_life_animal_product(p->animal);
    if (prod == PET_IT_NONE || !pet_life_wh_add(eco, prod, 1)) {
        return false;
    }
    p->ready = 0;
    p->last_epoch = now ? now : p->last_epoch;
    return true;
}

int pet_life_list_seeds(const app_pet_eco_t *eco, uint8_t *out, int max)
{
    static const uint8_t seeds[] = {
        PET_IT_SEED_POTATO, PET_IT_SEED_TOMATO, PET_IT_SEED_WHEAT, PET_IT_SEED_CORN
    };
    if (!eco || !out || max <= 0) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < 4 && n < max; i++) {
        if (pet_life_wh_count(eco, seeds[i]) > 0) {
            out[n++] = seeds[i];
        }
    }
    return n;
}

int pet_life_dish_feed_pct(uint8_t dish_id)
{
    const pet_item_def_t *d = pet_life_item(dish_id);
    if (!d || d->kind != PET_KIND_DISH) {
        return 0;
    }
    return 40 + d->rarity * 15;
}
