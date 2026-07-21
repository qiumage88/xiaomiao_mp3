/**
 * @file flac.c
 * @brief FLAC decode - MuseCube Apps_Music API (ESP port).
 */
#include "flac.h"

#include <stdlib.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "foxen-flac.h"
#include "music_io.h"
#include "xiaomiao_features.h"

static const char *TAG = "flac";

#define FLAC_IN_BUF_SIZE       (4 * 1024)
#define FLAC_OUT_SAMPLES       512
#define FLAC_REFILL_THRESHOLD  (FLAC_IN_BUF_SIZE / 4)

__flacctrl *flacctrl;

static fx_flac_t *s_decoder;
static uint32_t s_in_wr;
static long s_flac_file_size;
static uint64_t s_samples_played;
static volatile uint8_t s_flac_seek_pending;
static volatile uint32_t s_flac_seek_pos;

uint32_t flac_file_seek(uint32_t pos)
{
    if (!flacctrl || s_flac_file_size <= 0) {
        return 0;
    }
    if (pos > (uint32_t)s_flac_file_size) {
        pos = (uint32_t)s_flac_file_size;
    }
    if (pos < flacctrl->datastart) {
        pos = flacctrl->datastart;
    }
    s_flac_seek_pos = pos;
    s_flac_seek_pending = 1;
    return pos;
}

void flac_seek_sec(uint32_t target_sec)
{
    if (!flacctrl || flacctrl->totsec == 0
        || s_flac_file_size <= (long)flacctrl->datastart) {
        return;
    }
    if (target_sec >= flacctrl->totsec) {
        target_sec = flacctrl->totsec - 1;
    }
    uint32_t data_size = (uint32_t)s_flac_file_size - flacctrl->datastart;
    uint32_t pos = flacctrl->datastart
        + (uint32_t)(((uint64_t)target_sec * data_size) / flacctrl->totsec);
    flac_file_seek(pos);
    flacctrl->cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
    if (flacctrl->samplerate > 0) {
        s_samples_played = (uint64_t)target_sec * flacctrl->samplerate;
    }
}

static int flac_apply_pending_seek(FILE *f, uint8_t *in_buf, uint32_t *in_wr)
{
    if (!s_flac_seek_pending || !f) {
        return 0;
    }
    s_flac_seek_pending = 0;
    uint32_t pos = s_flac_seek_pos;
    if (pos > (uint32_t)s_flac_file_size) {
        pos = (uint32_t)s_flac_file_size;
    }
    if (flacctrl && pos < flacctrl->datastart) {
        pos = flacctrl->datastart;
    }
    mc_fseek(f, (long)pos, SEEK_SET);
    if (s_decoder) {
        fx_flac_flush(s_decoder);
    }
    *in_wr = 0;
    if (in_buf) {
        (void)in_buf;
    }
    if (flacctrl && flacctrl->totsec > 0 && s_flac_file_size > (long)flacctrl->datastart
        && flacctrl->samplerate > 0) {
        uint32_t data_pos = (pos > flacctrl->datastart) ? (pos - flacctrl->datastart) : 0;
        uint32_t data_size = (uint32_t)s_flac_file_size - flacctrl->datastart;
        uint32_t sec = (uint32_t)(((uint64_t)data_pos * flacctrl->totsec) / data_size);
        s_samples_played = (uint64_t)sec * flacctrl->samplerate;
        flacctrl->cursec = sec;
        music_info.current_sec = (uint16_t)sec;
    } else {
        s_samples_played = 0;
    }
    return 1;
}

static void flac_update_curtime(uint32_t sample_rate)
{
    if (!flacctrl || sample_rate == 0) {
        return;
    }
    uint32_t sec = (uint32_t)(s_samples_played / sample_rate);
    if (sec == flacctrl->cursec) {
        return;
    }
    flacctrl->cursec = sec;
    music_info.current_sec = (uint16_t)sec;
}

void flac_play_song_task(uint8_t *fname)
{
    flacctrl = (__flacctrl *)calloc(1, sizeof(__flacctrl));
    if (!flacctrl) {
        ESP_LOGE(TAG, "FLAC ctrl OOM");
        return;
    }

    FILE *f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Cannot open %s", fname);
        free(flacctrl);
        flacctrl = NULL;
        return;
    }

    mc_fseek(f, 0, SEEK_END);
    s_flac_file_size = mc_ftell(f);
    mc_fseek(f, 0, SEEK_SET);

    void *sbc_hole = NULL;
#if XIAOMIAO_FEATURE_BT_AUDIO
    if (audio_sink_bt_enabled() && bt_a2dp_is_connected()) {
        /* BT path: free I2S DMA for FLAC + SBC headroom. */
        audio_sink_release_for_decode();
        sbc_hole = malloc(5 * 1024);
        if (!sbc_hole) {
            ESP_LOGW(TAG, "SBC hole alloc failed free=%u largest=%u",
                     (unsigned)esp_get_free_heap_size(),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        }
    } else
#endif
    {
        /* Local I2S: take DMA while heap is still contiguous, keep it resident. */
        audio_sink_ensure_i2s_ready();
    }

    uint32_t dec_need = fx_flac_size(FLAC_SUBSET_MAX_BLOCK_SIZE_48KHZ, 2U);
    void *dec_mem = malloc(dec_need);
    fx_flac_t *decoder = dec_mem
        ? fx_flac_init(dec_mem, FLAC_SUBSET_MAX_BLOCK_SIZE_48KHZ, 2U)
        : NULL;
    uint8_t *in_buf = (uint8_t *)malloc(FLAC_IN_BUF_SIZE);
    int32_t *pcm32 = (int32_t *)malloc(FLAC_OUT_SAMPLES * 2 * sizeof(int32_t));
    if (!decoder || !in_buf || !pcm32) {
        ESP_LOGE(TAG, "FLAC OOM need_dec=%u free=%u largest=%u dec=%p in=%p pcm=%p",
                 (unsigned)dec_need,
                 (unsigned)esp_get_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                 (void *)decoder, (void *)in_buf, (void *)pcm32);
        free(dec_mem);
        free(in_buf);
        free(pcm32);
        free(sbc_hole);
        free(flacctrl);
        flacctrl = NULL;
        mc_fclose(f);
        return;
    }

    free(sbc_hole);

    ESP_LOGI(TAG, "FLAC ready free=%u largest=%u",
             (unsigned)esp_get_free_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    audio_sink_begin_play();

    s_decoder = decoder;
    music_ctrl.file = f;
    flacctrl->datastart = 0;
    s_samples_played = 0;

    uint32_t in_wr = 0;
    uint8_t metadata_done = 0;
    esp_err_t play_ret = ESP_OK;
    uint32_t sample_rate = 0;
    int channels = 0;
    int bps = 16;

    while (!metadata_done) {
        size_t n = mc_fread(in_buf + in_wr, 1, FLAC_IN_BUF_SIZE - in_wr, f);
        if (n == 0) {
            play_ret = ESP_FAIL;
            break;
        }
        uint32_t in_len = in_wr + (uint32_t)n;
        fx_flac_state_t state = fx_flac_process(decoder, in_buf, &in_len, NULL, NULL);
        if (state == FLAC_ERR) {
            play_ret = ESP_FAIL;
            break;
        }
        if (state > FLAC_END_OF_METADATA) {
            metadata_done = 1;
        }
        uint32_t remain = in_wr + (uint32_t)n - in_len;
        memmove(in_buf, in_buf + in_len, remain);
        in_wr = remain;
    }

    if (play_ret == ESP_OK) {
        sample_rate = (uint32_t)fx_flac_get_streaminfo(decoder, FLAC_KEY_SAMPLE_RATE);
        channels = (int)fx_flac_get_streaminfo(decoder, FLAC_KEY_N_CHANNELS);
        bps = (int)fx_flac_get_streaminfo(decoder, FLAC_KEY_SAMPLE_SIZE);
        uint64_t total = (uint64_t)fx_flac_get_streaminfo(decoder, FLAC_KEY_N_SAMPLES);
        uint32_t max_blk = (uint32_t)fx_flac_get_streaminfo(decoder, FLAC_KEY_MAX_BLOCK_SIZE);

        if (sample_rate == 0 || channels < 1 || channels > 2) {
            ESP_LOGE(TAG, "FLAC unsupported: %luHz %dch",
                     (unsigned long)sample_rate, channels);
            play_ret = ESP_ERR_NOT_SUPPORTED;
        } else if (max_blk > FLAC_SUBSET_MAX_BLOCK_SIZE_48KHZ) {
            ESP_LOGE(TAG, "FLAC block %u > %u (need larger decoder)",
                     (unsigned)max_blk, (unsigned)FLAC_SUBSET_MAX_BLOCK_SIZE_48KHZ);
            play_ret = ESP_ERR_NOT_SUPPORTED;
        } else {
            long fpos = mc_ftell(f);
            if (fpos >= (long)in_wr) {
                flacctrl->datastart = (uint32_t)fpos - in_wr;
            } else {
                flacctrl->datastart = 0;
            }

            flacctrl->samplerate = sample_rate;
            flacctrl->nchannels = (uint16_t)channels;
            flacctrl->bps = (uint8_t)bps;
            flacctrl->totsec = (sample_rate > 0 && total > 0)
                ? (uint32_t)(total / sample_rate) : 0;
            flacctrl->bitrate = (flacctrl->totsec > 0)
                ? (uint32_t)((total * (uint64_t)bps * (uint64_t)channels) / flacctrl->totsec)
                : 0;

            music_info.samplerate = sample_rate;
            music_info.bit_depth = (uint8_t)bps;
            music_info.total_sec = (uint16_t)flacctrl->totsec;
            music_info.bitrate = flacctrl->bitrate;
            music_info.current_sec = 0;

            play_ret = audio_sink_set_output_rate(sample_rate);
            ESP_LOGI(TAG, "FLAC %s: %luHz %dch %dbit", fname,
                     (unsigned long)sample_rate, channels, bps);
        }
    }

    s_in_wr = in_wr;
    s_flac_seek_pending = 0;
    while (play_ret == ESP_OK && !audio_sink_play_aborted()) {
        if (flac_apply_pending_seek(f, in_buf, &in_wr)) {
            s_in_wr = in_wr;
        }
        if (in_wr < FLAC_REFILL_THRESHOLD) {
            size_t n = mc_fread(in_buf + in_wr, 1, FLAC_IN_BUF_SIZE - in_wr, f);
            in_wr += (uint32_t)n;
            if (n == 0 && in_wr == 0) {
                break;
            }
        }

        uint32_t in_len = in_wr;
        uint32_t out_len = FLAC_OUT_SAMPLES * 2;
        fx_flac_state_t state = fx_flac_process(decoder, in_buf, &in_len, pcm32, &out_len);
        if (state == FLAC_ERR) {
            play_ret = ESP_FAIL;
            break;
        }

        if (out_len > 0) {
            int16_t *pcm16 = (int16_t *)pcm32;
            uint32_t frames;
            if (channels == 1) {
                frames = out_len;
                for (size_t i = frames; i > 0; i--) {
                    int16_t s = mc_flac_to_s16(pcm32[i - 1], bps);
                    pcm16[(i - 1) * 2] = s;
                    pcm16[(i - 1) * 2 + 1] = s;
                }
                play_ret = mc_write_stereo(pcm16, frames, PCM_WRITE_TIMEOUT_MS);
            } else {
                frames = out_len / 2u;
                for (uint32_t i = 0; i < out_len; i++) {
                    pcm16[i] = mc_flac_to_s16(pcm32[i], bps);
                }
                play_ret = mc_write_pcm(pcm16, out_len * sizeof(int16_t),
                                        PCM_WRITE_TIMEOUT_MS);
            }
            if (play_ret != ESP_OK) {
                break;
            }
            s_samples_played += frames;
            flac_update_curtime(sample_rate);
        }

        if (in_len <= in_wr) {
            memmove(in_buf, in_buf + in_len, in_wr - in_len);
            in_wr -= in_len;
        } else {
            in_wr = 0;
        }
        s_in_wr = in_wr;
    }

    if (audio_sink_play_aborted()) {
        play_ret = ESP_ERR_INVALID_STATE;
    }

    s_decoder = NULL;
    s_in_wr = 0;
    s_samples_played = 0;
    free(dec_mem);
    free(in_buf);
    free(pcm32);
    music_ctrl.file = NULL;
    mc_fclose(f);
    free(flacctrl);
    flacctrl = NULL;

    if (play_ret == ESP_ERR_INVALID_STATE || play_ret != ESP_OK) {
        return;
    }
    audio_sink_finish_play();
}
