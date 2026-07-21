#pragma once

#include <stdbool.h>
#include "st7735.h"

void lv_port_disp_init(st7735_t *lcd);
void lv_port_disp_set_lcd(st7735_t *lcd);
st7735_t *lv_port_disp_get_lcd(void);
void lv_port_disp_set_active(bool active);
bool lv_port_disp_is_active(void);
