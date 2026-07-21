#include "lv_port_indev.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "xiaomiao_board.h"

static const char *TAG = "lv_port_indev";

typedef struct {
    gpio_num_t gpio;
    const char *name;
    uint32_t lv_key;
    bool internal_pullup;
    bool consume;
} key_map_t;

static const key_map_t s_keys[] = {
    { XIAOMIAO_PIN_KEY_UP,    "UP",    LV_KEY_UP,    true,  true  },
    { XIAOMIAO_PIN_KEY_DOWN,  "DOWN",  LV_KEY_DOWN,  true,  true  },
    { XIAOMIAO_PIN_KEY_LEFT,  "LEFT",  LV_KEY_LEFT,  true,  true  },
    { XIAOMIAO_PIN_KEY_RIGHT, "RIGHT", LV_KEY_RIGHT, false, true  },
    { XIAOMIAO_PIN_KEY_A,     "A",     LV_KEY_ESC,   false, true  },
    { XIAOMIAO_PIN_KEY_B,     "B",     LV_KEY_ENTER, true,  true  },
};

static lv_indev_drv_t s_keypad_drv;
static lv_indev_t *s_keypad;
static lv_group_t *s_group;
static uint32_t s_pending_key;
static uint32_t s_poll_last_key;
/** Per-key stable history for floating input-only pins (GPIO34/35). */
static uint8_t s_key_hist[sizeof(s_keys) / sizeof(s_keys[0])];

#define KEY_STABLE_MASK   0x1Fu
#define KEY_STABLE_NEED   4

static bool key_raw_pressed(gpio_num_t gpio)
{
    return gpio_get_level(gpio) == 0;
}

static bool hist_stable_pressed(uint8_t *hist, bool raw)
{
    *hist = (uint8_t)((*hist << 1) | (raw ? 1u : 0u));
    unsigned ones = 0;
    uint8_t v = (uint8_t)(*hist & KEY_STABLE_MASK);
    while (v) {
        ones += (v & 1u);
        v >>= 1;
    }
    return ones >= KEY_STABLE_NEED;
}

static bool key_pressed_idx(size_t i)
{
    const bool raw = key_raw_pressed(s_keys[i].gpio);
    /* Pins with internal pull-up are clean; only debounce floaters. */
    if (s_keys[i].internal_pullup) {
        return raw;
    }
    return hist_stable_pressed(&s_key_hist[i], raw);
}

static const key_map_t *key_info_for(uint32_t lv_key)
{
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); i++) {
        if (s_keys[i].lv_key == lv_key) {
            return &s_keys[i];
        }
    }
    return NULL;
}

static uint32_t scan_active_key(void)
{
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); i++) {
        if (key_pressed_idx(i)) {
            return s_keys[i].lv_key;
        }
    }
    return 0;
}

static void queue_key_edge(uint32_t act_key)
{
    if (act_key != 0 && s_poll_last_key != act_key) {
        const key_map_t *info = key_info_for(act_key);
        if (info) {
            ESP_LOGI(TAG, "Key pressed: %s", info->name);
        }
        s_pending_key = act_key;
    }
    s_poll_last_key = act_key ? act_key : 0;
}

void lv_port_indev_poll(void)
{
    queue_key_edge(scan_active_key());
}

static void keypad_read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    LV_UNUSED(drv);
    static uint32_t last_key = 0;
    static uint32_t last_sent_key = 0;
    uint32_t act_key = scan_active_key();

    if (act_key != 0) {
        const key_map_t *info = key_info_for(act_key);
        bool consume = info ? info->consume : false;

        if (last_sent_key != act_key) {
            queue_key_edge(act_key);
        }

        if (consume) {
            data->state = LV_INDEV_STATE_RELEASED;
            data->key = last_key;
        } else {
            data->state = LV_INDEV_STATE_PRESSED;
            data->key = act_key;
        }

        last_key = act_key;
        last_sent_key = act_key;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
        data->key = last_key;
        last_sent_key = 0;
    }
}

void lv_port_indev_init(void)
{
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); i++) {
        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << s_keys[i].gpio,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = s_keys[i].internal_pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&cfg);
    }

    s_group = lv_group_create();
    lv_group_set_default(s_group);

    lv_indev_drv_init(&s_keypad_drv);
    s_keypad_drv.type = LV_INDEV_TYPE_KEYPAD;
    s_keypad_drv.read_cb = keypad_read_cb;
    s_keypad = lv_indev_drv_register(&s_keypad_drv);
    lv_indev_set_group(s_keypad, s_group);

    ESP_LOGI(TAG, "Keypad ready: UP/DOWN=volume, LEFT/RIGHT=track, B=play, A=back");
}

uint32_t lv_port_indev_take_pending_key(void)
{
    uint32_t key = s_pending_key;
    s_pending_key = 0;
    return key;
}

lv_group_t *lv_port_indev_get_group(void)
{
    return s_group;
}
