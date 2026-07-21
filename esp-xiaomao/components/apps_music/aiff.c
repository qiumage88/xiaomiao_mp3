/**
 * @file aiff.c
 * @brief AIFF PCM decode (FORM/COMM/SSND, big-endian) - MuseCube structure, ESP I/O.
 */
#include "aiff.h"

#include <stdlib.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "esp_log.h"
#include "music_io.h"

static const char *TAG = "aiff";

#define AIFF_RAW_CHUNK 4092

__aiffctrl aiffctrl;

static volatile uint8_t s_aiff_seek_pending;
static volatile uint32_t s_aiff_seek_pos;

static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint16_t get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

/* AIFF stores sample rate as IEEE 754 80-bit extended float. */
static uint32_t aiff_read_80bit_float(const uint8_t *p)
{
    uint16_t exp = get_be16(p) & 0x7FFF;
    uint32_t mantissa_hi = get_be32(p + 2);

    if (exp == 0 && mantissa_hi == 0) {
        return 0;
    }
    exp = (uint16_t)(exp - 16383);
    if (exp <= 31) {
        return mantissa_hi >> (31 - exp);
    }
    return 0;
}

uint32_t aiff_file_seek(uint32_t pos)
{
    uint32_t max_pos = aiffctrl.datastart + aiffctrl.datasize;
    if (pos > max_pos) {
        pos = max_pos;
    }
    if (pos < aiffctrl.datastart) {
        pos = aiffctrl.datastart;
    }
    if (aiffctrl.blockalign > 0) {
        uint32_t data_offset = pos - aiffctrl.datastart;
        if (data_offset % aiffctrl.blockalign) {
            pos -= (data_offset % aiffctrl.blockalign);
        }
    }
    s_aiff_seek_pos = pos;
    s_aiff_seek_pending = 1;
    return pos;
}

void aiff_seek_sec(uint32_t target_sec)
{
    if (aiffctrl.bitrate == 0) {
        return;
    }
    if (aiffctrl.totsec > 0 && target_sec >= aiffctrl.totsec) {
        target_sec = aiffctrl.totsec - 1;
    }
    uint32_t pos = aiffctrl.datastart + target_sec * (aiffctrl.bitrate / 8);
    aiff_file_seek(pos);
    aiffctrl.cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
}

static int aiff_apply_pending_seek(FILE *f, size_t *remaining)
{
    if (!s_aiff_seek_pending || !f || !remaining) {
        return 0;
    }
    s_aiff_seek_pending = 0;
    uint32_t pos = s_aiff_seek_pos;
    uint32_t max_pos = aiffctrl.datastart + aiffctrl.datasize;
    if (pos > max_pos) {
        pos = max_pos;
    }
    if (pos < aiffctrl.datastart) {
        pos = aiffctrl.datastart;
    }
    mc_fseek(f, (long)pos, SEEK_SET);
    *remaining = (pos < max_pos) ? (size_t)(max_pos - pos) : 0;
    return 1;
}

static void aiff_update_curtime(void)
{
    if (!music_ctrl.file) {
        return;
    }
    uint32_t byte_rate = aiffctrl.bitrate / 8;
    if (byte_rate == 0) {
        return;
    }
    long fpos = mc_ftell(music_ctrl.file);
    if (fpos < (long)aiffctrl.datastart) {
        fpos = 0;
    } else {
        fpos -= (long)aiffctrl.datastart;
    }
    aiffctrl.cursec = (uint32_t)(fpos / (long)byte_rate);
    music_info.current_sec = (uint16_t)aiffctrl.cursec;
}

void aiff_play_song_task(uint8_t *fname)
{
    audio_sink_begin_play();
    memset(&aiffctrl, 0, sizeof(aiffctrl));

    FILE *f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s", fname);
        return;
    }

    uint8_t header[24];
    if (mc_fread(header, 1, 12, f) != 12) {
        mc_fclose(f);
        return;
    }

    uint32_t form_id = get_be32(header);
    uint32_t form_size = get_be32(header + 4);
    uint32_t aiff_id = get_be32(header + 8);

    if (form_id != AIFF_ID_FORM || (aiff_id != AIFF_ID_AIFF && aiff_id != AIFF_ID_AIFC)) {
        mc_fclose(f);
        return;
    }

    uint32_t remaining_size = form_size - 4;
    uint8_t found_comm = 0;
    uint8_t found_ssnd = 0;

    while (remaining_size >= 8) {
        if (mc_fread(header, 1, 8, f) != 8) {
            break;
        }

        uint32_t chunk_id = get_be32(header);
        uint32_t chunk_size = get_be32(header + 4);
        uint32_t padded_size = chunk_size + ((chunk_size & 1) ? 1u : 0u);
        long next_chunk_pos = mc_ftell(f) + (long)padded_size;

        if (chunk_id == AIFF_ID_COMM) {
            if (mc_fread(header, 1, 18, f) == 18) {
                aiffctrl.nchannels = get_be16(header + 0);
                aiffctrl.bps = get_be16(header + 6);
                aiffctrl.samplerate = aiff_read_80bit_float(header + 8);
                aiffctrl.blockalign = (uint16_t)(aiffctrl.nchannels * (aiffctrl.bps / 8));
                aiffctrl.bitrate = aiffctrl.samplerate * aiffctrl.nchannels * aiffctrl.bps;
                found_comm = 1;
            }
        } else if (chunk_id == AIFF_ID_SSND) {
            if (mc_fread(header, 1, 8, f) == 8) {
                uint32_t offset = get_be32(header);
                aiffctrl.datasize = chunk_size - 8 - offset;
                aiffctrl.datastart = (uint32_t)(mc_ftell(f) + (long)offset);
                found_ssnd = 1;
            }
        }

        if (found_comm && found_ssnd) {
            break;
        }

        mc_fseek(f, next_chunk_pos, SEEK_SET);
        if (remaining_size >= (8 + padded_size)) {
            remaining_size -= (8 + padded_size);
        } else {
            break;
        }
    }

    if (!found_comm || !found_ssnd) {
        mc_fclose(f);
        return;
    }

    /* Prefer 16-bit; also support 8/24 (and 32). */
    if (aiffctrl.bps != 8 && aiffctrl.bps != 16 && aiffctrl.bps != 24 && aiffctrl.bps != 32) {
        ESP_LOGE(TAG, "AIFF unsupported bit depth: %u", (unsigned)aiffctrl.bps);
        mc_fclose(f);
        return;
    }
    if (aiffctrl.nchannels == 0 || aiffctrl.samplerate == 0 || aiffctrl.datasize == 0) {
        mc_fclose(f);
        return;
    }

    {
        uint32_t byte_rate = aiffctrl.bitrate / 8;
        aiffctrl.totsec = byte_rate ? (aiffctrl.datasize / byte_rate) : 0;
    }

    music_info.total_sec = (uint16_t)aiffctrl.totsec;
    music_info.bitrate = aiffctrl.bitrate;
    music_info.samplerate = aiffctrl.samplerate;
    music_info.bit_depth = (uint8_t)aiffctrl.bps;
    music_info.current_sec = 0;

    ESP_LOGI(TAG, "AIFF %s: %luHz %uch %ubit", fname,
             (unsigned long)aiffctrl.samplerate, aiffctrl.nchannels, aiffctrl.bps);

    if (audio_sink_set_output_rate(aiffctrl.samplerate) != ESP_OK) {
        mc_fclose(f);
        return;
    }

    uint8_t *raw_buf = (uint8_t *)malloc(AIFF_RAW_CHUNK);
    int16_t *stereo_buf = (int16_t *)malloc(AIFF_RAW_CHUNK * sizeof(int16_t));
    if (!raw_buf || !stereo_buf) {
        free(raw_buf);
        free(stereo_buf);
        mc_fclose(f);
        return;
    }

    uint8_t bytes_per_sample = (uint8_t)(aiffctrl.bps / 8);
    uint8_t frame_bytes = (uint8_t)(aiffctrl.nchannels * bytes_per_sample);
    if (frame_bytes == 0) {
        free(raw_buf);
        free(stereo_buf);
        mc_fclose(f);
        return;
    }

    music_ctrl.file = f;
    mc_fseek(f, (long)aiffctrl.datastart, SEEK_SET);

    esp_err_t ret = ESP_OK;
    size_t remaining = aiffctrl.datasize;
    s_aiff_seek_pending = 0;

    while (remaining > 0) {
        if (audio_sink_play_aborted()) {
            ret = ESP_ERR_INVALID_STATE;
            break;
        }
        aiff_apply_pending_seek(f, &remaining);
        if (remaining == 0) {
            break;
        }

        size_t to_read = remaining > AIFF_RAW_CHUNK ? AIFF_RAW_CHUNK : remaining;
        to_read = (to_read / frame_bytes) * frame_bytes;
        if (to_read == 0) {
            break;
        }

        size_t n = mc_fread(raw_buf, 1, to_read, f);
        if (n == 0) {
            break;
        }
        n = (n / frame_bytes) * frame_bytes;
        if (n == 0) {
            break;
        }

        uint8_t *src = raw_buf;

        if (aiffctrl.bps == 16) {
            size_t samp_count = n / 2;
            for (size_t i = 0; i < samp_count; i++) {
                stereo_buf[i] = (int16_t)get_be16(src);
                src += 2;
            }
            if (aiffctrl.nchannels == 2) {
                ret = mc_write_pcm(stereo_buf, samp_count * sizeof(int16_t),
                                                  PCM_WRITE_TIMEOUT_MS);
            } else {
                mc_mono_to_stereo(stereo_buf, stereo_buf + samp_count, samp_count);
                ret = mc_write_stereo(stereo_buf + samp_count, samp_count, PCM_WRITE_TIMEOUT_MS);
            }
        } else if (aiffctrl.bps == 8) {
            /* AIFF 8-bit is signed */
            size_t samp_count = n;
            for (size_t i = 0; i < samp_count; i++) {
                stereo_buf[i] = (int16_t)((int8_t)src[i] << 8);
            }
            if (aiffctrl.nchannels == 2) {
                ret = mc_write_pcm(stereo_buf, samp_count * sizeof(int16_t),
                                                  PCM_WRITE_TIMEOUT_MS);
            } else {
                mc_mono_to_stereo(stereo_buf, stereo_buf + samp_count, samp_count);
                ret = mc_write_stereo(stereo_buf + samp_count, samp_count, PCM_WRITE_TIMEOUT_MS);
            }
        } else if (aiffctrl.bps == 24) {
            size_t samp_count = n / 3;
            for (size_t i = 0; i < samp_count; i++) {
                int32_t val = (int32_t)(((int32_t)src[0] << 24) | ((int32_t)src[1] << 16)
                                        | ((int32_t)src[2] << 8)) >> 8;
                stereo_buf[i] = (int16_t)(val >> 8);
                src += 3;
            }
            if (aiffctrl.nchannels == 2) {
                ret = mc_write_pcm(stereo_buf, samp_count * sizeof(int16_t),
                                                  PCM_WRITE_TIMEOUT_MS);
            } else {
                mc_mono_to_stereo(stereo_buf, stereo_buf + samp_count, samp_count);
                ret = mc_write_stereo(stereo_buf + samp_count, samp_count, PCM_WRITE_TIMEOUT_MS);
            }
        } else {
            /* 32-bit BE  - s16 */
            size_t samp_count = n / 4;
            for (size_t i = 0; i < samp_count; i++) {
                int32_t val = (int32_t)get_be32(src);
                stereo_buf[i] = (int16_t)(val >> 16);
                src += 4;
            }
            if (aiffctrl.nchannels == 2) {
                ret = mc_write_pcm(stereo_buf, samp_count * sizeof(int16_t),
                                                  PCM_WRITE_TIMEOUT_MS);
            } else {
                mc_mono_to_stereo(stereo_buf, stereo_buf + samp_count, samp_count);
                ret = mc_write_stereo(stereo_buf + samp_count, samp_count, PCM_WRITE_TIMEOUT_MS);
            }
        }

        if (ret != ESP_OK) {
            break;
        }
        remaining -= n;
        aiff_update_curtime();
        mc_yield();
    }

    free(raw_buf);
    free(stereo_buf);
    music_ctrl.file = NULL;
    mc_fclose(f);

    if (ret == ESP_ERR_INVALID_STATE) {
        return;
    }
    if (ret == ESP_OK) {
        audio_sink_finish_play();
    }
}
