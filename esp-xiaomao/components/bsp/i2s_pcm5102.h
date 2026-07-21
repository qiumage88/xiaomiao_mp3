/**
 * @file       i2s_pcm5102.h
 * @brief      PCM5102 I2S DAC audio output driver.
 */
#ifndef XIAOMIAO_I2S_PCM5102_H
#define XIAOMIAO_I2S_PCM5102_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/** @brief Init I2S channel and DMA. Returns ESP_OK if already initialized. */
esp_err_t pcm5102_init(void);
/** @brief Release I2S channel (DMA free for BT only). */
esp_err_t pcm5102_deinit(void);
/** @brief Stop playback and disable I2S; keep channel/DMA for reuse. */
void pcm5102_stop(void);

void pcm5102_set_volume_pct(int pct);
int pcm5102_get_volume_pct(void);

/** @brief Prepare a new play session: clear abort, alloc I/O buf, enable I2S. */
void pcm5102_begin_play(void);
bool pcm5102_play_aborted(void);
/** @brief Set I2S sample rate (disable -> reconfigure -> enable). */
esp_err_t pcm5102_set_output_rate(uint32_t sample_rate);
/** @brief Write interleaved stereo PCM to I2S DMA. */
esp_err_t pcm5102_write_stereo_pcm(const void *data, size_t len, uint32_t timeout_ms);
/** @brief End play: drain DMA, restore default rate, free I/O buf. */
esp_err_t pcm5102_finish_play(void);

#endif /* XIAOMIAO_I2S_PCM5102_H */
