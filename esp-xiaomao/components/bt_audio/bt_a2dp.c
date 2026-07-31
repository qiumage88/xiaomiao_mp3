#include "bt_a2dp.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "bt_app_core.h"
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

#include <stdlib.h>

static const char *TAG = "bt_a2dp";

#define BT_DEVICE_NAME        "XiaoMiao"
/* 12KB ≈70ms — heap-allocated while BT is on; freed on stack teardown. */
#define BT_RINGBUF_SIZE       (16 * 1024)
#define BT_PREFILL_BYTES      (8 * 1024)
/** Bluedroid SBC prep needs one contiguous ~4112B block. */
#define BT_SBC_HOLE_BYTES     (5 * 1024)
/** Set to 1 to enable periodic A2DP ring water-level logs (~500ms). */
#ifndef BT_RING_WATER_DEBUG
#define BT_RING_WATER_DEBUG   0
#endif
#if BT_RING_WATER_DEBUG
/** Near-full threshold for RF-congestion diagnosis (~90%). */
#define BT_RING_HIGH_WATER    ((BT_RINGBUF_SIZE * 9) / 10)
/** Water-level sample / log period. */
#define BT_RING_LOG_INTERVAL_US  500000
#endif
#define BT_STACK_UP_EVT       0x0000

#define BT_NVS_NS             "bt_a2dp"
#define BT_NVS_KEY_PEER         "peer_bda"
#define BT_NVS_KEY_NAME         "peer_name"
#define BT_RECONNECT_DELAY_MS      3000
#define BT_RECONNECT_DELAY_MAX_MS  60000
#define BT_RECONNECT_MAX_FAILS     5

typedef struct {
    esp_bd_addr_t bda;
    char name[64];
    int32_t rssi;
    bool valid;
} bt_scan_entry_t;

static bool s_inited;
static SemaphoreHandle_t s_init_mutex;
static bt_a2dp_state_t s_state = BT_A2DP_STATE_IDLE;
static bt_scan_entry_t *s_devices;
static uint32_t s_device_count;
static esp_bd_addr_t s_peer_bda;
static char s_peer_name[64];
static bool s_peer_valid;
static bool s_media_started;
static bool s_media_start_pending; /* waiting CHECK/START ACK — never stack cmds */
static volatile bool s_play_abort;
static int s_volume_pct = 80;
static bt_avrcp_cmd_cb_t s_avrcp_cb;
static bt_a2dp_conn_cb_t s_conn_cb;
static bool s_auto_reconnect = true;
static bool s_user_disconnect;
static volatile bool s_tearing_down;
static volatile bool s_reclaim_busy;
static volatile bool s_abort_reconnect;   /* signal reconnect task to exit cleanly */
static volatile bool s_abort_reclaim;     /* signal reclaim task to exit cleanly */
static TaskHandle_t s_reconnect_task;
static TaskHandle_t s_reclaim_task;
static uint8_t s_reconnect_fails;
static uint32_t s_reconnect_delay_ms = BT_RECONNECT_DELAY_MS;

static RingbufHandle_t s_ringbuf;
static SemaphoreHandle_t s_ring_mutex;

#if BT_RING_WATER_DEBUG
/* Ring water-level diagnostics (decode-slow vs RF congestion). */
static int64_t s_ring_log_last_us;
static uint32_t s_ring_samples;
static uint32_t s_ring_below_prefill;
static uint32_t s_ring_high;
static uint32_t s_ring_underruns;
static size_t s_ring_used_min = SIZE_MAX;
static size_t s_ring_used_max;
#endif

static size_t bt_ring_used_bytes(void);

static void cancel_reconnect(void)
{
    if (s_reconnect_task) {
        s_abort_reconnect = true;
        /* Wait up to 200ms for the task to see the flag and exit.
         * Never vTaskDelete mid-bt_a2dp_init() — the task may hold
         * s_init_mutex, and deleting it would cause permanent deadlock. */
        for (int i = 0; i < 20 && s_reconnect_task; i++) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (s_reconnect_task) {
            vTaskDelete(s_reconnect_task);
            s_reconnect_task = NULL;
        }
    }
}

static void cancel_reclaim(void)
{
    if (s_reclaim_task) {
        s_abort_reclaim = true;
        for (int i = 0; i < 20 && s_reclaim_task; i++) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (s_reclaim_task) {
            vTaskDelete(s_reclaim_task);
            s_reclaim_task = NULL;
        }
    }
}

static bool get_name_from_eir(uint8_t *eir, char *bdname, size_t bdname_len)
{
    uint8_t *rmt_bdname = NULL;
    uint8_t rmt_len = 0;

    if (!eir || !bdname || bdname_len == 0) {
        return false;
    }

    rmt_bdname = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &rmt_len);
    if (!rmt_bdname) {
        rmt_bdname = esp_bt_gap_resolve_eir_data(eir, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &rmt_len);
    }
    if (!rmt_bdname || rmt_len == 0) {
        return false;
    }
    if (rmt_len >= bdname_len) {
        rmt_len = (uint8_t)(bdname_len - 1);
    }
    memcpy(bdname, rmt_bdname, rmt_len);
    bdname[rmt_len] = '\0';
    return true;
}

static int find_device_index(const esp_bd_addr_t bda)
{
    if (!s_devices) {
        return -1;
    }
    for (uint32_t i = 0; i < s_device_count; i++) {
        if (s_devices[i].valid && memcmp(s_devices[i].bda, bda, ESP_BD_ADDR_LEN) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static void add_or_update_device(const esp_bd_addr_t bda, const char *name, int32_t rssi)
{
    if (!s_devices) {
        return;
    }
    int idx = find_device_index(bda);
    if (idx < 0) {
        if (s_device_count >= BT_A2DP_MAX_DEVICES) {
            return;
        }
        idx = (int)s_device_count++;
    }

    bt_scan_entry_t *e = &s_devices[idx];
    memcpy(e->bda, bda, ESP_BD_ADDR_LEN);
    if (name && name[0]) {
        strncpy(e->name, name, sizeof(e->name) - 1);
        e->name[sizeof(e->name) - 1] = '\0';
    } else {
        snprintf(e->name, sizeof(e->name), "%02X:%02X:%02X:%02X:%02X:%02X",
                 bda[0], bda[1], bda[2], bda[3], bda[4], bda[5]);
    }
    e->rssi = rssi;
    e->valid = true;
}

static void ring_clear(void)
{
    if (!s_ringbuf) {
        return;
    }
    if (s_ring_mutex) {
        xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    }
    size_t item_size;
    void *item;
    while ((item = xRingbufferReceiveUpTo(s_ringbuf, &item_size, 0, BT_RINGBUF_SIZE)) != NULL) {
        vRingbufferReturnItem(s_ringbuf, item);
    }
    if (s_ring_mutex) {
        xSemaphoreGive(s_ring_mutex);
    }
}

static esp_err_t ring_alloc(void)
{
    if (s_ringbuf) {
        return ESP_OK;
    }
    s_ringbuf = xRingbufferCreate(BT_RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
    if (!s_ringbuf) {
        ESP_LOGE(TAG, "A2DP ring alloc failed (%u bytes)", (unsigned)BT_RINGBUF_SIZE);
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "A2DP ring allocated %u bytes (heap free=%u)",
             (unsigned)BT_RINGBUF_SIZE, (unsigned)esp_get_free_heap_size());
    return ESP_OK;
}

static void ring_free(void)
{
    if (!s_ringbuf) {
        return;
    }
    if (s_ring_mutex) {
        xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    }
    RingbufHandle_t rb = s_ringbuf;
    s_ringbuf = NULL;
    if (s_ring_mutex) {
        xSemaphoreGive(s_ring_mutex);
    }
    vRingbufferDelete(rb);
    ESP_LOGI(TAG, "A2DP ring freed (heap free=%u)", (unsigned)esp_get_free_heap_size());
}

static void peer_save_nvs(void)
{
    if (!s_peer_valid) {
        return;
    }

    nvs_handle_t h;
    if (nvs_open(BT_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_blob(h, BT_NVS_KEY_PEER, s_peer_bda, ESP_BD_ADDR_LEN);
    nvs_set_str(h, BT_NVS_KEY_NAME, s_peer_name);
    nvs_commit(h);
    nvs_close(h);
}

static bool peer_load_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(BT_NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }

    size_t len = ESP_BD_ADDR_LEN;
    esp_err_t ret = nvs_get_blob(h, BT_NVS_KEY_PEER, s_peer_bda, &len);
    if (ret != ESP_OK || len != ESP_BD_ADDR_LEN) {
        nvs_close(h);
        return false;
    }

    size_t name_len = sizeof(s_peer_name);
    if (nvs_get_str(h, BT_NVS_KEY_NAME, s_peer_name, &name_len) != ESP_OK) {
        snprintf(s_peer_name, sizeof(s_peer_name), "%02X:%02X:%02X:%02X:%02X:%02X",
                 s_peer_bda[0], s_peer_bda[1], s_peer_bda[2],
                 s_peer_bda[3], s_peer_bda[4], s_peer_bda[5]);
    }
    nvs_close(h);
    s_peer_valid = true;
    return true;
}

static esp_err_t bt_stack_teardown(void);

static void reset_reconnect_backoff(void)
{
    s_reconnect_fails = 0;
    s_reconnect_delay_ms = BT_RECONNECT_DELAY_MS;
}

static void bump_reconnect_backoff(void)
{
    if (s_reconnect_fails < 255) {
        s_reconnect_fails++;
    }
}

static void advance_reconnect_delay(void)
{
    if (s_reconnect_delay_ms < BT_RECONNECT_DELAY_MAX_MS) {
        uint32_t next = s_reconnect_delay_ms * 2u;
        s_reconnect_delay_ms = (next > BT_RECONNECT_DELAY_MAX_MS)
                                   ? BT_RECONNECT_DELAY_MAX_MS
                                   : next;
    }
}

static void reconnect_task_fn(void *arg)
{
    (void)arg;
    uint32_t delay = s_reconnect_delay_ms;
    if (delay < BT_RECONNECT_DELAY_MS) {
        delay = BT_RECONNECT_DELAY_MS;
    }
    vTaskDelay(pdMS_TO_TICKS(delay));
    s_reconnect_task = NULL;

    if (s_abort_reconnect || s_user_disconnect || !s_peer_valid || !s_auto_reconnect || s_tearing_down) {
        vTaskDelete(NULL);
        return;
    }
    if (s_state == BT_A2DP_STATE_CONNECTED || s_state == BT_A2DP_STATE_CONNECTING) {
        vTaskDelete(NULL);
        return;
    }
    if (!s_inited) {
        /* bt_a2dp_init() takes s_init_mutex — re-check abort after reacquiring CPU. */
        if (s_abort_reconnect) {
            vTaskDelete(NULL);
            return;
        }
        ESP_LOGI(TAG, "Re-init BT stack for reconnect");
        if (bt_a2dp_init() != ESP_OK) {
            ESP_LOGW(TAG, "Reconnect init failed");
        }
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "Auto reconnecting to %s (attempt %u, delay %lums)",
             s_peer_name[0] ? s_peer_name : "saved peer",
             (unsigned)s_reconnect_fails,
             (unsigned long)delay);
    s_state = BT_A2DP_STATE_CONNECTING;
    esp_a2d_source_connect(s_peer_bda);
    vTaskDelete(NULL);
}

static void schedule_reconnect(void)
{
    if (s_reconnect_task || s_user_disconnect || !s_peer_valid || !s_auto_reconnect || s_tearing_down) {
        return;
    }
    s_abort_reconnect = false;
    xTaskCreate(reconnect_task_fn, "bt_reconn", 3072, NULL, 3, &s_reconnect_task);
}

static void reclaim_task_fn(void *arg)
{
    if (s_abort_reclaim) {
        s_reclaim_task = NULL;
        s_reclaim_busy = false;
        vTaskDelete(NULL);
        return;
    }

    bool do_reconn = ((uintptr_t)arg != 0);
    s_reclaim_busy = true;
    s_reclaim_task = NULL;
    cancel_reconnect();

    ESP_LOGI(TAG, "Reclaiming BT heap (before free=%u)", (unsigned)esp_get_free_heap_size());
    if (s_init_mutex && xSemaphoreTake(s_init_mutex, pdMS_TO_TICKS(5000)) == pdTRUE) {
        (void)bt_stack_teardown();
        xSemaphoreGive(s_init_mutex);
    } else {
        (void)bt_stack_teardown();
    }
    ESP_LOGI(TAG, "BT heap reclaimed (after free=%u)", (unsigned)esp_get_free_heap_size());
    s_reclaim_busy = false;

    if (do_reconn && !s_abort_reclaim && !s_user_disconnect && s_peer_valid && s_auto_reconnect && !s_tearing_down) {
        schedule_reconnect();
    }
    vTaskDelete(NULL);
}

static void schedule_reclaim(bool then_reconnect)
{
    if (s_reclaim_task || s_reclaim_busy || !s_inited || s_tearing_down) {
        return;
    }
    /* Bluedroid teardown must not run inside A2DP/GAP callbacks. */
    xTaskCreate(reclaim_task_fn, "bt_reclaim", 4096,
                (void *)(uintptr_t)(then_reconnect ? 1 : 0), 4, &s_reclaim_task);
}

static void bt_gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_BT_GAP_DISC_RES_EVT: {
        if (s_state != BT_A2DP_STATE_SCANNING) {
            break;
        }
        uint32_t cod = 0;
        int32_t rssi = -127;
        uint8_t *eir = NULL;
        char name[64] = {0};

        for (int i = 0; i < param->disc_res.num_prop; i++) {
            esp_bt_gap_dev_prop_t *p = param->disc_res.prop + i;
            switch (p->type) {
            case ESP_BT_GAP_DEV_PROP_COD:
                cod = *(uint32_t *)(p->val);
                break;
            case ESP_BT_GAP_DEV_PROP_RSSI:
                rssi = *(int8_t *)(p->val);
                break;
            case ESP_BT_GAP_DEV_PROP_EIR:
                eir = (uint8_t *)(p->val);
                break;
            case ESP_BT_GAP_DEV_PROP_BDNAME:
                if (p->len > 0 && p->len < sizeof(name)) {
                    memcpy(name, p->val, p->len);
                    name[p->len] = '\0';
                }
                break;
            default:
                break;
            }
        }

        if (!esp_bt_gap_is_valid_cod(cod) ||
            !(esp_bt_gap_get_cod_srvc(cod) & ESP_BT_COD_SRVC_RENDERING)) {
            break;
        }
        if (name[0] == '\0' && eir) {
            get_name_from_eir(eir, name, sizeof(name));
        }
        add_or_update_device(param->disc_res.bda, name, rssi);
        break;
    }
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STARTED) {
            ESP_LOGI(TAG, "Scan started");
        } else if (param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED) {
            ESP_LOGI(TAG, "Scan stopped, found %lu device(s)", (unsigned long)s_device_count);
            if (s_state == BT_A2DP_STATE_SCANNING) {
                s_state = BT_A2DP_STATE_IDLE;
            }
        }
        break;
    case ESP_BT_GAP_PIN_REQ_EVT:
        if (param->pin_req.min_16_digit) {
            esp_bt_pin_code_t pin_code = {0};
            esp_bt_gap_pin_reply(param->pin_req.bda, true, 16, pin_code);
        } else {
            esp_bt_pin_code_t pin_code = {'1', '2', '3', '4'};
            esp_bt_gap_pin_reply(param->pin_req.bda, true, 4, pin_code);
        }
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(param->cfm_req.bda, true);
        break;
    default:
        break;
    }
}

static void avrcp_post(bt_avrcp_cmd_t cmd, int32_t param)
{
    if (s_avrcp_cb) {
        s_avrcp_cb(cmd, param);
    }
}

static void bt_avrc_tg_set_supported_cmds(void)
{
    esp_avrc_psth_bit_mask_t cmd_mask = {0};
    const esp_avrc_pt_cmd_t cmds[] = {
        ESP_AVRC_PT_CMD_PLAY,
        ESP_AVRC_PT_CMD_PAUSE,
        ESP_AVRC_PT_CMD_STOP,
        ESP_AVRC_PT_CMD_FORWARD,
        ESP_AVRC_PT_CMD_BACKWARD,
        ESP_AVRC_PT_CMD_VOL_UP,
        ESP_AVRC_PT_CMD_VOL_DOWN,
    };
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &cmd_mask, cmds[i]);
    }
    esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD, &cmd_mask);
}

static void bt_av_hdl_avrc_tg_evt(uint16_t event, void *param)
{
    esp_avrc_tg_cb_param_t *rc = (esp_avrc_tg_cb_param_t *)param;

    switch (event) {
    case ESP_AVRC_TG_CONNECTION_STATE_EVT:
        ESP_LOGI(TAG, "AVRCP TG %s",
                 rc->conn_stat.connected ? "connected" : "disconnected");
        break;
    case ESP_AVRC_TG_PASSTHROUGH_CMD_EVT:
        if (rc->psth_cmd.key_state != ESP_AVRC_PT_CMD_STATE_PRESSED) {
            break;
        }
        ESP_LOGI(TAG, "AVRCP key 0x%02x", rc->psth_cmd.key_code);
        switch (rc->psth_cmd.key_code) {
        case ESP_AVRC_PT_CMD_PLAY:
        case ESP_AVRC_PT_CMD_PAUSE:
        case ESP_AVRC_PT_CMD_STOP:
            avrcp_post(BT_AVRCP_CMD_TOGGLE, 0);
            break;
        case ESP_AVRC_PT_CMD_FORWARD:
            avrcp_post(BT_AVRCP_CMD_NEXT, 0);
            break;
        case ESP_AVRC_PT_CMD_BACKWARD:
            avrcp_post(BT_AVRCP_CMD_PREV, 0);
            break;
        case ESP_AVRC_PT_CMD_VOL_UP:
            avrcp_post(BT_AVRCP_CMD_VOL_UP, 0);
            break;
        case ESP_AVRC_PT_CMD_VOL_DOWN:
            avrcp_post(BT_AVRCP_CMD_VOL_DOWN, 0);
            break;
        default:
            break;
        }
        break;
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT: {
        int pct = (rc->set_abs_vol.volume * 100) / 0x7f;
        avrcp_post(BT_AVRCP_CMD_ABS_VOL, pct);
        break;
    }
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
        if (rc->reg_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
            esp_avrc_rn_param_t rn_param = {
                .volume = (uint8_t)((s_volume_pct * 0x7f) / 100),
            };
            esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_VOLUME_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &rn_param);
        }
        break;
    case ESP_AVRC_TG_REMOTE_FEATURES_EVT:
#if defined(ESP_AVRC_TG_PROF_STATE_EVT)
    case ESP_AVRC_TG_PROF_STATE_EVT:
#endif
        break;
    default:
        break;
    }
}

static void bt_avrc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *param)
{
    bt_app_work_dispatch(bt_av_hdl_avrc_tg_evt, event, param, sizeof(*param), NULL);
}

static void bt_a2dp_media_start(void)
{
    if (s_media_started || s_media_start_pending || !bt_a2dp_is_connected()) {
        return;
    }
    /* Espressif A2DP source: CHECK_SRC_RDY then START only after ACK.
     * Sending both back-to-back causes "un-acked a2dp cmd" and headset drops. */
    s_media_start_pending = true;
    ESP_LOGI(TAG, "A2DP media CHECK_SRC_RDY");
    esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
}

static void bt_av_sm(uint16_t event, void *param)
{
    esp_a2d_cb_param_t *a2d = (esp_a2d_cb_param_t *)param;

    switch (event) {
    case ESP_A2D_CONNECTION_STATE_EVT:
        if (a2d->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED) {
            s_state = BT_A2DP_STATE_CONNECTED;
            memcpy(s_peer_bda, a2d->conn_stat.remote_bda, ESP_BD_ADDR_LEN);
            s_peer_valid = true;
            s_user_disconnect = false;
            s_media_started = false;
            s_media_start_pending = false;
            reset_reconnect_backoff();
            cancel_reconnect();
            cancel_reclaim();
            peer_save_nvs();
            ESP_LOGI(TAG, "Connected to %s", s_peer_name[0] ? s_peer_name : "headphone");
            if (s_conn_cb) {
                s_conn_cb(true);
            }
        } else if (a2d->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED) {
            s_state = BT_A2DP_STATE_DISCONNECTED;
            s_media_started = false;
            s_media_start_pending = false;
            ring_clear();
            /* During teardown the stack shutdown itself triggers this event —
             * don't re-enter conn_cb or schedule a second reclaim. */
            if (!s_tearing_down) {
                if (s_conn_cb) {
                    s_conn_cb(false);
                }
                bool reconn = !s_user_disconnect && s_auto_reconnect && s_peer_valid;
                if (reconn) {
                    /* Keep Bluedroid up and retry connect. Full tear-down +
                     * re-init on every fail burns ~35KB and fragments heap. */
                    bump_reconnect_backoff();
                    if (s_reconnect_fails > BT_RECONNECT_MAX_FAILS) {
                        ESP_LOGW(TAG, "Reconnect gave up after %u fails — reclaiming BT heap",
                                 (unsigned)s_reconnect_fails);
                        reset_reconnect_backoff();
                        schedule_reclaim(false);
                    } else if (s_inited) {
                        schedule_reconnect();
                        advance_reconnect_delay();
                    } else {
                        schedule_reclaim(true);
                        advance_reconnect_delay();
                    }
                } else {
                    reset_reconnect_backoff();
                    schedule_reclaim(false);
                }
            }
        } else if (a2d->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTING) {
            s_state = BT_A2DP_STATE_CONNECTING;
        }
        break;
    case ESP_A2D_AUDIO_STATE_EVT:
        if (a2d->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED) {
            s_media_started = true;
            s_media_start_pending = false;
            ESP_LOGI(TAG, "A2DP audio started");
        } else if (a2d->audio_stat.state == ESP_A2D_AUDIO_STATE_STOPPED ||
                   a2d->audio_stat.state == ESP_A2D_AUDIO_STATE_REMOTE_SUSPEND) {
            s_media_started = false;
            s_media_start_pending = false;
            ESP_LOGI(TAG, "A2DP audio stopped/suspend");
        }
        break;
    case ESP_A2D_MEDIA_CTRL_ACK_EVT:
        if (a2d->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY) {
            if (a2d->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS) {
                ESP_LOGI(TAG, "A2DP CHECK ok -> START");
                esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START);
            } else {
                ESP_LOGW(TAG, "A2DP CHECK failed status=%d",
                         (int)a2d->media_ctrl_stat.status);
                s_media_start_pending = false;
            }
        } else if (a2d->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_START) {
            s_media_start_pending = false;
            if (a2d->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS) {
                s_media_started = true;
                ESP_LOGI(TAG, "A2DP START ack ok");
            } else {
                ESP_LOGW(TAG, "A2DP START failed status=%d",
                         (int)a2d->media_ctrl_stat.status);
            }
        } else if (a2d->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_STOP) {
            s_media_started = false;
            s_media_start_pending = false;
        }
        break;
    default:
        break;
    }
}

static void bt_a2dp_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *param)
{
    bt_app_work_dispatch(bt_av_sm, event, param, sizeof(*param), NULL);
}

static int32_t bt_a2dp_data_cb(uint8_t *data, int32_t len)
{
    if (!data || len <= 0) {
        return 0;
    }

    size_t want = (size_t)len;
    size_t got_total = 0;

    while (got_total < want) {
        size_t item_size = 0;
        uint8_t *item = (uint8_t *)xRingbufferReceiveUpTo(s_ringbuf, &item_size, 0,
                                                         want - got_total);
        if (!item || item_size == 0) {
            break;
        }
        memcpy(data + got_total, item, item_size);
        got_total += item_size;
        vRingbufferReturnItem(s_ringbuf, item);
    }

    if (got_total < want) {
        memset(data + got_total, 0, want - got_total);
#if BT_RING_WATER_DEBUG
        s_ring_underruns++;
#endif
    }

#if BT_RING_WATER_DEBUG
    /* Sample water after drain — decode-slow vs RF-full diagnosis. */
    if (s_ringbuf && s_media_started) {
        size_t used = bt_ring_used_bytes();
        s_ring_samples++;
        if (used < s_ring_used_min) {
            s_ring_used_min = used;
        }
        if (used > s_ring_used_max) {
            s_ring_used_max = used;
        }
        if (used < BT_PREFILL_BYTES) {
            s_ring_below_prefill++;
        }
        if (used >= BT_RING_HIGH_WATER) {
            s_ring_high++;
        }

        int64_t now = esp_timer_get_time();
        if (s_ring_log_last_us == 0) {
            s_ring_log_last_us = now;
        } else if ((now - s_ring_log_last_us) >= BT_RING_LOG_INTERVAL_US) {
            uint32_t n = s_ring_samples ? s_ring_samples : 1;
            uint32_t pct_low = (s_ring_below_prefill * 100u) / n;
            uint32_t pct_high = (s_ring_high * 100u) / n;
            const char *hint = "ok";
            if (pct_low >= 30u || s_ring_underruns > 0) {
                hint = "decode slow? (optimize FLAC / downsample)";
            } else if (pct_high >= 50u) {
                hint = "RF congested? (lower SBC bitpool)";
            }
            ESP_LOGI(TAG,
                     "ring water used=%u/%u min=%u max=%u prefill=%u "
                     "low=%u%% high=%u%% underrun=%u | %s",
                     (unsigned)used,
                     (unsigned)BT_RINGBUF_SIZE,
                     (unsigned)(s_ring_used_min == SIZE_MAX ? 0 : s_ring_used_min),
                     (unsigned)s_ring_used_max,
                     (unsigned)BT_PREFILL_BYTES,
                     (unsigned)pct_low,
                     (unsigned)pct_high,
                     (unsigned)s_ring_underruns,
                     hint);
            s_ring_log_last_us = now;
            s_ring_samples = 0;
            s_ring_below_prefill = 0;
            s_ring_high = 0;
            s_ring_underruns = 0;
            s_ring_used_min = SIZE_MAX;
            s_ring_used_max = 0;
        }
    }
#endif

    return (int32_t)want;
}

static void bt_stack_up(uint16_t event, void *param)
{
    if (event != BT_STACK_UP_EVT) {
        return;
    }

    esp_bt_gap_set_device_name(BT_DEVICE_NAME);
    esp_bt_gap_register_callback(bt_gap_cb);

    esp_avrc_tg_init();
    esp_avrc_tg_register_callback(bt_avrc_tg_cb);
    bt_avrc_tg_set_supported_cmds();
    esp_avrc_rn_evt_cap_mask_t evt_set = {0};
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evt_set, ESP_AVRC_RN_VOLUME_CHANGE);
    esp_avrc_tg_set_rn_evt_cap(&evt_set);

    esp_a2d_source_init();
    esp_a2d_register_callback(bt_a2dp_cb);
    esp_a2d_source_register_data_callback(bt_a2dp_data_cb);
    esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
    s_state = BT_A2DP_STATE_IDLE;
    ESP_LOGI(TAG, "Bluetooth A2DP source ready");
    if (s_auto_reconnect && peer_load_nvs()) {
        s_user_disconnect = false;
        s_state = BT_A2DP_STATE_CONNECTING;
        ESP_LOGI(TAG, "Auto connect to saved %s", s_peer_name[0] ? s_peer_name : "peer");
        esp_a2d_source_connect(s_peer_bda);
    }
}

esp_err_t bt_a2dp_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }

    if (!s_init_mutex) {
        s_init_mutex = xSemaphoreCreateMutex();
        if (!s_init_mutex) {
            return ESP_ERR_NO_MEM;
        }
    }
    if (xSemaphoreTake(s_init_mutex, portMAX_DELAY) != pdTRUE) {
        return ESP_FAIL;
    }
    if (s_inited) {
        xSemaphoreGive(s_init_mutex);
        return ESP_OK;
    }

    esp_bt_controller_status_t ctrl_st = esp_bt_controller_get_status();
    esp_err_t ret = ESP_OK;

    if (ctrl_st == ESP_BT_CONTROLLER_STATUS_IDLE) {
#if !defined(CONFIG_BTDM_CTRL_MODE_BR_EDR_ONLY) && !defined(CONFIG_BTDM_CONTROLLER_MODE_BR_EDR_ONLY)
        ret = esp_bt_controller_mem_release(ESP_BT_MODE_BLE);
        if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "BLE mem release failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
#endif
    } else if (ctrl_st == ESP_BT_CONTROLLER_STATUS_ENABLED) {
        ESP_LOGI(TAG, "Bluetooth controller already enabled");
    }

    if (ctrl_st == ESP_BT_CONTROLLER_STATUS_IDLE) {
        esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
        ret = esp_bt_controller_init(&bt_cfg);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "controller init failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
        ret = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "controller enable failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
    } else if (ctrl_st == ESP_BT_CONTROLLER_STATUS_INITED) {
        ret = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT);
        if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "controller enable failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
    }

    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_UNINITIALIZED) {
        esp_bluedroid_config_t bluedroid_cfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
        ret = esp_bluedroid_init_with_cfg(&bluedroid_cfg);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "bluedroid init failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
    }
    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED) {
        ret = esp_bluedroid_enable();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "bluedroid enable failed: %s", esp_err_to_name(ret));
            xSemaphoreGive(s_init_mutex);
            return ret;
        }
    }

    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_IO;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof(uint8_t));
    esp_bt_pin_type_t pin_type = ESP_BT_PIN_TYPE_VARIABLE;
    esp_bt_pin_code_t pin_code;
    esp_bt_gap_set_pin(pin_type, 0, pin_code);

    s_play_abort = false;
    s_abort_reconnect = false;
    s_abort_reclaim = false;

    if (ring_alloc() != ESP_OK) {
        xSemaphoreGive(s_init_mutex);
        return ESP_ERR_NO_MEM;
    }
    if (!s_ring_mutex) {
        s_ring_mutex = xSemaphoreCreateMutex();
        if (!s_ring_mutex) {
            ring_free();
            xSemaphoreGive(s_init_mutex);
            return ESP_ERR_NO_MEM;
        }
    }

    bt_app_task_start_up();
    bt_app_work_dispatch(bt_stack_up, BT_STACK_UP_EVT, NULL, 0, NULL);

    s_inited = true;
    xSemaphoreGive(s_init_mutex);
    return ESP_OK;
}

static esp_err_t bt_stack_teardown(void)
{
    if (!s_inited &&
        esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE &&
        esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_UNINITIALIZED) {
        s_tearing_down = false;
        return ESP_OK;
    }

    s_tearing_down = true;
    s_media_started = false;
    s_media_start_pending = false;
    s_play_abort = true;
    ring_clear();

    /* Only issue a fresh disconnect when the link is still up (e.g. user
     * turned BT off).  When we arrive here via the natural disconnect path
     * the link is already gone — calling esp_a2d_source_disconnect again
     * would re-enter bt_av_sm, cascade cb→reclaim→assert. */
    if (s_state == BT_A2DP_STATE_CONNECTED && s_peer_valid
        && esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) {
        (void)esp_a2d_source_disconnect(s_peer_bda);
        vTaskDelay(pdMS_TO_TICKS(120));
    }

    s_state = BT_A2DP_STATE_IDLE;

    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) {
        (void)esp_a2d_source_deinit();
        (void)esp_avrc_tg_deinit();
    }

    /* Shut down bluedroid & controller BEFORE deleting the app task/queue.
     * Those subsystems may fire asynchronous callbacks through
     * bt_app_work_dispatch → xQueueSend — the queue must still be alive. */
    if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED) {
        (void)esp_bluedroid_disable();
    }
    if (esp_bluedroid_get_status() != ESP_BLUEDROID_STATUS_UNINITIALIZED) {
        (void)esp_bluedroid_deinit();
    }

    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED) {
        (void)esp_bt_controller_disable();
    }
    if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) {
        (void)esp_bt_controller_deinit();
    }

    bt_app_task_shut_down();

    ring_free();
    bt_a2dp_release_scan_results();

    s_inited = false;
    s_tearing_down = false;
    /* Keep s_peer_* so reconnect / connect_saved can bring the stack back. */
    return ESP_OK;
}

esp_err_t bt_a2dp_deinit(void)
{
    s_user_disconnect = true;
    s_tearing_down = true;
    cancel_reconnect();
    /* Wait for an in-flight reclaim instead of deleting it mid-teardown. */
    for (int i = 0; s_reclaim_busy && i < 200; i++) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    cancel_reclaim();

    if (!s_init_mutex) {
        return bt_stack_teardown();
    }
    if (xSemaphoreTake(s_init_mutex, portMAX_DELAY) != pdTRUE) {
        s_tearing_down = false;
        return ESP_FAIL;
    }
    esp_err_t ret = bt_stack_teardown();
    xSemaphoreGive(s_init_mutex);
    return ret;
}

bool bt_a2dp_is_ready(void)
{
    return s_inited;
}

bt_a2dp_state_t bt_a2dp_get_state(void)
{
    return s_state;
}

const char *bt_a2dp_state_text(void)
{
    switch (s_state) {
    case BT_A2DP_STATE_SCANNING: return "Scanning";
    case BT_A2DP_STATE_CONNECTING: return "Connecting";
    case BT_A2DP_STATE_CONNECTED: return "Connected";
    case BT_A2DP_STATE_DISCONNECTED: return "Disconnected";
    default: return "Idle";
    }
}

esp_err_t bt_a2dp_start_scan(void)
{
    if (!s_inited) {
        esp_err_t ir = bt_a2dp_init();
        if (ir != ESP_OK) {
            return ir;
        }
    }
    cancel_reclaim();
    if (!s_devices) {
        s_devices = (bt_scan_entry_t *)calloc(BT_A2DP_MAX_DEVICES, sizeof(*s_devices));
        if (!s_devices) {
            ESP_LOGE(TAG, "scan devices alloc failed");
            return ESP_ERR_NO_MEM;
        }
        ESP_LOGI(TAG, "scan devices allocated (%u x %u bytes)",
                 (unsigned)BT_A2DP_MAX_DEVICES, (unsigned)sizeof(*s_devices));
    }
    bt_a2dp_clear_scan_results();
    s_state = BT_A2DP_STATE_SCANNING;
    esp_err_t ret = esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 10, 0);
    if (ret != ESP_OK) {
        s_state = BT_A2DP_STATE_IDLE;
    }
    return ret;
}

esp_err_t bt_a2dp_stop_scan(void)
{
    if (s_state == BT_A2DP_STATE_SCANNING) {
        esp_bt_gap_cancel_discovery();
        s_state = BT_A2DP_STATE_IDLE;
    }
    return ESP_OK;
}

void bt_a2dp_clear_scan_results(void)
{
    s_device_count = 0;
    if (s_devices) {
        memset(s_devices, 0, BT_A2DP_MAX_DEVICES * sizeof(*s_devices));
    }
}

void bt_a2dp_release_scan_results(void)
{
    (void)bt_a2dp_stop_scan();
    if (s_devices) {
        free(s_devices);
        s_devices = NULL;
        ESP_LOGI(TAG, "scan devices freed (heap free=%u)",
                 (unsigned)esp_get_free_heap_size());
    }
    s_device_count = 0;
}

uint32_t bt_a2dp_device_count(void)
{
    return s_devices ? s_device_count : 0;
}

const char *bt_a2dp_device_name(uint32_t index)
{
    if (!s_devices || index >= s_device_count || !s_devices[index].valid) {
        return NULL;
    }
    return s_devices[index].name;
}

int32_t bt_a2dp_device_rssi(uint32_t index)
{
    if (!s_devices || index >= s_device_count || !s_devices[index].valid) {
        return -127;
    }
    return s_devices[index].rssi;
}

esp_err_t bt_a2dp_connect_device(uint32_t index)
{
    if (!s_devices || index >= s_device_count || !s_devices[index].valid) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_inited) {
        esp_err_t ir = bt_a2dp_init();
        if (ir != ESP_OK) {
            return ir;
        }
    }

    bt_a2dp_stop_scan();
    cancel_reconnect();
    cancel_reclaim();
    s_user_disconnect = false;
    strncpy(s_peer_name, s_devices[index].name, sizeof(s_peer_name) - 1);
    s_peer_name[sizeof(s_peer_name) - 1] = '\0';
    memcpy(s_peer_bda, s_devices[index].bda, ESP_BD_ADDR_LEN);
    s_peer_valid = true;
    s_state = BT_A2DP_STATE_CONNECTING;
    return esp_a2d_source_connect(s_peer_bda);
}

esp_err_t bt_a2dp_connect_saved(void)
{
    if (!s_peer_valid && !peer_load_nvs()) {
        return ESP_ERR_NOT_FOUND;
    }
    if (!s_inited) {
        esp_err_t ir = bt_a2dp_init();
        if (ir != ESP_OK) {
            return ir;
        }
    }
    if (bt_a2dp_is_connected() || s_state == BT_A2DP_STATE_CONNECTING) {
        return ESP_OK;
    }

    cancel_reconnect();
    cancel_reclaim();
    s_user_disconnect = false;
    s_state = BT_A2DP_STATE_CONNECTING;
    ESP_LOGI(TAG, "Connecting to saved %s", s_peer_name[0] ? s_peer_name : "peer");
    return esp_a2d_source_connect(s_peer_bda);
}

void bt_a2dp_set_auto_reconnect(bool enable)
{
    s_auto_reconnect = enable;
    if (!enable) {
        cancel_reconnect();
    }
}

bool bt_a2dp_has_saved_peer(void)
{
    if (s_peer_valid) {
        return true;
    }
    return peer_load_nvs();
}

esp_err_t bt_a2dp_disconnect(void)
{
    s_user_disconnect = true;
    cancel_reconnect();
    bt_a2dp_stop_play();
    if (!s_inited || !s_peer_valid) {
        /* Stack may already be down after reclaim — still free what we can. */
        if (s_inited) {
            schedule_reclaim(false);
        }
        return ESP_ERR_INVALID_STATE;
    }
    return esp_a2d_source_disconnect(s_peer_bda);
}

bool bt_a2dp_is_connected(void)
{
    return s_state == BT_A2DP_STATE_CONNECTED;
}

const char *bt_a2dp_connected_name(void)
{
    return s_peer_valid ? s_peer_name : NULL;
}

static size_t bt_ring_free_bytes(void)
{
    if (!s_ringbuf) {
        return 0;
    }
    return xRingbufferGetCurFreeSize(s_ringbuf);
}

static void bt_punch_sbc_hole(void)
{
    /* After heavy decoder mallocs the heap is fragmented: free≈8KB but
     * largest_block≈3.5KB. Allocate+free a 5KB block so Bluedroid's SBC
     * Tx buffer (4112B) can succeed. */
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    if (largest >= BT_SBC_HOLE_BYTES) {
        void *hole = malloc(BT_SBC_HOLE_BYTES);
        if (hole) {
            free(hole);
        }
    } else if (largest >= 4112) {
        void *hole = malloc(largest > 4112 ? 4112 : largest);
        if (hole) {
            free(hole);
        }
    }
}

void bt_a2dp_begin_play(void)
{
    s_play_abort = false;
    if (ring_alloc() != ESP_OK) {
        s_play_abort = true;
        ESP_LOGE(TAG, "BT play start: ring alloc failed");
        return;
    }
    ring_clear();
    /* Media starts after write_pcm pre-fills the ring (avoids silence gaps). */
    s_media_started = false;
    s_media_start_pending = false;
#if BT_RING_WATER_DEBUG
    s_ring_log_last_us = 0;
    s_ring_samples = 0;
    s_ring_below_prefill = 0;
    s_ring_high = 0;
    s_ring_underruns = 0;
    s_ring_used_min = SIZE_MAX;
    s_ring_used_max = 0;
#endif
    bt_punch_sbc_hole();
    ESP_LOGI(TAG, "BT play start: heap=%lu all_big=%lu dma=%lu dma_big=%lu min=%lu",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_DMA),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_DMA),
             (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
}

void bt_a2dp_stop_play(void)
{
    s_play_abort = true;
    s_media_start_pending = false;
    if (s_media_started) {
        esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_STOP);
        s_media_started = false;
    }
    ring_clear();
}

bool bt_a2dp_play_aborted(void)
{
    return s_play_abort;
}

static size_t bt_ring_used_bytes(void)
{
    if (!s_ringbuf) {
        return 0;
    }
    size_t free_sz = xRingbufferGetCurFreeSize(s_ringbuf);
    if (free_sz >= BT_RINGBUF_SIZE) {
        return 0;
    }
    return BT_RINGBUF_SIZE - free_sz;
}

esp_err_t bt_a2dp_write_pcm(const void *data, size_t len, uint32_t timeout_ms)
{
    if (!data || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!bt_a2dp_is_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_play_abort) {
        return ESP_ERR_INVALID_STATE;
    }

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    size_t sent = 0;
    const uint8_t *src = data;

    /* Do not stall the decoder for heap checks — A2DP data_cb pads silence
     * when the ring underruns, which is worse than a rare SBC malloc fail. */

    while (sent < len) {
        if (s_play_abort) {
            return ESP_ERR_INVALID_STATE;
        }

        TickType_t now = xTaskGetTickCount();
        TickType_t remain = (deadline > now) ? (deadline - now) : 0;
        if (remain == 0) {
            return ESP_ERR_TIMEOUT;
        }

        /* Chunk up to 1KB per send — 16KB ring allows fewer round-trips. */
        size_t chunk = len - sent;
        if (chunk > 1024) {
            chunk = 1024;
        }

        while (bt_ring_free_bytes() < chunk && !s_play_abort) {
            /* Ring full before prefill: must start media or we deadlock (no drain). */
            if (!s_media_started && !s_media_start_pending) {
                bt_a2dp_media_start();
            }
            now = xTaskGetTickCount();
            if (now >= deadline) {
                return ESP_ERR_TIMEOUT;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (s_play_abort) {
            return ESP_ERR_INVALID_STATE;
        }

        size_t ring_free = bt_ring_free_bytes();
        if (chunk > ring_free) {
            chunk = ring_free;
        }
        if (chunk == 0) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        /* Apply volume scaling (was in data_cb — now in decoder context). */
        const void *send_ptr;
        int16_t vol_buf[512];
        if (s_volume_pct < 100) {
            size_t samples = chunk / sizeof(int16_t);
            if (samples > 512) samples = 512;
            memcpy(vol_buf, src + sent, samples * sizeof(int16_t));
            for (size_t i = 0; i < samples; i++) {
                vol_buf[i] = (int16_t)((vol_buf[i] * s_volume_pct) / 100);
            }
            send_ptr = vol_buf;
            chunk = samples * sizeof(int16_t);
        } else {
            send_ptr = src + sent;
        }

        BaseType_t ok = xRingbufferSend(s_ringbuf, send_ptr, chunk, 0);
        if (ok != pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        sent += chunk;

        /* Start A2DP only after the ring has enough PCM to avoid silence gaps. */
        if (!s_media_started && !s_media_start_pending &&
            bt_ring_used_bytes() >= BT_PREFILL_BYTES) {
            bt_punch_sbc_hole();
            bt_a2dp_media_start();
        }
    }

    /* If the whole write fit but prefill not reached yet (tiny first frames),
     * start anyway so we don't stall forever on short tracks. */
    if (!s_media_started && bt_ring_used_bytes() > 0) {
        /* Keep buffering until prefill unless this write timed out path —
         * next write will continue filling. */
    }

    return ESP_OK;
}

esp_err_t bt_a2dp_finish_play(void)
{
    vTaskDelay(pdMS_TO_TICKS(120));
    return ESP_OK;
}

void bt_a2dp_set_volume_pct(int pct)
{
    if (pct < 0) {
        pct = 0;
    } else if (pct > 100) {
        pct = 100;
    }
    s_volume_pct = pct;
}

void bt_a2dp_set_avrcp_cb(bt_avrcp_cmd_cb_t cb)
{
    s_avrcp_cb = cb;
}

void bt_a2dp_set_conn_cb(bt_a2dp_conn_cb_t cb)
{
    s_conn_cb = cb;
}
