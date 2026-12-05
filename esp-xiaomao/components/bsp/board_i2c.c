#include "board_i2c.h"

#include "esp_log.h"
#include "xiaomiao_board.h"

static const char *TAG = "board_i2c";

static i2c_master_bus_handle_t s_bus;
static bool s_ready;

esp_err_t board_i2c_init(void)
{
    if (s_ready && s_bus) {
        return ESP_OK;
    }

    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = XIAOMIAO_PIN_I2C_SDA,
        .scl_io_num = XIAOMIAO_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };

    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c bus init failed: %s", esp_err_to_name(err));
        s_bus = NULL;
        s_ready = false;
        return err;
    }

    s_ready = true;
    ESP_LOGI(TAG, "I2C0 ready (SDA=%d SCL=%d)", XIAOMIAO_PIN_I2C_SDA, XIAOMIAO_PIN_I2C_SCL);
    return ESP_OK;
}

i2c_master_bus_handle_t board_i2c_bus(void)
{
    return s_ready ? s_bus : NULL;
}

esp_err_t board_i2c_add_device(uint8_t addr_7bit, i2c_master_dev_handle_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t err = board_i2c_init();
    if (err != ESP_OK) {
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr_7bit,
        .scl_speed_hz = 100000,
    };
    return i2c_master_bus_add_device(s_bus, &dev_cfg, out);
}
