#pragma once

#include <stdint.h>

#include "lvgl.h"

typedef struct {
    uint32_t bg;
    uint32_t panel;
    uint32_t panel_lite;
    uint32_t accent;
    uint32_t text;
    uint32_t text_dim;
} ui_theme_t;

typedef enum {
    UI_THEME_PURPLE_GOLD = 0,
    UI_THEME_MIDNIGHT,
    UI_THEME_CLASSIC,
    UI_THEME_BLACK_PINK,       /* 黑粉 */
    UI_THEME_LIME_NEBULA,      /* 青芽柠 + 星云紫 */
    UI_THEME_AMBER_DARK,       /* 琥珀金 + 暗域黑 */
    UI_THEME_COUNT,
} ui_theme_id_t;

const ui_theme_t *ui_theme_get(void);
ui_theme_id_t ui_theme_current_id(void);
void ui_theme_set_id(ui_theme_id_t id);
const char *ui_theme_name(ui_theme_id_t id);
lv_color_t ui_color(uint32_t hex);
void ui_theme_load(void);

/** Transparent list row chrome (no black panel box). Call once after create. */
void ui_list_row_init(lv_obj_t *row);
/**
 * Apply menu-style selection: selected = accent fill + bg-colored text;
 * unselected = transparent + normal text. label may be NULL.
 */
void ui_list_row_set_selected(lv_obj_t *row, lv_obj_t *label, bool selected);
