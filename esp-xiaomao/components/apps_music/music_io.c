/**
 * @file music_io.c
 * @brief Shared SD I/O + PCM helpers (board_spi locked via sd_io).
 */
#include "music_io.h"

#include <string.h>

#include "audio_sink.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sd_io.h"

void mc_yield(void)
{
    vTaskDelay(0);
}

FILE *mc_fopen(const char *path, const char *mode)
{
    return sd_io_fopen(path, mode);
}

size_t mc_fread(void *ptr, size_t size, size_t nmemb, FILE *f)
{
    return sd_io_fread(ptr, size, nmemb, f);
}

int mc_fseek(FILE *f, long offset, int whence)
{
    return sd_io_fseek(f, offset, whence);
}

long mc_ftell(FILE *f)
{
    return sd_io_ftell(f);
}

int mc_skip_id3v2(FILE *f)
{
    uint8_t hdr[10];
    if (mc_fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) || memcmp(hdr, "ID3", 3) != 0) {
        mc_fseek(f, 0, SEEK_SET);
        return 0;
    }

    uint32_t tag_size = ((hdr[6] & 0x7f) << 21) | ((hdr[7] & 0x7f) << 14)
                      | ((hdr[8] & 0x7f) << 7) | (hdr[9] & 0x7f);
    tag_size += 10;
    mc_fseek(f, (long)tag_size, SEEK_SET);
    return (int)tag_size;
}

esp_err_t mc_write_pcm(const void *data, size_t len, uint32_t timeout_ms)
{
    for (;;) {
        while (audio_sink_is_paused()) {
            if (audio_sink_play_aborted()) {
                return ESP_ERR_INVALID_STATE;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (audio_sink_play_aborted()) {
            return ESP_ERR_INVALID_STATE;
        }
        /* Pause may have been set between the checks above and write. */
        if (audio_sink_is_paused()) {
            continue;
        }
        return audio_sink_write_stereo_pcm(data, len,
                                           timeout_ms ? timeout_ms : PCM_WRITE_TIMEOUT_MS);
    }
}

esp_err_t mc_write_stereo(const int16_t *pcm, size_t sample_pairs, uint32_t timeout_ms)
{
    return mc_write_pcm(pcm, sample_pairs * sizeof(int16_t) * 2, timeout_ms);
}

void mc_fclose(FILE *f)
{
    sd_io_fclose(f);
}

void mc_mono_to_stereo(const int16_t *mono, int16_t *stereo, size_t frames)
{
    for (size_t i = 0; i < frames; i++) {
        stereo[i * 2] = mono[i];
        stereo[i * 2 + 1] = mono[i];
    }
}

int16_t mc_flac_to_s16(int32_t sample, int bps)
{
    if (bps <= 0 || bps > 32) {
        bps = 16;
    }
    /* foxen-flac left-aligns PCM into the high bits of int32
     * (see foxen-flac.c: shift = 32 - sample_size). */
    return (int16_t)(sample >> (32 - bps));
}
