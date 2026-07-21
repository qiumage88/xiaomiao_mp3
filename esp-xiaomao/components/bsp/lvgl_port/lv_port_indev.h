#pragma once

#include "lvgl.h"

void lv_port_indev_init(void);
void lv_port_indev_poll(void);
uint32_t lv_port_indev_take_pending_key(void);
lv_group_t *lv_port_indev_get_group(void);
