/**
 * @file       i2s_pcm5102.c
 * @brief      PCM5102 I2S DAC audio output driver.
 */
#include "i2s_pcm5102.h"

#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "xiaomiao_board.h"

static const char *s_tag = "pcm5102";

#define PCM5102_IO_BUF_SIZE            2048
#define PCM5102_FLUSH_BATCH_SAMPLES    128
#define PCM5102_DMA_DESC_NUM           8
#define PCM5102_DMA_FRAME_NUM          512
#define PCM5102_DEFAULT_VOLUME_PCT     80
#define PCM5102_FLUSH_TIMEOUT_MS       1000
#define PCM5102_SAMPLE_RATE_MIN        8000
#define PCM5102_SAMPLE_RATE_MAX        96000
#define PCM5102_SILENCE_BUF_SIZE       128
#define PCM5102_PRIME_TIMEOUT_MS       500
#define PCM5102_FLUSH_DURATION_MS      100

static i2s_chan_handle_t s_tx_chan;
static uint32_t s_sample_rate = XIAOMIAO_I2S_SAMPLE_RATE;
static volatile bool s_play_abort;
static volatile bool s_chan_enabled;
static int s_volume_pct = PCM5102_DEFAULT_VOLUME_PCT;
/** Volume / write scratch — static so it never fights FLAC heap. */
static uint8_t s_io_buf_storage[PCM5102_IO_BUF_SIZE];
static uint8_t *s_io_buf = s_io_buf_storage;

static void pcm5102_play_bufs_free(void)
{
    /* Static buffer: keep pointer valid for the next begin_play. */
    s_io_buf = s_io_buf_storage;
}

static esp_err_t pcm5102_play_bufs_alloc(void)
{
    s_io_buf = s_io_buf_storage;
    return ESP_OK;
}

static esp_err_t pcm5102_write_all(const void *data, size_t len, uint32_t timeout_ms)
{
    const uint8_t *src = data;
    size_t remaining = len;

    while (remaining > 0) {
        if (s_play_abort) {
            return ESP_ERR_INVALID_STATE;
        }

        size_t chunk = remaining > PCM5102_IO_BUF_SIZE ? PCM5102_IO_BUF_SIZE : remaining;
        const void *out = src;

        if (s_volume_pct < 100 && chunk >= sizeof(int16_t)) {
            if (!s_io_buf) {
                return ESP_ERR_INVALID_STATE;
            }
            memcpy(s_io_buf, src, chunk);
            int16_t *samples = (int16_t *)s_io_buf;
            size_t count = chunk / sizeof(int16_t);
            for (size_t i = 0; i < count; i++) {
                samples[i] = (int16_t)((samples[i] * s_volume_pct) / 100);
            }
            out = s_io_buf;
        }

        size_t written = 0;
        esp_err_t ret = i2s_channel_write(s_tx_chan, out, chunk, &written, pdMS_TO_TICKS(timeout_ms));
        if (ret != ESP_OK) {
            ESP_LOGE(s_tag, "i2s write failed: %s", esp_err_to_name(ret));
            return ret;
        }
        if (written == 0) {
            ESP_LOGE(s_tag, "i2s write timeout, remaining=%u", (unsigned)remaining);
            return ESP_ERR_TIMEOUT;
        }
        src += written;
        remaining -= written;
    }
    return ESP_OK;
}

static esp_err_t pcm5102_flush_silence(int duration_ms)
{
    int16_t silence[PCM5102_FLUSH_BATCH_SAMPLES * 2];
    memset(silence, 0, sizeof(silence));
    int frames = (s_sample_rate * duration_ms) / 1000;
    while (frames > 0) {
        int batch = frames > PCM5102_FLUSH_BATCH_SAMPLES ? PCM5102_FLUSH_BATCH_SAMPLES : frames;
        esp_err_t ret = pcm5102_write_all(silence, batch * sizeof(int16_t) * 2, PCM5102_FLUSH_TIMEOUT_MS);
        if (ret != ESP_OK) {
            return ret;
        }
        frames -= batch;
    }
    return ESP_OK;
}

static esp_err_t pcm5102_set_sample_rate(uint32_t sample_rate)
{
    if (!s_tx_chan) {
        return ESP_ERR_INVALID_STATE;
    }
    if (sample_rate < PCM5102_SAMPLE_RATE_MIN || sample_rate > PCM5102_SAMPLE_RATE_MAX) {
        ESP_LOGE(s_tag, "Unsupported sample rate: %lu", (unsigned long)sample_rate);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (sample_rate == s_sample_rate) {
        return ESP_OK;
    }

    if (s_chan_enabled) {
        i2s_channel_disable(s_tx_chan);
        s_chan_enabled = false;
    }

    i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
    clk_cfg.clk_src = I2S_CLK_SRC_APLL;
    esp_err_t ret = i2s_channel_reconfig_std_clock(s_tx_chan, &clk_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(s_tag, "i2s reconfig clock failed: %s", esp_err_to_name(ret));
        i2s_channel_enable(s_tx_chan);
        s_chan_enabled = true;
        return ret;
    }

    ret = i2s_channel_enable(s_tx_chan);
    if (ret != ESP_OK) {
        ESP_LOGE(s_tag, "i2s enable failed: %s", esp_err_to_name(ret));
        return ret;
    }
    s_chan_enabled = true;

    s_sample_rate = sample_rate;
    ESP_LOGI(s_tag, "I2S sample rate -> %lu Hz", (unsigned long)s_sample_rate);
    return ESP_OK;
}

esp_err_t pcm5102_init(void)
{
    if (s_tx_chan) {
        return ESP_OK;
    }

    gpio_reset_pin(XIAOMIAO_PIN_I2S_BCLK);
    gpio_reset_pin(XIAOMIAO_PIN_I2S_WS);
    gpio_reset_pin(XIAOMIAO_PIN_I2S_DOUT);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = PCM5102_DMA_DESC_NUM;
    chan_cfg.dma_frame_num = PCM5102_DMA_FRAME_NUM;
    chan_cfg.auto_clear = true;

    esp_err_t ret = i2s_new_channel(&chan_cfg, &s_tx_chan, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(s_tag, "i2s_new_channel failed: %s", esp_err_to_name(ret));
        return ret;
    }

    i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(XIAOMIAO_I2S_SAMPLE_RATE);
    clk_cfg.clk_src = I2S_CLK_SRC_APLL;

    i2s_std_slot_config_t slot_cfg =
        I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);

    i2s_std_config_t std_cfg = {
        .clk_cfg = clk_cfg,
        .slot_cfg = slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = XIAOMIAO_PIN_I2S_BCLK,
            .ws = XIAOMIAO_PIN_I2S_WS,
            .dout = XIAOMIAO_PIN_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    ret = i2s_channel_init_std_mode(s_tx_chan, &std_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(s_tag, "i2s_channel_init_std_mode failed: %s", esp_err_to_name(ret));
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
        s_chan_enabled = false;
        return ret;
    }

    ret = i2s_channel_enable(s_tx_chan);
    if (ret != ESP_OK) {
        ESP_LOGE(s_tag, "i2s_channel_enable failed: %s", esp_err_to_name(ret));
        i2s_del_channel(s_tx_chan);
        s_tx_chan = NULL;
        s_chan_enabled = false;
        return ret;
    }

    s_chan_enabled = true;
    s_sample_rate = XIAOMIAO_I2S_SAMPLE_RATE;
    ESP_LOGI(s_tag, "PCM5102 ready (BCLK=%d WS=%d DIN=%d, %luHz, Philips16, dma=%ux%u)",
             XIAOMIAO_PIN_I2S_BCLK, XIAOMIAO_PIN_I2S_WS, XIAOMIAO_PIN_I2S_DOUT,
             (unsigned long)s_sample_rate, PCM5102_DMA_DESC_NUM, PCM5102_DMA_FRAME_NUM);
    return ESP_OK;
}

esp_err_t pcm5102_deinit(void)
{
    s_play_abort = true;
    if (!s_tx_chan) {
        return ESP_OK;
    }
    if (s_chan_enabled) {
        i2s_channel_disable(s_tx_chan);
        s_chan_enabled = false;
    }
    i2s_del_channel(s_tx_chan);
    s_tx_chan = NULL;
    ESP_LOGI(s_tag, "PCM5102 released (DMA freed for BT)");
    return ESP_OK;
}

void pcm5102_stop(void)
{
    s_play_abort = true;
    /* Give an in-flight write a chance to observe abort before disable. */
    vTaskDelay(pdMS_TO_TICKS(5));
    /* Keep channel + DMA alive (static lifetime). Only disable output. */
    if (s_tx_chan && s_chan_enabled) {
        i2s_channel_disable(s_tx_chan);
        s_chan_enabled = false;
    }
}

void pcm5102_set_volume_pct(int pct)
{
    if (pct < 0) {
        pct = 0;
    } else if (pct > 100) {
        pct = 100;
    }
    s_volume_pct = pct;
    ESP_LOGI(s_tag, "Volume -> %d%%", s_volume_pct);
}

int pcm5102_get_volume_pct(void)
{
    return s_volume_pct;
}

void pcm5102_begin_play(void)
{
    s_play_abort = false;
    if (pcm5102_init() != ESP_OK) {
        s_play_abort = true;
        return;
    }
    if (pcm5102_play_bufs_alloc() != ESP_OK) {
        s_play_abort = true;
        return;
    }
    /* init() returns early if channel already exists, but it may be disabled
     * from a previous stop().  Only enable if not already enabled. */
    if (s_tx_chan && !s_chan_enabled) {
        i2s_channel_enable(s_tx_chan);
        s_chan_enabled = true;
        /* Prime I2S pipeline -- PCM5102 needs a few valid samples before audio
         * output stabilises. Without this, the first ~32ms can be silent. */
        int16_t silence[PCM5102_SILENCE_BUF_SIZE] = {0};
        pcm5102_write_all(silence, sizeof(silence), PCM5102_PRIME_TIMEOUT_MS);
    }
}

bool pcm5102_play_aborted(void)
{
    return s_play_abort;
}

esp_err_t pcm5102_set_output_rate(uint32_t sample_rate)
{
    esp_err_t ret = pcm5102_init();
    if (ret != ESP_OK) {
        return ret;
    }
    return pcm5102_set_sample_rate(sample_rate);
}

esp_err_t pcm5102_write_stereo_pcm(const void *data, size_t len, uint32_t timeout_ms)
{
    if (!s_tx_chan || !s_io_buf) {
        return ESP_ERR_INVALID_STATE;
    }
    return pcm5102_write_all(data, len, timeout_ms);
}

esp_err_t pcm5102_finish_play(void)
{
    if (!s_tx_chan) {
        return ESP_OK;
    }
    esp_err_t ret = pcm5102_flush_silence(PCM5102_FLUSH_DURATION_MS);
    if (ret != ESP_OK) {
        pcm5102_play_bufs_free();
        return ret;
    }
    if (s_sample_rate != XIAOMIAO_I2S_SAMPLE_RATE) {
        ret = pcm5102_set_sample_rate(XIAOMIAO_I2S_SAMPLE_RATE);
    }
    pcm5102_play_bufs_free();
    return ret;
}
