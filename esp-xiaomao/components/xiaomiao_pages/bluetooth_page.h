#ifndef XIAOMIAO_BLUETOOTH_PAGE_H
#define XIAOMIAO_BLUETOOTH_PAGE_H

#include "page_manager.h"

#include <stdint.h>

extern const page_interface_t page_bluetooth_interface;

/** @brief Build Bluetooth settings LVGL screen. */
void bluetooth_page_build(void);

/**
 * @brief Handle keypad on Bluetooth settings page.
 * @param key LVGL key code (UP/DOWN/ENTER/ESC).
 */
void bluetooth_page_on_key(uint32_t key);

#endif /* XIAOMIAO_BLUETOOTH_PAGE_H */
