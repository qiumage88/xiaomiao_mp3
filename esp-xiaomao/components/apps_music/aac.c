/**
 * @file aac.c
 * @brief AAC decode - MuseCube Apps_Music API (ESP port).
 */
#include "aac.h"

#include <stdlib.h>
#include <string.h>

#include "aacdec.h"
#include "apps_music.h"
#include "audio_sink.h"
#include "esp_log.h"
#include "music_io.h"

static const char *TAG = "aac";

#define AAC_FILE_BUF_SZ          (10 * 1024)
/* Helix: nChans * 1024 * (SBR ? 2 : 1)  -  stereo+SBR needs 4096 shorts. */
#define AAC_OUT_SHORTS           (2048 * 2)
#define AAC_MAX_DECODE_ERR       64
/** After FlushCodec, overlap-add is cold  -  mute a couple frames to avoid pops. */
#define AAC_PRIME_AFTER_FLUSH    2

__aacctrl *aacctrl;

static HAACDecoder s_aac_decoder;
static unsigned char *s_aac_buffer;
static unsigned char *s_aac_readptr;
static int s_aac_bytesleft;
static int s_aac_eof;
static long s_aac_file_size;
static volatile uint8_t s_aac_seek_pending;
static volatile uint32_t s_aac_seek_pos;

static void aac_reset_stream_state(void)
{
    s_aac_bytesleft = 0;
    s_aac_eof = 0;
    s_aac_readptr = s_aac_buffer;
}

uint32_t aac_file_seek(uint32_t pos)
{
    if (!aacctrl || s_aac_file_size <= 0) {
        return 0;
    }
    if (pos > (uint32_t)s_aac_file_size) {
        pos = (uint32_t)s_aac_file_size;
    }
    if (pos < aacctrl->datastart) {
        pos = aacctrl->datastart;
    }
    s_aac_seek_pos = pos;
    s_aac_seek_pending = 1;
    return pos;
}

void aac_seek_sec(uint32_t target_sec)
{
    if (!aacctrl || aacctrl->totsec == 0
        || s_aac_file_size <= (long)aacctrl->datastart) {
        return;
    }
    if (target_sec >= aacctrl->totsec) {
        target_sec = aacctrl->totsec - 1;
    }
    uint32_t data_size = (uint32_t)s_aac_file_size - aacctrl->datastart;
    uint32_t pos = aacctrl->datastart
        + (uint32_t)(((uint64_t)target_sec * data_size) / aacctrl->totsec);
    aac_file_seek(pos);
    aacctrl->cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
}

static void aac_apply_pending_seek(FILE *f)
{
    if (!s_aac_seek_pending || !f) {
        return;
    }
    s_aac_seek_pending = 0;
    uint32_t pos = s_aac_seek_pos;
    if (pos > (uint32_t)s_aac_file_size) {
        pos = (uint32_t)s_aac_file_size;
    }
    if (aacctrl && pos < aacctrl->datastart) {
        pos = aacctrl->datastart;
    }
    mc_fseek(f, (long)pos, SEEK_SET);
    aac_reset_stream_state();
    if (s_aac_decoder) {
        AACFlushCodec(s_aac_decoder);
    }
}

static void aac_update_curtime(void)
{
    if (!music_ctrl.file || !aacctrl || aacctrl->totsec == 0 || s_aac_file_size <= 0) {
        return;
    }
    long abs_pos = mc_ftell(music_ctrl.file);
    long fpos = abs_pos;
    if (fpos < (long)aacctrl->datastart) {
        fpos = 0;
    } else {
        fpos -= (long)aacctrl->datastart;
    }

    long data_size = s_aac_file_size - (long)aacctrl->datastart;
    if (data_size <= 0) {
        return;
    }
    aacctrl->cursec = (uint32_t)(((uint64_t)fpos * aacctrl->totsec) / (uint64_t)data_size);
    music_info.current_sec = (uint16_t)aacctrl->cursec;
}

static void aac_estimate_totsec(uint32_t bitrate)
{
    if (!aacctrl || bitrate == 0 || s_aac_file_size <= (long)aacctrl->datastart) {
        return;
    }
    uint32_t data_size = (uint32_t)(s_aac_file_size - (long)aacctrl->datastart);
    aacctrl->totsec = (uint32_t)(((uint64_t)data_size * 8ULL) / (uint64_t)bitrate);
    music_info.total_sec = (uint16_t)aacctrl->totsec;
}

static esp_err_t aac_write_pcm(short *out_buf, int16_t *stereo_buf,
                               const AACFrameInfo *info)
{
    if (!info || info->nChans < 1 || info->nChans > 2 || info->outputSamps <= 0) {
        return ESP_OK;
    }
    if ((size_t)info->outputSamps > (size_t)AAC_OUT_SHORTS) {
        ESP_LOGW(TAG, "AAC outputSamps %d > buf %d  -  clamp",
                 info->outputSamps, AAC_OUT_SHORTS);
        return ESP_OK;
    }

    if (info->nChans == 1) {
        size_t frames = (size_t)info->outputSamps;
        for (size_t i = 0; i < frames; i++) {
            stereo_buf[i * 2] = out_buf[i];
            stereo_buf[i * 2 + 1] = out_buf[i];
        }
        return mc_write_stereo(stereo_buf, frames, PCM_WRITE_TIMEOUT_MS);
    }

    return mc_write_pcm(out_buf, (size_t)info->outputSamps * sizeof(short),
                        PCM_WRITE_TIMEOUT_MS);
}

static esp_err_t aac_write_silence(size_t stereo_frames)
{
    /* Small stack silence  -  write in chunks if needed. */
    int16_t z[256];
    memset(z, 0, sizeof(z));
    size_t left = stereo_frames;
    while (left > 0) {
        size_t n = left > 128 ? 128 : left;
        esp_err_t ret = mc_write_stereo(z, n, PCM_WRITE_TIMEOUT_MS);
        if (ret != ESP_OK) {
            return ret;
        }
        left -= n;
    }
    return ESP_OK;
}

void aac_play_song_task(uint8_t *fname)
{
    aacctrl = (__aacctrl *)calloc(1, sizeof(__aacctrl));
    if (!aacctrl) {
        return;
    }

    FILE *f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        free(aacctrl);
        aacctrl = NULL;
        return;
    }

    mc_fseek(f, 0, SEEK_END);
    s_aac_file_size = mc_ftell(f);
    mc_fseek(f, 0, SEEK_SET);
    aacctrl->datastart = 0;
    aacctrl->bit_depth = 16;

    unsigned char *read_buf = (unsigned char *)malloc(AAC_FILE_BUF_SZ);
    short *out_buf = (short *)malloc(AAC_OUT_SHORTS * sizeof(short));
    int16_t *stereo_buf = (int16_t *)malloc(AAC_OUT_SHORTS * sizeof(int16_t));
    if (!read_buf || !out_buf || !stereo_buf) {
        free(read_buf);
        free(out_buf);
        free(stereo_buf);
        free(aacctrl);
        aacctrl = NULL;
        mc_fclose(f);
        return;
    }

    HAACDecoder decoder = AACInitDecoder();
    if (!decoder) {
        free(read_buf);
        free(out_buf);
        free(stereo_buf);
        free(aacctrl);
        aacctrl = NULL;
        mc_fclose(f);
        return;
    }

    audio_sink_begin_play();

    s_aac_decoder = decoder;
    s_aac_buffer = read_buf;
    music_ctrl.file = f;
    music_info.bit_depth = 16;
    music_info.current_sec = 0;
    s_aac_seek_pending = 0;
    aac_reset_stream_state();

    unsigned char *read_ptr = read_buf;
    int bytes_left = 0;
    int eof = 0;
    int out_of_data = 0;
    int decode_errors = 0;
    int prime_after_flush = 0;
    uint32_t sample_rate = 0;
    esp_err_t play_ret = ESP_OK;

    while (!out_of_data) {
        if (audio_sink_play_aborted()) {
            play_ret = ESP_ERR_INVALID_STATE;
            break;
        }

        aac_apply_pending_seek(f);

        /* Pick up stream state after seek */
        read_ptr = s_aac_readptr ? s_aac_readptr : read_buf;
        bytes_left = s_aac_bytesleft;
        eof = s_aac_eof;

        if (bytes_left < AAC_MAINBUF_SIZE * 2 && !eof) {
            memmove(read_buf, read_ptr, (size_t)bytes_left);
            int n_read = (int)mc_fread(read_buf + bytes_left, 1,
                                       AAC_FILE_BUF_SZ - bytes_left, f);
            bytes_left += n_read;
            read_ptr = read_buf;
            if (n_read == 0) {
                eof = 1;
            }
        }

        int offset = AACFindSyncWord(read_ptr, bytes_left);
        if (offset < 0) {
            if (!eof && bytes_left < AAC_FILE_BUF_SZ / 2) {
                /* Force another refill (MuseCube aac_outofdata path). */
                s_aac_readptr = read_ptr;
                s_aac_bytesleft = 0;
                s_aac_eof = eof;
                continue;
            }
            out_of_data = 1;
            break;
        }
        read_ptr += offset;
        bytes_left -= offset;

        memset(out_buf, 0, AAC_OUT_SHORTS * sizeof(short));
        int err = AACDecode(decoder, &read_ptr, &bytes_left, out_buf);
        if (err) {
            /* Bad frame / false sync: flush IMDCT overlap or next frames explode. */
            AACFlushCodec(decoder);
            prime_after_flush = AAC_PRIME_AFTER_FLUSH;
            decode_errors++;
            if (decode_errors >= AAC_MAX_DECODE_ERR) {
                play_ret = ESP_FAIL;
                out_of_data = 1;
                break;
            }
            if (err == ERR_AAC_INDATA_UNDERFLOW && !eof) {
                s_aac_readptr = read_ptr;
                s_aac_bytesleft = 0; /* force refill like MuseCube */
                s_aac_eof = eof;
                continue;
            }
            /* Skip this sync byte and resync  -  do not play the failed buffer. */
            if (bytes_left > 0) {
                read_ptr++;
                bytes_left--;
            }
            s_aac_readptr = read_ptr;
            s_aac_bytesleft = bytes_left;
            s_aac_eof = eof;
            continue;
        }
        decode_errors = 0;

        AACFrameInfo info;
        AACGetLastFrameInfo(decoder, &info);
        if (info.sampRateOut == 0 || info.nChans == 0 || info.outputSamps == 0
            || info.nChans > 2) {
            continue;
        }

        if (sample_rate != (uint32_t)info.sampRateOut) {
            uint32_t prev = sample_rate;
            sample_rate = (uint32_t)info.sampRateOut;
            aacctrl->Samplerate_Out = sample_rate;
            aacctrl->Samplerate_Core = (uint32_t)info.sampRateCore;
            aacctrl->nChans = (uint8_t)info.nChans;
            music_info.samplerate = sample_rate;
            play_ret = audio_sink_set_output_rate(sample_rate);
            if (play_ret != ESP_OK) {
                break;
            }
            if (prev != 0) {
                /* HE-AAC often enables SBR mid-stream (rate doubles)  -  mute one frame. */
                ESP_LOGI(TAG, "AAC rate %lu -> %lu Hz",
                         (unsigned long)prev, (unsigned long)sample_rate);
                prime_after_flush = AAC_PRIME_AFTER_FLUSH;
            } else {
                ESP_LOGI(TAG, "AAC %s: %luHz %uch", fname,
                         (unsigned long)sample_rate, info.nChans);
            }
        }

        if (info.bitRate > 0 && (uint32_t)info.bitRate != aacctrl->bitrate) {
            aacctrl->bitrate = (uint32_t)info.bitRate;
            music_info.bitrate = aacctrl->bitrate;
            if (aacctrl->totsec == 0) {
                aac_estimate_totsec(aacctrl->bitrate);
            }
        }
        aacctrl->outputSamps = (uint16_t)info.outputSamps;

        size_t frames = (size_t)info.outputSamps / (size_t)info.nChans;
        if (prime_after_flush > 0) {
            prime_after_flush--;
            play_ret = aac_write_silence(frames);
        } else {
            play_ret = aac_write_pcm(out_buf, stereo_buf, &info);
        }
        if (play_ret != ESP_OK) {
            break;
        }
        s_aac_readptr = read_ptr;
        s_aac_bytesleft = bytes_left;
        s_aac_eof = eof;
        aac_update_curtime();
    }

    AACFreeDecoder(decoder);
    s_aac_decoder = NULL;
    s_aac_buffer = NULL;
    free(read_buf);
    free(out_buf);
    free(stereo_buf);
    music_ctrl.file = NULL;
    mc_fclose(f);
    free(aacctrl);
    aacctrl = NULL;

    if (play_ret == ESP_ERR_INVALID_STATE || play_ret == ESP_FAIL) {
        return;
    }
    audio_sink_finish_play();
}
