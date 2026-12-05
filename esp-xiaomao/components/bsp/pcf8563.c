#include "pcf8563.h"

#include "board_i2c.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "pcf8563";

#define PCF8563_ADDR_7BIT   0x51
#define PCF8563_REG_CTRL1   0x00
#define PCF8563_REG_CTRL2   0x01
#define PCF8563_REG_SECONDS 0x02
#define PCF8563_VL_BIT      0x80

static i2c_master_dev_handle_t s_dev;
static bool s_present;

static uint8_t bcd_to_bin(uint8_t v)
{
    return (uint8_t)(((v >> 4) * 10) + (v & 0x0F));
}

static uint8_t bin_to_bcd(uint8_t v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static esp_err_t pcf_write(const uint8_t *data, size_t len)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_transmit(s_dev, data, len, 200);
}

static esp_err_t pcf_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return pcf_write(buf, sizeof(buf));
}

static esp_err_t pcf_read_regs(uint8_t reg, uint8_t *out, size_t len)
{
    if (!s_dev || !out || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit_receive(s_dev, &reg, 1, out, len, 200);
}

esp_err_t pcf8563_init(void)
{
    s_present = false;
    s_dev = NULL;

    esp_err_t err = board_i2c_add_device(PCF8563_ADDR_7BIT, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "add device failed: %s", esp_err_to_name(err));
        return err;
    }

    uint8_t ctrl1 = 0;
    err = pcf_read_regs(PCF8563_REG_CTRL1, &ctrl1, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no ACK (module missing?): %s", esp_err_to_name(err));
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
        return err;
    }

    err = pcf_write_reg(PCF8563_REG_CTRL1, 0x00);
    if (err != ESP_OK) {
        return err;
    }
    err = pcf_write_reg(PCF8563_REG_CTRL2, 0x00);
    if (err != ESP_OK) {
        return err;
    }

    s_present = true;
    ESP_LOGI(TAG, "PCF8563T ready (ctrl1=0x%02x)", ctrl1);
    return ESP_OK;
}

bool pcf8563_is_present(void)
{
    return s_present;
}

esp_err_t pcf8563_get_time(struct tm *out)
{
    if (!out || !s_present || !s_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t raw[7];
    esp_err_t err = pcf_read_regs(PCF8563_REG_SECONDS, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }

    if (raw[0] & PCF8563_VL_BIT) {
        ESP_LOGW(TAG, "VL bit set - clock integrity lost (battery?)");
        return ESP_ERR_INVALID_RESPONSE;
    }

    memset(out, 0, sizeof(*out));
    out->tm_sec = bcd_to_bin(raw[0] & 0x7F);
    out->tm_min = bcd_to_bin(raw[1] & 0x7F);
    out->tm_hour = bcd_to_bin(raw[2] & 0x3F);
    out->tm_mday = bcd_to_bin(raw[3] & 0x3F);
    out->tm_wday = (raw[4] & 0x07);
    out->tm_mon = bcd_to_bin(raw[5] & 0x1F) - 1;
    out->tm_year = bcd_to_bin(raw[6]) + 100;
    out->tm_isdst = -1;
    return ESP_OK;
}

esp_err_t pcf8563_set_time(const struct tm *in)
{
    if (!in || !s_present || !s_dev) {
        return ESP_ERR_INVALID_STATE;
    }

    int year = in->tm_year + 1900;
    uint8_t yy = (uint8_t)(year % 100);
    uint8_t mon = (uint8_t)(in->tm_mon + 1);
    uint8_t wday = (uint8_t)(in->tm_wday & 0x07);

    uint8_t buf[8];
    buf[0] = PCF8563_REG_SECONDS;
    buf[1] = bin_to_bcd((uint8_t)in->tm_sec) & 0x7F;
    buf[2] = bin_to_bcd((uint8_t)in->tm_min) & 0x7F;
    buf[3] = bin_to_bcd((uint8_t)in->tm_hour) & 0x3F;
    buf[4] = bin_to_bcd((uint8_t)in->tm_mday) & 0x3F;
    buf[5] = wday & 0x07;
    buf[6] = bin_to_bcd(mon) & 0x1F;
    buf[7] = bin_to_bcd(yy);

    return pcf_write(buf, sizeof(buf));
}
