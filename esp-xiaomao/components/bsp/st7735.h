#pragma once

#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t x_start;
    uint16_t y_start;
} st7735_t;

esp_err_t st7735_init(st7735_t *lcd);
void st7735_fill(st7735_t *lcd, uint16_t color);
void st7735_fill_rect(st7735_t *lcd, int x, int y, int w, int h, uint16_t color);
void st7735_draw_string(st7735_t *lcd, int x, int y, const char *text, uint16_t color, uint16_t bg);
void st7735_draw_bitmap(st7735_t *lcd, int x, int y, int w, int h, const uint16_t *pixels);

/** Blank panel via DISPOFF+SLPIN (works even without backlight GPIO). */
void st7735_sleep(st7735_t *lcd);
/** Wake panel via SLPOUT+DISPON. */
void st7735_wake(st7735_t *lcd);

#define ST7735_COLOR_BLACK   0x0000
#define ST7735_COLOR_WHITE   0xFFFF
#define ST7735_COLOR_RED     0xF800
#define ST7735_COLOR_GREEN   0x07E0
#define ST7735_COLOR_BLUE    0x001F
#define ST7735_COLOR_YELLOW  0xFFE0
#define ST7735_COLOR_CYAN    0x07FF
