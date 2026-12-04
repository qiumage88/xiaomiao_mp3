/**
 * @file       page_manager.h
 * @brief      Page navigation (register, switch, history back).
 */
#ifndef XIAOMIAO_PAGE_MANAGER_H
#define XIAOMIAO_PAGE_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PAGE_STATE_UNINIT = 0,
    PAGE_STATE_ACTIVE,
} page_state_t;

typedef struct {
    uint32_t id;
    void (*init)(void);
    void (*update)(void);
    void (*exit)(void);
} page_interface_t;

#define PAGE_NONE         0
#define PAGE_HOME         1
#define PAGE_MENU         2
#define PAGE_PLAYER       3
#define PAGE_LIST         4
#define PAGE_SETTINGS     5
#define PAGE_SENSORS      6
#define PAGE_ABOUT        7
#define PAGE_EBOOK        8
#define PAGE_NES          9
#define PAGE_SD_REQUIRED  10
#define PAGE_FILES        11
#define PAGE_BLUETOOTH    12
#define PAGE_VOCAB        13
#define PAGE_VOCAB_SETTINGS 14
#define PAGE_IDIOM        15
#define PAGE_POEM         16
#define PAGE_DAILY_CUT    17
#define PAGE_MIDI         18
#define PAGE_PET          19
#define PAGE_MAX_ID       20

#define PAGE_HISTORY_MAX_DEPTH 8

void page_manager_register(uint32_t page_id, const page_interface_t *iface);
void page_manager_set_start_page(uint32_t page_id);
void page_manager_init(void);
void page_manager_loop(void);
uint32_t page_get_current(void);
/** Pending target page id (valid during page exit callbacks). */
uint32_t page_get_next(void);
void page_request_switch(uint32_t page_id);
void page_back(void);

#endif /* XIAOMIAO_PAGE_MANAGER_H */
