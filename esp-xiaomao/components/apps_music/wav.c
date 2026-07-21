/**
 * @file wav.c
 * @brief WAV decode - MuseCube Apps_Music API (ESP port).
 */
#include "wav.h"

#include <stdlib.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "esp_log.h"
#include "music_io.h"

static const char *TAG = "wav";

#define WAV_RAW_CHUNK 4092

__wavctrl wavctrl;

static volatile uint8_t s_wav_seek_pending;
static volatile uint32_t s_wav_seek_pos;

uint32_t wav_file_seek(uint32_t pos)
{
    uint32_t max_pos = wavctrl.datastart + wavctrl.datasize;
    if (pos > max_pos) {
        pos = max_pos;
    }
    if (pos < wavctrl.datastart) {
        pos = wavctrl.datastart;
    }
    if (wavctrl.blockalign > 0) {
        uint32_t data_offset = pos - wavctrl.datastart;
        if (data_offset % wavctrl.blockalign) {
            pos -= (data_offset % wavctrl.blockalign);
        }
    }
    s_wav_seek_pos = pos;
    s_wav_seek_pending = 1;
    return pos;
}

void wav_seek_sec(uint32_t target_sec)
{
    if (wavctrl.bitrate == 0) {
        return;
    }
    if (wavctrl.totsec > 0 && target_sec >= wavctrl.totsec) {
        target_sec = wavctrl.totsec - 1;
    }
    uint32_t pos = wavctrl.datastart + target_sec * (wavctrl.bitrate / 8);
    wav_file_seek(pos);
    wavctrl.cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
}

static int wav_apply_pending_seek(FILE *f, size_t *remaining)
{
    if (!s_wav_seek_pending || !f || !remaining) {
        return 0;
    }
    s_wav_seek_pending = 0;
    uint32_t pos = s_wav_seek_pos;
    uint32_t max_pos = wavctrl.datastart + wavctrl.datasize;
    if (pos > max_pos) {
        pos = max_pos;
    }
    if (pos < wavctrl.datastart) {
        pos = wavctrl.datastart;
    }
    mc_fseek(f, (long)pos, SEEK_SET);
    *remaining = (pos < max_pos) ? (size_t)(max_pos - pos) : 0;
    return 1;
}

static void wav_update_curtime(void)
{
    if (!music_ctrl.file) {
        return;
    }
    uint32_t byte_rate = wavctrl.bitrate / 8;
    if (byte_rate == 0) {
        return;
    }
    long fpos = mc_ftell(music_ctrl.file);
    if (fpos < (long)wavctrl.datastart) {
        fpos = 0;
    } else {
        fpos -= (long)wavctrl.datastart;
    }
    wavctrl.cursec = (uint32_t)(fpos / (long)byte_rate);
    music_info.current_sec = (uint16_t)wavctrl.cursec;
}

void wav_play_song_task(uint8_t *fname)
{
    audio_sink_begin_play();
    memset(&wavctrl, 0, sizeof(wavctrl));

    FILE *f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s", fname);
        return;
    }

    uint8_t riff[12];
    if (mc_fread(riff, 1, sizeof(riff), f) != sizeof(riff)) {
        mc_fclose(f);
        return;
    }
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        mc_fclose(f);
        return;
    }

    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits = 0;
    uint16_t blockalign = 0;
    uint32_t byte_rate = 0;
    long data_pos = 0;
    uint32_t data_size = 0;

    while (1) {
        uint8_t chunk_id[4];
        uint8_t chunk_size_raw[4];
        if (mc_fread(chunk_id, 1, 4, f) != 4) {
            break;
        }
        if (mc_fread(chunk_size_raw, 1, 4, f) != 4) {
            break;
        }
        uint32_t chunk_size = chunk_size_raw[0]
            | (chunk_size_raw[1] << 8)
            | (chunk_size_raw[2] << 16)
            | (chunk_size_raw[3] << 24);

        if (memcmp(chunk_id, "fmt ", 4) == 0 && chunk_size >= 16) {
            uint8_t fmt[16];
            if (mc_fread(fmt, 1, sizeof(fmt), f) != sizeof(fmt)) {
                mc_fclose(f);
                return;
            }
            wavctrl.audioformat = (uint16_t)(fmt[0] | (fmt[1] << 8));
            channels = (uint16_t)(fmt[2] | (fmt[3] << 8));
            sample_rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | (fmt[7] << 24);
            byte_rate = fmt[8] | (fmt[9] << 8) | (fmt[10] << 16) | (fmt[11] << 24);
            blockalign = (uint16_t)(fmt[12] | (fmt[13] << 8));
            bits = (uint16_t)(fmt[14] | (fmt[15] << 8));
            if (chunk_size > sizeof(fmt)) {
                mc_fseek(f, (long)(chunk_size - sizeof(fmt)), SEEK_CUR);
            }
        } else if (memcmp(chunk_id, "data", 4) == 0) {
            data_pos = mc_ftell(f);
            data_size = chunk_size;
            break;
        } else {
            mc_fseek(f, (long)chunk_size, SEEK_CUR);
        }
        if (chunk_size & 1) {
            mc_fseek(f, 1, SEEK_CUR);
        }
    }

    if (data_pos <= 0 || data_size == 0 || sample_rate == 0) {
        mc_fclose(f);
        return;
    }
    if (bits != 8 && bits != 16 && bits != 24) {
        ESP_LOGE(TAG, "WAV unsupported bit depth: %u", (unsigned)bits);
        mc_fclose(f);
        return;
    }

    wavctrl.nchannels = channels;
    wavctrl.samplerate = sample_rate;
    wavctrl.bps = bits;
    wavctrl.blockalign = blockalign ? blockalign : (uint16_t)(channels * (bits / 8));
    wavctrl.bitrate = byte_rate ? (byte_rate * 8) : (sample_rate * channels * bits);
    wavctrl.datasize = data_size;
    wavctrl.datastart = (uint32_t)data_pos;
    {
        uint32_t br = wavctrl.bitrate / 8;
        wavctrl.totsec = br ? (data_size / br) : 0;
    }

    music_info.samplerate = wavctrl.samplerate;
    music_info.bitrate = wavctrl.bitrate;
    music_info.bit_depth = (uint8_t)wavctrl.bps;
    music_info.total_sec = (uint16_t)wavctrl.totsec;
    music_info.current_sec = 0;

    uint8_t bytes_per_sample = (uint8_t)(bits / 8);
    uint8_t frame_bytes = (uint8_t)(channels * bytes_per_sample);

    ESP_LOGI(TAG, "WAV %s: %luHz %uch %ubit", fname,
             (unsigned long)sample_rate, (unsigned)channels, (unsigned)bits);

    if (audio_sink_set_output_rate(sample_rate) != ESP_OK) {
        mc_fclose(f);
        return;
    }

    uint8_t *raw_buf = (uint8_t *)malloc(WAV_RAW_CHUNK);
    int16_t *mono_buf = (int16_t *)malloc((WAV_RAW_CHUNK / 2) * sizeof(int16_t));
    int16_t *stereo_buf = (int16_t *)malloc(WAV_RAW_CHUNK * sizeof(int16_t));
    if (!raw_buf || !mono_buf || !stereo_buf) {
        free(raw_buf);
        free(mono_buf);
        free(stereo_buf);
        mc_fclose(f);
        return;
    }

    music_ctrl.file = f;
    mc_fseek(f, data_pos, SEEK_SET);

    esp_err_t ret = ESP_OK;
    size_t remaining = data_size;
    s_wav_seek_pending = 0;
    while (remaining > 0) {
        if (audio_sink_play_aborted()) {
            ret = ESP_ERR_INVALID_STATE;
            break;
        }
        wav_apply_pending_seek(f, &remaining);
        if (remaining == 0) {
            break;
        }
        size_t to_read = remaining > WAV_RAW_CHUNK ? WAV_RAW_CHUNK : remaining;
        to_read = (to_read / frame_bytes) * frame_bytes;
        if (to_read == 0) {
            break;
        }
        size_t n = mc_fread(raw_buf, 1, to_read, f);
        if (n == 0) {
            break;
        }

        if (bits == 16) {
            if (channels == 2) {
                ret = mc_write_pcm(raw_buf, n, PCM_WRITE_TIMEOUT_MS);
            } else {
                size_t frames = n / sizeof(int16_t);
                memcpy(mono_buf, raw_buf, n);
                mc_mono_to_stereo(mono_buf, stereo_buf, frames);
                ret = mc_write_stereo(stereo_buf, frames, PCM_WRITE_TIMEOUT_MS);
            }
        } else if (bits == 8) {
            size_t samp_count = n;
            for (size_t i = 0; i < samp_count; i++) {
                stereo_buf[i] = ((int16_t)raw_buf[i] - 128) << 8;
            }
            if (channels == 2) {
                ret = mc_write_pcm(stereo_buf, samp_count * sizeof(int16_t),
                                                  PCM_WRITE_TIMEOUT_MS);
            } else {
                mc_mono_to_stereo(stereo_buf, stereo_buf + samp_count, samp_count);
                ret = mc_write_stereo(stereo_buf + samp_count, samp_count, PCM_WRITE_TIMEOUT_MS);
            }
        } else {
            size_t samp_count = n / 3;
            uint8_t *src = raw_buf;
            for (size_t i = 0; i < samp_count; i++) {
                int32_t val = (int32_t)(src[0] | (src[1] << 8) | ((int8_t)src[2] << 16));
                stereo_buf[i] = (int16_t)(val >> 8);
                src += 3;
            }
            if (channels == 2) {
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
        wav_update_curtime();
        mc_yield();
    }

    free(raw_buf);
    free(mono_buf);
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
