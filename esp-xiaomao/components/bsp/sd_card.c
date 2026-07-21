#include "sd_card.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "board_spi.h"
#include "driver/sdspi_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sd_io.h"
#include "sdmmc_cmd.h"
#include "xiaomiao_board.h"

static const char *TAG = "sd_card";

static sdmmc_card_t *s_card;

static esp_err_t sd_card_set_run_speed(void)
{
    if (!s_card || !s_card->host.set_card_clk) {
        return ESP_ERR_INVALID_STATE;
    }

    s_card->host.max_freq_khz = XIAOMIAO_SD_RUN_FREQ_KHZ;
    s_card->max_freq_khz = XIAOMIAO_SD_RUN_FREQ_KHZ;

    esp_err_t ret = s_card->host.set_card_clk(s_card->host.slot, XIAOMIAO_SD_RUN_FREQ_KHZ);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD set clock %d kHz failed: %s",
                 XIAOMIAO_SD_RUN_FREQ_KHZ, esp_err_to_name(ret));
        return ret;
    }

    if (s_card->host.get_real_freq) {
        s_card->host.get_real_freq(s_card->host.slot, &s_card->real_freq_khz);
        ESP_LOGI(TAG, "SD speed: init=%d kHz, run=%d kHz (actual %d kHz)",
                 XIAOMIAO_SD_INIT_FREQ_KHZ, XIAOMIAO_SD_RUN_FREQ_KHZ, s_card->real_freq_khz);
    } else {
        ESP_LOGI(TAG, "SD speed: init=%d kHz, run=%d kHz",
                 XIAOMIAO_SD_INIT_FREQ_KHZ, XIAOMIAO_SD_RUN_FREQ_KHZ);
    }
    return ESP_OK;
}

static bool ends_with_wav(const char *name)
{
    size_t len = strlen(name);
    if (len < 4) {
        return false;
    }
    const char *ext = name + len - 4;
    return (strcasecmp(ext, ".wav") == 0);
}

esp_err_t sd_card_init(void)
{
    gpio_config_t cs_cfg = {
        .pin_bit_mask = (1ULL << XIAOMIAO_PIN_TFT_CS) | (1ULL << XIAOMIAO_PIN_SD_CS),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&cs_cfg);
    gpio_set_level(XIAOMIAO_PIN_TFT_CS, 1);
    gpio_set_level(XIAOMIAO_PIN_SD_CS, 1);

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 6,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = XIAOMIAO_SPI_HOST;
    host.max_freq_khz = XIAOMIAO_SD_INIT_FREQ_KHZ;
    host.command_timeout_ms = 5000;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = XIAOMIAO_PIN_SD_CS;
    slot_cfg.host_id = XIAOMIAO_SPI_HOST;
    slot_cfg.gpio_cd = SDSPI_SLOT_NO_CD;
    slot_cfg.gpio_wp = SDSPI_SLOT_NO_WP;

    ESP_LOGI(TAG, "Mounting SD on SPI2 CS=%d at %d kHz...",
             XIAOMIAO_PIN_SD_CS, XIAOMIAO_SD_INIT_FREQ_KHZ);
    esp_err_t ret = esp_vfs_fat_sdspi_mount(XIAOMIAO_SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = sd_card_set_run_speed();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "SD speed switch failed, keeping init speed");
    }

    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD mounted at %s", XIAOMIAO_SD_MOUNT_POINT);
    return ESP_OK;
}

bool sd_card_is_mounted(void)
{
    return s_card != NULL;
}

esp_err_t sd_card_list_root(void)
{
    DIR *dir = sd_io_opendir(XIAOMIAO_SD_MOUNT_POINT);
    if (!dir) {
        ESP_LOGE(TAG, "Cannot open %s", XIAOMIAO_SD_MOUNT_POINT);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "SD root files:");
    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL) {
        ESP_LOGI(TAG, "  %s", entry->d_name);
    }
    sd_io_closedir(dir);
    return ESP_OK;
}

esp_err_t sd_card_find_wav(char *out_path, size_t out_len)
{
    const char *preferred = XIAOMIAO_SD_MOUNT_POINT "/test.wav";
    struct stat st;
    if (sd_io_stat(preferred, &st) == 0 && st.st_size > 44) {
        snprintf(out_path, out_len, "%s", preferred);
        ESP_LOGI(TAG, "Found preferred WAV: %s (%ld bytes)", out_path, (long)st.st_size);
        return ESP_OK;
    }

    DIR *dir = sd_io_opendir(XIAOMIAO_SD_MOUNT_POINT);
    if (!dir) {
        return ESP_FAIL;
    }

    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (!ends_with_wav(entry->d_name)) {
            continue;
        }

        snprintf(out_path, out_len, "%s/%s", XIAOMIAO_SD_MOUNT_POINT, entry->d_name);
        if (sd_io_stat(out_path, &st) == 0 && st.st_size > 44) {
            ESP_LOGI(TAG, "Found WAV: %s (%ld bytes)", out_path, (long)st.st_size);
            sd_io_closedir(dir);
            return ESP_OK;
        }
    }

    sd_io_closedir(dir);
    ESP_LOGW(TAG, "No WAV file found under %s", XIAOMIAO_SD_MOUNT_POINT);
    return ESP_ERR_NOT_FOUND;
}
