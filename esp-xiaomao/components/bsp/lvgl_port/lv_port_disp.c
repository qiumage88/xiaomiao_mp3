#include "lv_port_disp.h"

#include "esp_log.h"
#include "lvgl.h"
#include "xiaomiao_board.h"

static const char *TAG = "lv_port_disp";

#define DISP_BUF_PIXELS (XIAOMIAO_TFT_WIDTH * 5)

static st7735_t *s_lcd;
static bool s_active = true;
static lv_disp_draw_buf_t s_draw_buf;
static lv_disp_drv_t s_disp_drv;
static lv_color_t s_buf1[DISP_BUF_PIXELS];
static lv_color_t s_buf2[DISP_BUF_PIXELS];

static void disp_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    if (!s_lcd || !s_active) {
        lv_disp_flush_ready(drv);
        return;
    }

    int w = area->x2 - area->x1 + 1;
    int h = area->y2 - area->y1 + 1;
    st7735_draw_bitmap(s_lcd, area->x1, area->y1, w, h, (const uint16_t *)color_p);
    lv_disp_flush_ready(drv);
}

void lv_port_disp_set_lcd(st7735_t *lcd)
{
    s_lcd = lcd;
}

st7735_t *lv_port_disp_get_lcd(void)
{
    return s_lcd;
}

void lv_port_disp_set_active(bool active)
{
    s_active = active;
}

bool lv_port_disp_is_active(void)
{
    return s_active;
}

void lv_port_disp_init(st7735_t *lcd)
{
    s_lcd = lcd;

    lv_disp_draw_buf_init(&s_draw_buf, s_buf1, s_buf2, DISP_BUF_PIXELS);
    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res = XIAOMIAO_TFT_WIDTH;
    s_disp_drv.ver_res = XIAOMIAO_TFT_HEIGHT;
    s_disp_drv.flush_cb = disp_flush_cb;
    s_disp_drv.draw_buf = &s_draw_buf;
    s_disp_drv.user_data = lcd;
    lv_disp_drv_register(&s_disp_drv);
    ESP_LOGI(TAG, "LVGL display %dx%d ready", XIAOMIAO_TFT_WIDTH, XIAOMIAO_TFT_HEIGHT);
}
