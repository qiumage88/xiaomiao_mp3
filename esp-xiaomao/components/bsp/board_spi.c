#include "board_spi.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "board_spi";

static spi_device_handle_t s_tft_spi;
static SemaphoreHandle_t s_spi_mutex;
static bool s_bus_ready;

esp_err_t board_spi_bus_init(void)
{
    if (s_bus_ready) {
        return ESP_OK;
    }

    if (!s_spi_mutex) {
        s_spi_mutex = xSemaphoreCreateMutex();
        if (!s_spi_mutex) {
            return ESP_ERR_NO_MEM;
        }
    }

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = XIAOMIAO_PIN_SPI_MOSI,
        .miso_io_num = XIAOMIAO_PIN_SPI_MISO,
        .sclk_io_num = XIAOMIAO_PIN_SPI_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = XIAOMIAO_TFT_WIDTH * XIAOMIAO_TFT_HEIGHT * 2,
    };

    esp_err_t ret = spi_bus_initialize(XIAOMIAO_SPI_HOST, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (ret == ESP_ERR_INVALID_STATE) {
        ret = ESP_OK;
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI2 bus init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_bus_ready = true;
    ESP_LOGI(TAG, "SPI2 bus ready (SCK=%d MOSI=%d MISO=%d)",
             XIAOMIAO_PIN_SPI_SCK, XIAOMIAO_PIN_SPI_MOSI, XIAOMIAO_PIN_SPI_MISO);
    return ESP_OK;
}

void board_spi_lock(void)
{
    if (s_spi_mutex) {
        xSemaphoreTake(s_spi_mutex, portMAX_DELAY);
    }
}

void board_spi_unlock(void)
{
    if (s_spi_mutex) {
        xSemaphoreGive(s_spi_mutex);
    }
}

void board_spi_prepare_sd(void)
{
    gpio_set_level(XIAOMIAO_PIN_TFT_CS, 1);
    gpio_set_level(XIAOMIAO_PIN_SD_CS, 1);
}

esp_err_t board_spi_init_tft(void)
{
    ESP_ERROR_CHECK(board_spi_bus_init());

    if (s_tft_spi) {
        return ESP_OK;
    }

    spi_device_interface_config_t tft_cfg = {
        .clock_speed_hz = 26 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = XIAOMIAO_PIN_TFT_CS,
        .queue_size = 4,
        .flags = SPI_DEVICE_NO_DUMMY,
    };
    esp_err_t ret = spi_bus_add_device(XIAOMIAO_SPI_HOST, &tft_cfg, &s_tft_spi);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "TFT SPI device add failed: %s", esp_err_to_name(ret));
        return ret;
    }

    gpio_config_t dc_cfg = {
        .pin_bit_mask = 1ULL << XIAOMIAO_PIN_TFT_DC,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&dc_cfg);

    ESP_LOGI(TAG, "TFT SPI device ready");
    return ESP_OK;
}

spi_device_handle_t board_spi_get_tft(void)
{
    return s_tft_spi;
}
