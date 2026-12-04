/**
 * @file       page_manager.c
 * @brief      Page navigation (register, switch, history back).
 */
#include "page_manager.h"

#include <stddef.h>

static const page_interface_t * s_page_registry[PAGE_MAX_ID];
static page_state_t s_page_states[PAGE_MAX_ID];
static uint32_t s_current_page_id = PAGE_NONE;
static uint32_t s_next_page_id = PAGE_HOME;

static uint32_t s_history_stack[PAGE_HISTORY_MAX_DEPTH];
static uint16_t s_history_count;
static bool s_back_action;

void page_manager_set_start_page(uint32_t page_id)
{
    s_next_page_id = page_id;
}

void page_manager_register(uint32_t page_id, const page_interface_t * iface)
{
    if (page_id < PAGE_MAX_ID) {
        s_page_registry[page_id] = iface;
    }
}

static const page_interface_t * page_get_interface(uint32_t page_id)
{
    if (page_id < PAGE_MAX_ID) {
        return s_page_registry[page_id];
    }
    return NULL;
}

void page_manager_init(void)
{
    s_current_page_id = PAGE_NONE;
    s_next_page_id = PAGE_HOME;
    s_history_count = 0;
    s_back_action = false;
}

uint32_t page_get_current(void)
{
    return s_current_page_id;
}

uint32_t page_get_next(void)
{
    return s_next_page_id;
}

void page_request_switch(uint32_t page_id)
{
    if (page_get_interface(page_id) == NULL) {
        return;
    }
    s_next_page_id = page_id;
    s_back_action = false;
}

void page_back(void)
{
    if (s_current_page_id == PAGE_LIST) {
        /* A / after B select: always return to player, never to menu. */
        while (s_history_count > 0) {
            uint32_t prev = s_history_stack[--s_history_count];
            if (prev == PAGE_PLAYER) {
                s_next_page_id = PAGE_PLAYER;
                s_back_action = true;
                return;
            }
            if (prev == PAGE_LIST) {
                continue;
            }
            /* Keep non-music parent under player for the next back. */
            if (s_history_count < PAGE_HISTORY_MAX_DEPTH) {
                s_history_stack[s_history_count++] = prev;
            }
            s_next_page_id = PAGE_PLAYER;
            s_back_action = true;
            return;
        }
        s_next_page_id = PAGE_PLAYER;
        s_back_action = true;
        return;
    }

    if (s_current_page_id == PAGE_PLAYER) {
        /* A: always leave music; skip leftover LIST frames on the stack. */
        while (s_history_count > 0) {
            uint32_t prev = s_history_stack[--s_history_count];
            if (prev == PAGE_LIST || prev == PAGE_PLAYER) {
                continue;
            }
            s_next_page_id = prev;
            s_back_action = true;
            return;
        }
        page_request_switch(PAGE_MENU);
        return;
    }

    if (s_history_count > 0) {
        s_history_count--;
        s_next_page_id = s_history_stack[s_history_count];
        s_back_action = true;
        return;
    }

    switch (s_current_page_id) {
    case PAGE_MENU:
        page_request_switch(PAGE_HOME);
        break;
    case PAGE_SETTINGS:
    case PAGE_BLUETOOTH:
    case PAGE_SENSORS:
    case PAGE_ABOUT:
    case PAGE_EBOOK:
    case PAGE_FILES:
    case PAGE_VOCAB:
    case PAGE_VOCAB_SETTINGS:
    case PAGE_IDIOM:
    case PAGE_POEM:
    case PAGE_DAILY_CUT:
    case PAGE_MIDI:
    case PAGE_PET:
    case PAGE_SD_REQUIRED:
        page_request_switch(PAGE_MENU);
        break;
    default:
        break;
    }
}

void page_manager_loop(void)
{
    const uint32_t target_id = s_next_page_id;
    const bool is_back = s_back_action;

    if (s_current_page_id == target_id) {
        const page_interface_t * current = page_get_interface(s_current_page_id);
        if (current && current->update && s_page_states[s_current_page_id] == PAGE_STATE_ACTIVE) {
            current->update();
        }
        return;
    }

    if (!is_back && target_id != PAGE_NONE) {
        if (s_current_page_id != PAGE_NONE && s_history_count < PAGE_HISTORY_MAX_DEPTH) {
            s_history_stack[s_history_count++] = s_current_page_id;
        }
    }
    s_back_action = false;

    const page_interface_t * current_page = page_get_interface(s_current_page_id);
    const page_interface_t * next_page = page_get_interface(target_id);

    if (current_page && current_page->exit) {
        current_page->exit();
    }
    if (s_current_page_id < PAGE_MAX_ID) {
        s_page_states[s_current_page_id] = PAGE_STATE_UNINIT;
    }

    if (next_page) {
        if (s_page_states[target_id] == PAGE_STATE_UNINIT && next_page->init) {
            next_page->init();
        }
        s_page_states[target_id] = PAGE_STATE_ACTIVE;
    }

    s_current_page_id = target_id;

    if (next_page && next_page->update && s_page_states[target_id] == PAGE_STATE_ACTIVE) {
        next_page->update();
    }
}
