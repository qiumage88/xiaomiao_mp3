/**
 * @file mp3.c
 * @brief MP3 decode - MuseCube Apps_Music API (ESP port).
 */
#include "mp3.h"

#include <stdlib.h>
#include <string.h>

#include "apps_music.h"
#include "audio_sink.h"
#include "esp_log.h"
#include "mp3dec.h"
#include "music_io.h"

static const char *TAG = "mp3";

#define MP3_READBUF_SIZE   (2 * 1024)
#define MP3_MAX_DECODE_ERR 64
#define MP3_PCM_SAMPLES    (MAX_NCHAN * MAX_NGRAN * MAX_NSAMP)

__mp3ctrl *mp3ctrl;

static unsigned char *s_read_ptr;
static int s_bytes_left;
static int s_eof;
static unsigned char *s_read_buf;
static long s_mp3_file_size;
static volatile uint8_t s_mp3_seek_pending;
static volatile uint32_t s_mp3_seek_pos;

static void mp3_reset_stream_state(void)
{
    s_bytes_left = 0;
    s_eof = 0;
    s_read_ptr = s_read_buf;
}

/** Queue seek — FILE* must only be touched on Music_Task. */
uint32_t mp3_file_seek(uint32_t pos)
{
    if (!mp3ctrl || s_mp3_file_size <= 0) {
        return 0;
    }
    if (pos > (uint32_t)s_mp3_file_size) {
        pos = (uint32_t)s_mp3_file_size;
    }
    if (pos < mp3ctrl->datastart) {
        pos = mp3ctrl->datastart;
    }
    s_mp3_seek_pos = pos;
    s_mp3_seek_pending = 1;
    return pos;
}

void mp3_seek_sec(uint32_t target_sec)
{
    if (!mp3ctrl || mp3ctrl->totsec == 0
        || s_mp3_file_size <= (long)mp3ctrl->datastart) {
        return;
    }
    if (target_sec >= mp3ctrl->totsec) {
        target_sec = mp3ctrl->totsec - 1;
    }
    uint32_t data_size = (uint32_t)s_mp3_file_size - mp3ctrl->datastart;
    uint32_t pos = mp3ctrl->datastart
        + (uint32_t)(((uint64_t)target_sec * data_size) / mp3ctrl->totsec);
    mp3_file_seek(pos);
    mp3ctrl->cursec = target_sec;
    music_info.current_sec = (uint16_t)target_sec;
}

static void mp3_apply_pending_seek(FILE *f)
{
    if (!s_mp3_seek_pending || !f) {
        return;
    }
    s_mp3_seek_pending = 0;
    uint32_t pos = s_mp3_seek_pos;
    if (pos > (uint32_t)s_mp3_file_size) {
        pos = (uint32_t)s_mp3_file_size;
    }
    if (mp3ctrl && pos < mp3ctrl->datastart) {
        pos = mp3ctrl->datastart;
    }
    mc_fseek(f, (long)pos, SEEK_SET);
    mp3_reset_stream_state();
}

static void mp3_update_curtime(void)
{
    if (!music_ctrl.file || !mp3ctrl) {
        return;
    }
    long fpos = mc_ftell(music_ctrl.file);
    if (fpos < 0) {
        return;
    }

    long file_size = s_mp3_file_size;
    if (file_size <= 0) {
        return;
    }

    uint32_t data_pos = 0;
    if ((uint32_t)fpos > mp3ctrl->datastart) {
        data_pos = (uint32_t)fpos - mp3ctrl->datastart;
    }

    if (file_size <= (long)mp3ctrl->datastart || mp3ctrl->totsec == 0) {
        return;
    }
    uint32_t data_size = (uint32_t)file_size - mp3ctrl->datastart;
    mp3ctrl->cursec = (uint32_t)(((uint64_t)data_pos * mp3ctrl->totsec) / data_size);
    music_info.current_sec = (uint16_t)mp3ctrl->cursec;
}

static void mp3_estimate_totsec(uint32_t bitrate)
{
    if (!mp3ctrl || bitrate == 0 || s_mp3_file_size <= (long)mp3ctrl->datastart) {
        return;
    }

    uint32_t data_size = (uint32_t)s_mp3_file_size - mp3ctrl->datastart;
    mp3ctrl->totsec = (uint32_t)(((uint64_t)data_size * 8ULL) / (uint64_t)bitrate);
    music_info.total_sec = (uint16_t)mp3ctrl->totsec;
}

void mp3_play_song_task(uint8_t *fname)
{
    audio_sink_begin_play();
    mp3ctrl = (__mp3ctrl *)calloc(1, sizeof(__mp3ctrl));
    if (!mp3ctrl) {
        return;
    }

    FILE *f = mc_fopen((const char *)fname, "rb");
    if (!f) {
        free(mp3ctrl);
        mp3ctrl = NULL;
        return;
    }

    int id3 = mc_skip_id3v2(f);
    mp3ctrl->datastart = (uint32_t)(id3 > 0 ? id3 : 0);

    long after_id3 = mc_ftell(f);
    mc_fseek(f, 0, SEEK_END);
    s_mp3_file_size = mc_ftell(f);
    if (after_id3 >= 0) {
        mc_fseek(f, after_id3, SEEK_SET);
    } else {
        mc_fseek(f, (long)mp3ctrl->datastart, SEEK_SET);
    }

    unsigned char *read_buf = (unsigned char *)malloc(MP3_READBUF_SIZE);
    short *out_buf = (short *)malloc(MP3_PCM_SAMPLES * sizeof(short));
    int16_t *stereo_buf = (int16_t *)malloc(MP3_PCM_SAMPLES * sizeof(int16_t));
    if (!read_buf || !out_buf || !stereo_buf) {
        free(read_buf);
        free(out_buf);
        free(stereo_buf);
        free(mp3ctrl);
        mp3ctrl = NULL;
        mc_fclose(f);
        return;
    }

    s_read_buf = read_buf;
    HMP3Decoder decoder = MP3InitDecoder();
    if (!decoder) {
        free(read_buf);
        free(out_buf);
        free(stereo_buf);
        free(mp3ctrl);
        mp3ctrl = NULL;
        s_read_buf = NULL;
        mc_fclose(f);
        return;
    }

    music_ctrl.file = f;
    music_info.bit_depth = 16;
    music_info.current_sec = 0;
    s_mp3_seek_pending = 0;
    mp3_reset_stream_state();

    unsigned char *read_ptr = read_buf;
    int bytes_left = 0;
    int eof = 0;
    int out_of_data = 0;
    int decode_errors = 0;
    uint32_t sample_rate = 0;
    esp_err_t play_ret = ESP_OK;

    while (!out_of_data) {
        if (audio_sink_play_aborted()) {
            play_ret = ESP_ERR_INVALID_STATE;
            break;
        }

        mp3_apply_pending_seek(f);

        /* Pick up stream state after seek */
        read_ptr = s_read_ptr ? s_read_ptr : read_buf;
        bytes_left = s_bytes_left;
        eof = s_eof;

        if (bytes_left < 2 * MAINBUF_SIZE && !eof) {
            memmove(read_buf, read_ptr, (size_t)bytes_left);
            int n_read = (int)mc_fread(read_buf + bytes_left, 1, MP3_READBUF_SIZE - bytes_left, f);
            bytes_left += n_read;
            read_ptr = read_buf;
            if (n_read == 0) {
                eof = 1;
            }
        }

        int offset = MP3FindSyncWord(read_ptr, bytes_left);
        if (offset < 0) {
            if (!eof && bytes_left < (int)(MP3_READBUF_SIZE / 2)) {
                continue;
            }
            out_of_data = 1;
            break;
        }
        read_ptr += offset;
        bytes_left -= offset;

        int err = MP3Decode(decoder, &read_ptr, &bytes_left, out_buf, 0);
        if (err) {
            if (err == ERR_MP3_MAINDATA_UNDERFLOW) {
                continue;
            }
            if (err == ERR_MP3_INDATA_UNDERFLOW || err == ERR_MP3_FREE_BITRATE_SYNC) {
                out_of_data = 1;
                break;
            }
            decode_errors++;
            if (decode_errors >= MP3_MAX_DECODE_ERR) {
                play_ret = ESP_FAIL;
                out_of_data = 1;
            } else if (bytes_left > 0) {
                read_ptr++;
                bytes_left--;
            } else {
                out_of_data = 1;
            }
            continue;
        }
        decode_errors = 0;

        MP3FrameInfo info;
        MP3GetLastFrameInfo(decoder, &info);
        if (info.samprate == 0 || info.nChans == 0 || info.outputSamps == 0) {
            continue;
        }

        if (sample_rate != (uint32_t)info.samprate) {
            sample_rate = (uint32_t)info.samprate;
            mp3ctrl->samplerate = sample_rate;
            music_info.samplerate = sample_rate;
            play_ret = audio_sink_set_output_rate(sample_rate);
            if (play_ret != ESP_OK) {
                break;
            }
            ESP_LOGI(TAG, "MP3 %s: %luHz %uch", fname, (unsigned long)sample_rate, info.nChans);
        }

        if ((uint32_t)info.bitrate != mp3ctrl->bitrate) {
            mp3ctrl->bitrate = (uint32_t)info.bitrate;
            music_info.bitrate = mp3ctrl->bitrate;
            if (mp3ctrl->totsec == 0 && info.bitrate > 0) {
                mp3_estimate_totsec((uint32_t)info.bitrate);
            }
        }

        size_t sample_pairs = (size_t)info.outputSamps / (size_t)info.nChans;
        if (info.nChans == 1) {
            for (size_t i = 0; i < sample_pairs; i++) {
                stereo_buf[i * 2] = out_buf[i];
                stereo_buf[i * 2 + 1] = out_buf[i];
            }
            play_ret = mc_write_stereo(stereo_buf, sample_pairs, PCM_WRITE_TIMEOUT_MS);
        } else {
            play_ret = mc_write_pcm(out_buf, (size_t)info.outputSamps * sizeof(short),
                                                   PCM_WRITE_TIMEOUT_MS);
        }
        if (play_ret != ESP_OK) {
            break;
        }
        s_read_ptr = read_ptr;
        s_bytes_left = bytes_left;
        s_eof = eof;
        mp3_update_curtime();
        /* Yield only when BT/I2S sink is keeping up  -  avoid starving decode. */
        mc_yield();
    }

    MP3FreeDecoder(decoder);
    free(read_buf);
    free(out_buf);
    free(stereo_buf);
    s_read_buf = NULL;
    s_read_ptr = NULL;
    music_ctrl.file = NULL;
    mc_fclose(f);
    free(mp3ctrl);
    mp3ctrl = NULL;

    if (play_ret == ESP_ERR_INVALID_STATE || play_ret == ESP_FAIL) {
        return;
    }
    audio_sink_finish_play();
}
