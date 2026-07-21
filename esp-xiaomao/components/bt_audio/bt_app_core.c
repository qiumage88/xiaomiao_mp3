#include "bt_app_core.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static QueueHandle_t s_bt_app_task_queue;
static TaskHandle_t s_bt_app_task_handle;

static bool bt_app_send_msg(bt_app_msg_t *msg)
{
    if (!msg || !s_bt_app_task_queue) {
        return false;
    }
    return pdTRUE == xQueueSend(s_bt_app_task_queue, msg, 10 / portTICK_PERIOD_MS);
}

static void bt_app_work_dispatched(bt_app_msg_t *msg)
{
    if (msg && msg->cb) {
        msg->cb(msg->event, msg->param);
    }
}

static void bt_app_task_handler(void *arg)
{
    bt_app_msg_t msg;

    for (;;) {
        if (pdTRUE == xQueueReceive(s_bt_app_task_queue, &msg, portMAX_DELAY)) {
            if (msg.sig == BT_APP_SIG_WORK_DISPATCH) {
                bt_app_work_dispatched(&msg);
            }
            if (msg.param) {
                free(msg.param);
            }
        }
    }
}

bool bt_app_work_dispatch(bt_app_cb_t p_cback, uint16_t event, void *p_params,
                          int param_len, bt_app_copy_cb_t p_copy_cback)
{
    bt_app_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.sig = BT_APP_SIG_WORK_DISPATCH;
    msg.event = event;
    msg.cb = p_cback;

    if (param_len == 0) {
        return bt_app_send_msg(&msg);
    }
    if (p_params && param_len > 0) {
        msg.param = malloc(param_len);
        if (!msg.param) {
            return false;
        }
        memcpy(msg.param, p_params, param_len);
        if (p_copy_cback) {
            p_copy_cback(msg.param, p_params, param_len);
        }
        return bt_app_send_msg(&msg);
    }
    return false;
}

void bt_app_task_start_up(void)
{
    if (s_bt_app_task_queue) {
        return;
    }
    s_bt_app_task_queue = xQueueCreate(10, sizeof(bt_app_msg_t));
    xTaskCreate(bt_app_task_handler, "BtAppTask", 3072, NULL, 10, &s_bt_app_task_handle);
}

void bt_app_task_shut_down(void)
{
    if (s_bt_app_task_handle) {
        vTaskDelete(s_bt_app_task_handle);
        s_bt_app_task_handle = NULL;
    }
    if (s_bt_app_task_queue) {
        /* Drain any remaining messages — each may hold a malloc'd param. */
        bt_app_msg_t msg;
        while (xQueueReceive(s_bt_app_task_queue, &msg, 0) == pdTRUE) {
            if (msg.param) {
                free(msg.param);
            }
        }
        vQueueDelete(s_bt_app_task_queue);
        s_bt_app_task_queue = NULL;
    }
}
