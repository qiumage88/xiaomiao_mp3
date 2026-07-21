/**
 * @file ape.c
 * @brief APE decode - MuseCube Apps_Music API (ESP port).
 */
#include "ape.h"

#include <stdlib.h>
#include <string.h>

#include "apedecoder.h"
#include "apps_music.h"
#include "audio_sink.h"
#include "demac_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "music_io.h"
#include "parser.h"

static const char *TAG = "ape";

#define APE_FILE_BUF_SZ     (16 * 1024)
/* MuseCube uses 2048; 128 was too small (~3ms/chunk) and starved the BT ring.
 * 512 - 11ms @44.1k - better decode amortization without huge PCM scratch. */
#define APE_BLOCKS_PER_LOOP 512
#define APE_FILTER_BUF_SIZE 2816
#define APE_REFILL_THRESHOLD (APE_FILE_BUF_SZ / 4)

__apectrl *apectrl;

extern filter_int *filterbuf64;

static struct ape_ctx_t *s_apex;
static uint8_t *s_ape_buffer;
static uint8_t *s_ape_readptr;
static int32_t *s_decoded0;
static int32_t *s_decoded1;
static int s_bytesinbuffer;
static int s_firstbyte;
static int s_bytesconsumed;
static int s_currentframe;
static int s_nblocks;
static uint8_t s_ape_seek_flag;
static uint32_t s_ape_target_sec;

static void ape_update_curtime(void)
{
    if (!apectrl || !s_apex || !s_apex->samplerate) {
        return;
    }
    uint32_t samples_played;
    if (s_currentframe > 0) {
        samples_played = (uint32_t)((s_currentframe - 1) * (int)s_apex->blocksperframe
                                    + (s_apex->currentframeblocks - s_nblocks));
        if (samples_played > s_apex->totalsamples) {
            samples_played = s_apex->totalsamples;
        }
    } else {
        samples_played = 0;
    }
    apectrl->cursec = samples_played / s_apex->samplerate;
    music_info.current_sec = (uint16_t)apectrl->cursec;
}

static int ape_apply_seek(uint32_t target_sec)
{
    if (!apectrl || !s_apex || !music_ctrl.file || !s_ape_buffer) {
        return -1;
    }
    if (target_sec > apectrl->totsec) {
        target_sec = apectrl->totsec;
    }

    if (s_apex->seektable && s_apex->totalframes > 0) {
        uint32_t target_sample = target_sec * s_apex->samplerate;
        s_currentframe = (int)(target_sample / s_apex->blocksperframe);
        if (s_currentframe >= (int)s_apex->totalframes) {
            s_currentframe = s_apex->totalframes > 0 ? (int)s_apex->totalframes - 1 : 0;
        }

        uint32_t fpos = s_apex->seektable[s_currentframe];
        if (s_apex->seektable[0] < s_apex->firstframe) {
            fpos += s_apex->firstframe;
        }
        s_firstbyte = 3 - (int)(fpos & 3);
        fpos &= ~3u;

        mc_fseek(music_ctrl.file, (long)fpos, SEEK_SET);
        s_bytesinbuffer = (int)mc_fread(s_ape_buffer, 1, APE_FILE_BUF_SZ, music_ctrl.file);
        s_ape_readptr = s_ape_buffer;
        s_nblocks = 0;
        s_bytesconsumed = 0;
    }

    apectrl->cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
    return 0;
}

void ape_file_seek(uint32_t target_sec)
{
    if (!apectrl || !s_apex) {
        return;
    }
    if (target_sec > apectrl->totsec) {
        target_sec = apectrl->totsec;
    }
    s_ape_target_sec = target_sec;
    s_ape_seek_flag = 1;
}

/** Compact remaining data and top up from SD before decode consumes past the end. */
static int ape_refill(FILE *f, unsigned char *ape_buf, unsigned char **readptr, int *bytesinbuffer)
{
    if (*bytesinbuffer < 0) {
        return -1;
    }
    if (*bytesinbuffer >= APE_REFILL_THRESHOLD) {
        return 0;
    }
    if (*bytesinbuffer > 0 && *readptr != ape_buf) {
        memmove(ape_buf, *readptr, (size_t)*bytesinbuffer);
    }
    int space = APE_FILE_BUF_SZ - *bytesinbuffer;
    if (space <= 0) {
        *readptr = ape_buf;
        return 0;
    }
    int n = (int)mc_fread(ape_buf + *bytesinbuffer, 1, (size_t)space, f);
    *bytesinbuffer += n;
    *readptr = ape_buf;
    return 0;
}

void ape_play_song_task(uint8_t *fname)
{
    filterbuf64 = (filter_int *)malloc(APE_FILTER_BUF_SIZE);
    apectrl = (__apectrl *)calloc(1, sizeof(__apectrl));
    struct ape_ctx_t *apex = (struct ape_ctx_t *)calloc(1, sizeof(*apex));
    unsigned char *ape_buf = (unsigned char *)malloc(APE_FILE_BUF_SZ);
    /* decoded1 doubles as interleaved stereo PCM out (see decode_chunk abuf). */
    int32_t *decoded0 = (int32_t *)malloc(APE_BLOCKS_PER_LOOP * sizeof(int32_t));
    int32_t *decoded1 = (int32_t *)malloc(APE_BLOCKS_PER_LOOP * sizeof(int32_t));

    FILE *f = NULL;
    esp_err_t play_ret = ESP_OK;

    if (!filterbuf64 || !apectrl || !apex || !ape_buf || !decoded0 || !decoded1) {
        ESP_LOGE(TAG, "APE OOM free=%u largest=%u",
                 (unsigned)esp_get_free_heap_size(),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        play_ret = ESP_ERR_NO_MEM;
        goto cleanup;
    }

    f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        play_ret = ESP_FAIL;
        goto cleanup;
    }

    audio_sink_begin_play();

    unsigned char header[1024];
    if (mc_fread(header, 1, sizeof(header), f) != sizeof(header)
        || ape_parseheaderbuf(header, apex) != 0) {
        play_ret = ESP_ERR_NOT_SUPPORTED;
        goto cleanup;
    }

    if (apex->bps != 16 || apex->fileversion < APE_MIN_VERSION
        || apex->fileversion > APE_MAX_VERSION) {
        play_ret = ESP_ERR_NOT_SUPPORTED;
        goto cleanup;
    }

    if (!apex->seektable && apex->totalframes > 0) {
        apex->seektable = (uint32_t *)malloc(apex->totalframes * sizeof(uint32_t));
        if (apex->seektable) {
            uint32_t st_pos = apex->junklength + apex->descriptorlength + apex->headerlength;
            mc_fseek(f, (long)st_pos, SEEK_SET);
            mc_fread(apex->seektable, sizeof(uint32_t), apex->totalframes, f);
        }
    }

    uint32_t totalsamples;
    if (apex->totalframes > 1) {
        totalsamples = apex->finalframeblocks
            + apex->blocksperframe * (apex->totalframes - 1);
    } else {
        totalsamples = apex->finalframeblocks;
    }
    apex->totalsamples = totalsamples;

    apectrl->bps = (uint16_t)apex->bps;
    apectrl->samplerate = apex->samplerate;
    apectrl->totsec = apex->samplerate ? (totalsamples / apex->samplerate) : 0;
    apectrl->outsamples = APE_BLOCKS_PER_LOOP * 2;
    apectrl->datastart = apex->firstframe;

    mc_fseek(f, 0, SEEK_END);
    long file_size = mc_ftell(f);
    if (apectrl->totsec > 0 && file_size > (long)apex->firstframe) {
        apectrl->bitrate = (uint32_t)(((uint64_t)(file_size - (long)apex->firstframe) * 8)
                                      / apectrl->totsec);
    }

    music_info.total_sec = (uint16_t)apectrl->totsec;
    music_info.bitrate = apectrl->bitrate;
    music_info.samplerate = apectrl->samplerate;
    music_info.bit_depth = (uint8_t)apectrl->bps;
    music_info.current_sec = 0;

    play_ret = audio_sink_set_output_rate(apex->samplerate);
    ESP_LOGI(TAG, "APE %s: %luHz %dch", fname,
             (unsigned long)apex->samplerate, apex->channels);
    if (play_ret != ESP_OK) {
        goto cleanup;
    }

    music_ctrl.file = f;
    s_apex = apex;
    s_ape_buffer = ape_buf;
    s_decoded0 = decoded0;
    s_decoded1 = decoded1;

    mc_fseek(f, (long)apex->firstframe, SEEK_SET);
    int bytesinbuffer = (int)mc_fread(ape_buf, 1, APE_FILE_BUF_SZ, f);
    unsigned char *ape_readptr = ape_buf;

    /* MuseCube: firstbyte=3 at start of frame data (entropy reads LE words 3?0). */
    int firstbyte = 3;
    int bytesconsumed = 0;
    int currentframe = 0;
    int nblocks = 0;
    s_ape_seek_flag = 0;

    ESP_LOGI(TAG, "APE decode start: filterbuf64=%p apex=%p comp=%lu frames=%lu",
             (void *)filterbuf64, (void *)apex,
             (unsigned long)apex->compressiontype, (unsigned long)apex->totalframes);

    while (play_ret == ESP_OK && !audio_sink_play_aborted()) {
        if (s_ape_seek_flag) {
            s_ape_seek_flag = 0;
            s_bytesinbuffer = bytesinbuffer;
            s_ape_readptr = ape_readptr;
            s_firstbyte = firstbyte;
            s_bytesconsumed = bytesconsumed;
            s_currentframe = currentframe;
            s_nblocks = nblocks;
            ape_apply_seek(s_ape_target_sec);
            bytesinbuffer = s_bytesinbuffer;
            ape_readptr = s_ape_readptr;
            firstbyte = s_firstbyte;
            bytesconsumed = s_bytesconsumed;
            currentframe = s_currentframe;
            nblocks = s_nblocks;
            continue;
        }

        if (ape_refill(f, ape_buf, &ape_readptr, &bytesinbuffer) != 0) {
            ESP_LOGE(TAG, "APE buf underrun before decode");
            play_ret = ESP_FAIL;
            break;
        }

        if (nblocks <= 0) {
            if (currentframe >= (int)apex->totalframes) {
                break;
            }
            if (bytesinbuffer < 64) {
                /* Need frame header bytes; try one more top-up then stop cleanly. */
                ape_refill(f, ape_buf, &ape_readptr, &bytesinbuffer);
                if (bytesinbuffer < 64) {
                    break;
                }
            }
            nblocks = (currentframe == (int)apex->totalframes - 1)
                ? (int)apex->finalframeblocks
                : (int)apex->blocksperframe;
            apex->currentframeblocks = nblocks;
            init_frame_decoder(apex, ape_readptr, &firstbyte, &bytesconsumed);
            if (bytesconsumed > bytesinbuffer) {
                ESP_LOGE(TAG, "APE frame header overread: need=%d have=%d",
                         bytesconsumed, bytesinbuffer);
                play_ret = ESP_FAIL;
                break;
            }
            ape_readptr += bytesconsumed;
            bytesinbuffer -= bytesconsumed;
            currentframe++;
        }

        if (nblocks <= 0) {
            continue;
        }

        if (ape_refill(f, ape_buf, &ape_readptr, &bytesinbuffer) != 0) {
            ESP_LOGE(TAG, "APE buf underrun before chunk");
            play_ret = ESP_FAIL;
            break;
        }

        int blockstodecode = nblocks > APE_BLOCKS_PER_LOOP ? APE_BLOCKS_PER_LOOP : nblocks;
        int res = decode_chunk(apex, ape_readptr, &firstbyte, &bytesconsumed,
                               decoded0, decoded1, blockstodecode);
        if (res != 0) {
            play_ret = ESP_FAIL;
            break;
        }
        if (bytesconsumed > bytesinbuffer) {
            ESP_LOGE(TAG, "APE chunk overread: need=%d have=%d",
                     bytesconsumed, bytesinbuffer);
            play_ret = ESP_FAIL;
            break;
        }

        /* decode_chunk already packs L/R (or mono?stereo) into decoded1 as int16. */
        play_ret = mc_write_pcm(decoded1,
                                (size_t)blockstodecode * 2u * sizeof(int16_t),
                                PCM_WRITE_TIMEOUT_MS);
        if (play_ret != ESP_OK) {
            break;
        }

        ape_readptr += bytesconsumed;
        bytesinbuffer -= bytesconsumed;
        nblocks -= blockstodecode;

        s_currentframe = currentframe;
        s_nblocks = nblocks;
        ape_update_curtime();
        /* Do not yield every chunk: APE decode is heavy and BT ring underruns
         * when LVGL steals the shared SPI between chunks. mc_write_pcm already
         * blocks when the ring is full (natural pacing). */
    }

    if (audio_sink_play_aborted()) {
        play_ret = ESP_ERR_INVALID_STATE;
    }

cleanup:
    music_ctrl.file = NULL;
    s_apex = NULL;
    s_ape_buffer = NULL;
    s_decoded0 = NULL;
    s_decoded1 = NULL;
    s_ape_readptr = NULL;

    free(filterbuf64);
    filterbuf64 = NULL;
    if (apex) {
        free(apex->seektable);
        free(apex);
    }
    free(apectrl);
    apectrl = NULL;
    free(ape_buf);
    free(decoded0);
    free(decoded1);
    if (f) {
        mc_fclose(f);
    }

    if (play_ret == ESP_ERR_INVALID_STATE || play_ret != ESP_OK) {
        return;
    }
    audio_sink_finish_play();
}
