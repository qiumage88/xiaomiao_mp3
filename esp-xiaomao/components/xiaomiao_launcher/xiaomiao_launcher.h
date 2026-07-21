#pragma once

#include <stdint.h>

/** Boot hardware, services, and LVGL task. Call from app_main(). */
void xiaomiao_launcher_start(void);

/** Initialize LVGL UI (called from LVGL task). */
void app_ui_init(void);
