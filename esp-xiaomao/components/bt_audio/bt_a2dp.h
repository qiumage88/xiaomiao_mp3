#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define BT_A2DP_MAX_DEVICES 8

typedef enum {
    BT_A2DP_STATE_IDLE = 0,
    BT_A2DP_STATE_SCANNING,
    BT_A2DP_STATE_CONNECTING,
    BT_A2DP_STATE_CONNECTED,
    BT_A2DP_STATE_DISCONNECTED,
} bt_a2dp_state_t;

esp_err_t bt_a2dp_init(void);
esp_err_t bt_a2dp_deinit(void);
bool bt_a2dp_is_ready(void);

bt_a2dp_state_t bt_a2dp_get_state(void);
const char *bt_a2dp_state_text(void);

esp_err_t bt_a2dp_start_scan(void);
esp_err_t bt_a2dp_stop_scan(void);
void bt_a2dp_clear_scan_results(void);
/** Free scan result table (call when leaving settings). */
void bt_a2dp_release_scan_results(void);

uint32_t bt_a2dp_device_count(void);
const char *bt_a2dp_device_name(uint32_t index);
int32_t bt_a2dp_device_rssi(uint32_t index);

esp_err_t bt_a2dp_connect_device(uint32_t index);
esp_err_t bt_a2dp_connect_saved(void);
void bt_a2dp_set_auto_reconnect(bool enable);
bool bt_a2dp_has_saved_peer(void);
esp_err_t bt_a2dp_disconnect(void);
bool bt_a2dp_is_connected(void);
const char *bt_a2dp_connected_name(void);

void bt_a2dp_begin_play(void);
void bt_a2dp_stop_play(void);
bool bt_a2dp_play_aborted(void);
esp_err_t bt_a2dp_write_pcm(const void *data, size_t len, uint32_t timeout_ms);
esp_err_t bt_a2dp_finish_play(void);

void bt_a2dp_set_volume_pct(int pct);

typedef enum {
    BT_AVRCP_CMD_TOGGLE = 0,
    BT_AVRCP_CMD_NEXT,
    BT_AVRCP_CMD_PREV,
    BT_AVRCP_CMD_VOL_UP,
    BT_AVRCP_CMD_VOL_DOWN,
    BT_AVRCP_CMD_ABS_VOL,
} bt_avrcp_cmd_t;

typedef void (*bt_avrcp_cmd_cb_t)(bt_avrcp_cmd_t cmd, int32_t param);
typedef void (*bt_a2dp_conn_cb_t)(bool connected);

void bt_a2dp_set_avrcp_cb(bt_avrcp_cmd_cb_t cb);
void bt_a2dp_set_conn_cb(bt_a2dp_conn_cb_t cb);
