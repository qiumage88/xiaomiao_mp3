/**
 * @file       apps_music.c
 * @brief      MuseCube Apps_Music orchestrator — playlist + dispatch + Music_Task.
 */
#include "apps_music.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>

#include "aac.h"
#include "aiff.h"
#include "ape.h"
#include "audio_sink.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "flac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mp3.h"
#include "music_io.h"
#include "music_nav.h"
#include "sd_io.h"
#include "wav.h"
#include "xiaomiao_board.h"
#include "xiaomiao_features.h"
#if XIAOMIAO_FEATURE_MIDI
#include "midi.h"
#endif

static const char *s_tag = "apps_music";

#define PATH_BUF_SIZE          (sizeof(XIAOMIAO_MUSIC_DIR) + 1 + 256)
#define MUSIC_TASK_STACK_SIZE  (12 * 1024)
#define MUSIC_TASK_PRIORITY    15  /* > LVGL(5); feed A2DP ring under FLAC/SPI */
#define MUSIC_TASK_CORE        0

volatile uint8_t Music_Status = Music_None;
volatile uint8_t Music_Suspend_Flag = 0;
uint8_t          Music_Switch_Method = Play_In_Order;
char            *chosen_file_path = NULL;

musicctrl_t music_ctrl;
musicinfo_t music_info;

static uint8_t  *s_pname;
static uint16_t  s_total_files;
static uint16_t  s_current_index;
static uint8_t   s_current_format;
static char      s_display_name_buf[NAME_LEN_MAX];
static char      s_title_scratch[NAME_LEN_MAX];
static char      s_filename_scratch[256];

static TaskHandle_t  s_music_task;
static volatile bool s_track_finished;
static bool          s_intent_playing;
/** >=0: list/UI forced this absolute index; wins over Song_End auto-next. */
static volatile int32_t s_force_track = -1;

/** UI time cache — survives catalog_acquire / list enter; refresh on track change. */
static uint16_t s_cached_total_sec;
static uint16_t s_cached_current_sec;

static uint8_t get_file_format(const char *ext);
static const char *get_extension(const char *fname);
static void update_display_name(const char *fname);
static void update_current_song_info(void);

static bool apply_force_track_if_any(void)
{
    int32_t t = s_force_track;
    if (t < 0) {
        return false;
    }
    s_force_track = -1;
    chosen_file_path_free();
    if (s_total_files == 0 || (uint32_t)t >= s_total_files) {
        return false;
    }
    s_current_index = (uint16_t)t;
    update_current_song_info();
    return true;
}

static bool entry_is_music(const struct dirent *entry, uint8_t *fmt_out)
{
    if (!entry || strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
        return false;
    }
    if (entry->d_type == DT_DIR) {
        return false;
    }
    uint8_t fmt = get_file_format(get_extension(entry->d_name));
    if (fmt == 0) {
        return false;
    }
    if (fmt_out) {
        *fmt_out = fmt;
    }
    return true;
}

static uint16_t catalog_count_only(void)
{
    DIR *dir = sd_io_opendir(XIAOMIAO_MUSIC_DIR);
    if (!dir) {
        return 0;
    }
    uint16_t n = 0;
    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL) {
        if (entry_is_music(entry, NULL)) {
            n++;
        }
    }
    sd_io_closedir(dir);
    return n;
}

/** Load absolute track into path / display / format (no heap playlist). */
static bool load_track_at(uint16_t abs_idx)
{
    if (s_total_files == 0 || abs_idx >= s_total_files) {
        return false;
    }
    DIR *dir = sd_io_opendir(XIAOMIAO_MUSIC_DIR);
    if (!dir) {
        return false;
    }
    uint16_t seen = 0;
    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL) {
        uint8_t fmt = 0;
        if (!entry_is_music(entry, &fmt)) {
            continue;
        }
        if (seen == abs_idx) {
            if (s_pname) {
                snprintf((char *)s_pname, PATH_BUF_SIZE, "%s/%s",
                         XIAOMIAO_MUSIC_DIR, entry->d_name);
            }
            s_current_format = fmt;
            update_display_name(entry->d_name);
            music_info.file_format = fmt;
            music_info.music_name = s_display_name_buf;
            music_info.artist_name = NULL;
            sd_io_closedir(dir);
            return true;
        }
        seen++;
    }
    sd_io_closedir(dir);
    return false;
}

uint16_t apps_music_fill_page(uint16_t start_idx, apps_music_entry_t *out, uint16_t max_n)
{
    if (!out || max_n == 0 || s_total_files == 0 || start_idx >= s_total_files) {
        return 0;
    }
    DIR *dir = sd_io_opendir(XIAOMIAO_MUSIC_DIR);
    if (!dir) {
        return 0;
    }
    uint16_t seen = 0;
    uint16_t loaded = 0;
    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL && loaded < max_n) {
        uint8_t fmt = 0;
        if (!entry_is_music(entry, &fmt)) {
            continue;
        }
        if (seen < start_idx) {
            seen++;
            continue;
        }
        strncpy(out[loaded].name, entry->d_name, APPS_MUSIC_NAME_MAX - 1);
        out[loaded].name[APPS_MUSIC_NAME_MAX - 1] = '\0';
        out[loaded].format = fmt;
        loaded++;
        seen++;
    }
    sd_io_closedir(dir);
    return loaded;
}

static void fname_to_title(const char *fname, char *out, size_t out_sz)
{
    size_t len = strnlen(fname, out_sz - 1);
    memcpy(out, fname, len);
    out[len] = '\0';
    char *dot = strrchr(out, '.');
    if (dot) {
        *dot = '\0';
    }
}

void chosen_file_path_free(void)
{
    free(chosen_file_path);
    chosen_file_path = NULL;
}

void music_mark_track_finished(void)
{
    s_track_finished = true;
}

void music_nav_after_song(void)
{
    if (Music_Status == Song_Error) {
        s_force_track = -1;
        Music_Status = Music_Exit;
        return;
    }
    /* Forced index (list select) beats End/File/Next — arm before stop. */
    if (s_force_track >= 0) {
        apply_force_track_if_any();
        music_mark_track_finished();
        Music_Status = s_intent_playing ? Song_Prepare : Music_Exit;
        return;
    }
    if (Music_Status == Song_File) {
        if (chosen_file_path) {
            play_specific_song(chosen_file_path);
            chosen_file_path_free();
        }
        music_mark_track_finished();
        Music_Status = s_intent_playing ? Song_Prepare : Music_Exit;
        return;
    }
    if (Music_Status == Song_End) {
        music_mark_track_finished();
        if (chosen_file_path) {
            play_specific_song(chosen_file_path);
            chosen_file_path_free();
        } else if (Music_Switch_Method == Play_In_Order) {
            play_next_song();
        } else if (Music_Switch_Method == Play_Randomly) {
            play_random_song();
        } else if (Music_Switch_Method == Play_Repeatly) {
            play_same_song();
        }
        Music_Status = s_intent_playing ? Song_Prepare : Music_Exit;
        return;
    }
    if (Music_Status == Song_Next) {
        chosen_file_path_free();
        play_next_song();
        music_mark_track_finished();
        Music_Status = s_intent_playing ? Song_Prepare : Music_Exit;
        return;
    }
    if (Music_Status == Song_Previous) {
        chosen_file_path_free();
        play_previous_song();
        music_mark_track_finished();
        Music_Status = s_intent_playing ? Song_Prepare : Music_Exit;
        return;
    }
    if (Music_Status == Music_Exit) {
        /* stay until clear */
    }
}

/* ---- Format helpers ---- */

static uint8_t get_file_format(const char *ext)
{
    char ext_lower[5];
    int i;
    for (i = 0; i < 4 && ext[i]; i++) {
        ext_lower[i] = (char)tolower((unsigned char)ext[i]);
    }
    ext_lower[i] = 0;

    if (strcmp(ext_lower, "wav") == 0)  return FORMAT_WAV;
    if (strcmp(ext_lower, "mp3") == 0)  return FORMAT_MP3;
    if (strcmp(ext_lower, "flac") == 0) return FORMAT_FLAC;
    if (strcmp(ext_lower, "aac") == 0)  return FORMAT_AAC;
    if (strcmp(ext_lower, "m4a") == 0)  return FORMAT_AAC;
    if (strcmp(ext_lower, "ape") == 0)  return FORMAT_APE;
    if (strcmp(ext_lower, "aif") == 0)  return FORMAT_AIFF;
    if (strcmp(ext_lower, "aiff") == 0) return FORMAT_AIFF;
    return 0;
}

static const char *get_extension(const char *fname)
{
    const char *dot = strrchr(fname, '.');
    return dot ? dot + 1 : "";
}

static void update_display_name(const char *fname)
{
    fname_to_title(fname, s_display_name_buf, sizeof(s_display_name_buf));
}

static void music_time_cache_reset(void)
{
    s_cached_total_sec = 0;
    s_cached_current_sec = 0;
    music_info.total_sec = 0;
    music_info.current_sec = 0;
}

static void update_current_song_info(void)
{
    if (!load_track_at(s_current_index)) {
        s_current_format = 0;
        music_time_cache_reset();
        return;
    }
    music_time_cache_reset();
    music_info.bitrate = 0;
    music_info.samplerate = 0;
    music_info.bit_depth = 0;
}

void play_next_song(void)
{
    if (s_total_files == 0) {
        return;
    }
    s_current_index = (s_current_index == s_total_files - 1) ? 0 : (s_current_index + 1);
    update_current_song_info();
}

void play_previous_song(void)
{
    if (s_total_files == 0) {
        return;
    }
    s_current_index = (s_current_index == 0) ? (s_total_files - 1) : (s_current_index - 1);
    update_current_song_info();
}

void play_same_song(void)
{
    if (s_total_files == 0 || s_pname == NULL) {
        return;
    }
    music_info.current_sec = 0;
    s_cached_current_sec = 0;
}

void play_random_song(void)
{
    if (s_total_files == 0) {
        return;
    }
    uint16_t old_index = s_current_index;
    uint16_t new_index;
    if (s_total_files == 1) {
        new_index = 0;
    } else {
        do {
            new_index = (uint16_t)(esp_random() % s_total_files);
        } while (new_index == old_index);
    }
    s_current_index = new_index;
    update_current_song_info();
}

uint8_t play_specific_song(const char *filepath)
{
    const char *slash = strrchr(filepath, '/');
    const char *fname_to_find = slash ? (slash + 1) : filepath;

    if (s_total_files == 0) {
        return 1;
    }

    DIR *dir = sd_io_opendir(XIAOMIAO_MUSIC_DIR);
    if (!dir) {
        return 1;
    }
    uint16_t i = 0;
    struct dirent *entry;
    while ((entry = sd_io_readdir(dir)) != NULL) {
        uint8_t fmt = 0;
        if (!entry_is_music(entry, &fmt)) {
            continue;
        }
        if (strcmp(entry->d_name, fname_to_find) == 0) {
            sd_io_closedir(dir);
            s_current_index = i;
            s_current_format = fmt;
            if (s_pname) {
                strncpy((char *)s_pname, filepath, PATH_BUF_SIZE - 1);
                ((char *)s_pname)[PATH_BUF_SIZE - 1] = '\0';
            }
            update_display_name(entry->d_name);
            music_info.file_format = s_current_format;
            music_info.music_name = s_display_name_buf;
            music_info.artist_name = NULL;
            music_time_cache_reset();
            music_info.bitrate = 0;
            music_info.samplerate = 0;
            music_info.bit_depth = 0;
            return 0;
        }
        i++;
    }
    sd_io_closedir(dir);
    return 1;
}

uint8_t audio_play_prepare(void)
{
    return apps_music_catalog_acquire();
}

uint8_t apps_music_catalog_acquire(void)
{
    Music_Suspend_Flag = 0;

    if (s_pname == NULL) {
        s_pname = (uint8_t *)malloc(PATH_BUF_SIZE);
        if (s_pname == NULL) {
            return 1;
        }
    }

    s_total_files = catalog_count_only();
    if (s_total_files == 0) {
        s_current_index = 0;
        s_current_format = 0;
        return 2;
    }
    if (s_current_index >= s_total_files) {
        s_current_index = 0;
    }
    if (!load_track_at(s_current_index)) {
        return 1;
    }
    /* Keep total_sec / current_sec — opening the playlist must not wipe
     * the in-progress playback time cache used by the player UI. */
    apps_music_ensure_task();
    ESP_LOGI(s_tag, "catalog ready: total=%u (page fill on list UI)",
             (unsigned)s_total_files);
    return 0;
}

void apps_music_catalog_release(void)
{
    /* List page owns its static page buffers; nothing heap-backed to free. */
    ESP_LOGI(s_tag, "catalog release (count=%u)", (unsigned)s_total_files);
}

void audio_play_clear(void)
{
    s_intent_playing = false;
    Music_Status = Music_Exit;
    audio_sink_stop();
    vTaskDelay(pdMS_TO_TICKS(50));

    if (s_pname) {
        free(s_pname);
        s_pname = NULL;
    }
    music_info.music_name = NULL;
    music_time_cache_reset();
    s_total_files = 0;
    s_current_index = 0;
    s_current_format = 0;
    Music_Status = Music_None;
    chosen_file_path_free();
}

void audio_seek(uint32_t target_sec)
{
    uint16_t total = apps_music_get_duration();
    if (total == 0 || music_ctrl.file == NULL) {
        return;
    }
    if (target_sec >= total) {
        target_sec = (uint32_t)total - 1;
    }

    /* Seek is deferred into Music_Task — never touch music_ctrl.file here
     * (UI / LVGL core races the decoder on the same FILE*). */
    switch (music_info.file_format) {
    case FORMAT_WAV:
        wav_seek_sec(target_sec);
        break;
    case FORMAT_MP3:
        mp3_seek_sec(target_sec);
        break;
    case FORMAT_FLAC:
        flac_seek_sec(target_sec);
        break;
    case FORMAT_AAC:
        aac_seek_sec(target_sec);
        break;
    case FORMAT_APE:
        ape_file_seek(target_sec);
        break;
    case FORMAT_AIFF:
        aiff_seek_sec(target_sec);
        break;
    default:
        break;
    }
    music_info.current_sec = (uint16_t)target_sec;
    s_cached_current_sec = (uint16_t)target_sec;
}

/** MuseCube music.c — dispatch by format */
void audio_play_task(void)
{
    if (s_pname == NULL) {
        return;
    }

    /* Song_Prepare / Song_Playing: run format player (blocks until EOF or abort) */
    if (Music_Status == Song_Prepare || Music_Status == Song_Playing) {
        Music_Status = Song_Playing;
        switch (s_current_format) {
        case FORMAT_WAV:
            wav_play_song_task(s_pname);
            break;
        case FORMAT_MP3:
            mp3_play_song_task(s_pname);
            break;
        case FORMAT_FLAC:
            flac_play_song_task(s_pname);
            break;
        case FORMAT_AAC:
            aac_play_song_task(s_pname);
            break;
        case FORMAT_APE:
            ape_play_song_task(s_pname);
            break;
        case FORMAT_AIFF:
            aiff_play_song_task(s_pname);
            break;
        default:
            Music_Status = Song_Next;
            break;
        }
        /* Natural finish → End; list force / UI File|Next|Prev already set. */
        if (Music_Status == Song_Playing) {
            Music_Status = (s_force_track >= 0) ? Song_File : Song_End;
        }
        music_nav_after_song();
        return;
    }

    music_nav_after_song();
}

/* ---- Music_Task (MuseCube music_task.c) ---- */

static void music_task_fn(void *arg)
{
    (void)arg;
    while (1) {
        if (Music_Status == Music_None) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (Music_Status == Music_Init) {
            if (audio_play_prepare()) {
                Music_Status = Music_Exit;
            } else {
                Music_Status = Song_Prepare;
            }
            continue;
        }
        if (Music_Status == Music_Exit) {
            /* Resources released by format cleanup / audio_play_clear */
            Music_Status = Music_None;
            s_intent_playing = false;
            continue;
        }
        audio_play_task();
        if (Music_Status == Song_Prepare || Music_Status == Song_Playing) {
            /* format task may have returned mid-state; yield */
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
}

void apps_music_ensure_task(void)
{
    if (s_music_task) {
        return;
    }
    BaseType_t ok = xTaskCreatePinnedToCore(
        music_task_fn, "Music_Task",
        MUSIC_TASK_STACK_SIZE, NULL,
        MUSIC_TASK_PRIORITY, &s_music_task, MUSIC_TASK_CORE);
    if (ok != pdPASS) {
        ESP_LOGE(s_tag, "Music_Task create failed");
        s_music_task = NULL;
    }
}

static void request_prepare_play(void)
{
#if XIAOMIAO_FEATURE_MIDI
    midi_release();
#endif
    apps_music_ensure_task();
    s_intent_playing = true;
    s_track_finished = false;
    Music_Suspend_Flag = 0;
    if (Music_Status == Song_Playing || Music_Status == Song_Prepare) {
        /* Song_End would auto-advance; keep current track via Song_File. */
        free(chosen_file_path);
        chosen_file_path = s_pname ? strdup((char *)s_pname) : NULL;
        Music_Status = Song_File;
        audio_sink_stop();
        for (int i = 0; i < 50 && Music_Status != Song_Prepare && Music_Status != Music_None; i++) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    if (Music_Status != Song_Prepare && Music_Status != Song_Playing) {
        Music_Status = Song_Prepare;
    }
}

/* ---- UI API ---- */

bool apps_music_is_playing(void)
{
    /* Include Song_Prepare so UI shows pause icon / runs progress timer
     * immediately on first play (before decoder reaches Song_Playing). */
    return s_intent_playing
        && !Music_Suspend_Flag
        && (Music_Status == Song_Playing || Music_Status == Song_Prepare);
}

bool apps_music_is_paused(void)
{
    return s_intent_playing
        && Music_Suspend_Flag
        && (Music_Status == Song_Playing || Music_Status == Song_Prepare);
}

void apps_music_toggle_play(void)
{
    if (apps_music_is_playing()) {
        apps_music_pause();
        return;
    }
    if (apps_music_is_paused()) {
        apps_music_resume();
        return;
    }
    request_prepare_play();
}

void apps_music_next(void)
{
    bool was = s_intent_playing;
    s_intent_playing = was;
    s_force_track = -1;
    if (Music_Status == Song_Playing || Music_Status == Song_Prepare) {
        Music_Status = Song_Next;
        audio_sink_stop();
    } else {
        play_next_song();
        if (was) {
            request_prepare_play();
        }
    }
}

void apps_music_prev(void)
{
    bool was = s_intent_playing;
    s_force_track = -1;
    if (Music_Status == Song_Playing || Music_Status == Song_Prepare) {
        Music_Status = Song_Previous;
        audio_sink_stop();
    } else {
        play_previous_song();
        if (was) {
            request_prepare_play();
        }
    }
}

void apps_music_play_track(uint32_t track_idx)
{
    if (track_idx >= s_total_files) {
        return;
    }
#if XIAOMIAO_FEATURE_MIDI
    midi_release();
#endif
    apps_music_ensure_task();
    s_intent_playing = true;
    s_track_finished = false;
    Music_Suspend_Flag = 0;

    /*
     * Arm force index BEFORE stop/SD I/O. Stopping a playing decode can make
     * the music task hit Song_End→play_next while load_track_at() holds the
     * SD bus; without this, selection N becomes N+1.
     */
    s_force_track = (int32_t)track_idx;

    if (Music_Status == Song_Playing || Music_Status == Song_Prepare ||
        Music_Status == Song_End || Music_Status == Song_Next ||
        Music_Status == Song_Previous || Music_Status == Song_File) {
        Music_Status = Song_File;
        audio_sink_stop();
        for (int i = 0; i < 100; i++) {
            if (s_force_track < 0 &&
                (Music_Status == Song_Prepare || Music_Status == Song_Playing ||
                 Music_Status == Music_None || Music_Status == Music_Exit)) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (s_force_track >= 0) {
            apply_force_track_if_any();
            Music_Status = Song_Prepare;
        }
    } else {
        apply_force_track_if_any();
        Music_Status = Song_Prepare;
    }
}

void apps_music_pause(void)
{
    Music_Suspend_Flag = 1;
    audio_sink_pause();
}

void apps_music_resume(void)
{
    s_intent_playing = true;
    Music_Suspend_Flag = 0;
    if (Music_Status == Song_Playing) {
        audio_sink_resume();
    } else if (Music_Status == Music_None || Music_Status == Music_Exit) {
        request_prepare_play();
    }
}

void apps_music_release_paused_resources(void)
{
    if (!apps_music_is_paused()) {
        return;
    }

    ESP_LOGI(s_tag, "paused leave: free decode, keep I2S DMA (heap free=%lu)",
             (unsigned long)esp_get_free_heap_size());

    /* Prefer Music_Exit over Song_End so nav does not advance the track. */
    s_intent_playing = false;
    Music_Suspend_Flag = 0;
    if (Music_Status == Song_Playing || Music_Status == Song_Prepare) {
        Music_Status = Music_Exit;
        audio_sink_stop();
        for (int i = 0; i < 80 && Music_Status != Music_None; i++) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    } else {
        audio_sink_stop();
    }
    /* I2S DMA stays resident (static lifetime); only decoder heap is freed. */

    ESP_LOGI(s_tag, "paused leave done: heap free=%lu largest=%lu",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

void apps_music_select_delta(int delta)
{
    if (s_total_files == 0 || delta == 0) {
        return;
    }
    int32_t id = (int32_t)s_current_index + delta;
    if (id < 0) {
        id = 0;
    } else if ((uint32_t)id >= s_total_files) {
        id = (int32_t)s_total_files - 1;
    }
    if ((uint32_t)id != s_current_index) {
        s_current_index = (uint16_t)id;
        update_current_song_info();
    }
}

bool apps_music_take_track_finished(void)
{
    if (!s_track_finished) {
        return false;
    }
    s_track_finished = false;
    return true;
}

uint32_t apps_music_track_count(void)
{
    return s_total_files;
}

uint32_t apps_music_current_track(void)
{
    return s_current_index;
}

const char *apps_music_get_title(uint32_t track_idx)
{
    if (track_idx == s_current_index && s_display_name_buf[0]) {
        return s_display_name_buf;
    }
    apps_music_entry_t one;
    if (apps_music_fill_page((uint16_t)track_idx, &one, 1) != 1) {
        return NULL;
    }
    fname_to_title(one.name, s_title_scratch, sizeof(s_title_scratch));
    return s_title_scratch;
}

const char *apps_music_get_filename(uint32_t track_idx)
{
    /* Current track: basename from path — avoid SD readdir during BT play UI sync. */
    if (track_idx == s_current_index && s_pname && s_pname[0]) {
        const char *base = strrchr((const char *)s_pname, '/');
        base = base ? (base + 1) : (const char *)s_pname;
        if (base[0]) {
            strncpy(s_filename_scratch, base, sizeof(s_filename_scratch) - 1);
            s_filename_scratch[sizeof(s_filename_scratch) - 1] = '\0';
            return s_filename_scratch;
        }
    }
    apps_music_entry_t one;
    if (apps_music_fill_page((uint16_t)track_idx, &one, 1) != 1) {
        return NULL;
    }
    strncpy(s_filename_scratch, one.name, sizeof(s_filename_scratch) - 1);
    s_filename_scratch[sizeof(s_filename_scratch) - 1] = '\0';
    return s_filename_scratch;
}

uint16_t apps_music_get_duration(void)
{
    if (music_info.total_sec > 0) {
        s_cached_total_sec = music_info.total_sec;
    }
    return s_cached_total_sec;
}

uint16_t apps_music_get_current_time(void)
{
    /* Prefer live decoder values when duration is known; otherwise keep cache
     * so list enter / catalog_acquire cannot blank the player UI. */
    if (music_info.total_sec > 0) {
        s_cached_total_sec = music_info.total_sec;
        s_cached_current_sec = music_info.current_sec;
    } else if (music_info.current_sec > 0) {
        s_cached_current_sec = music_info.current_sec;
    }
    return s_cached_current_sec;
}

uint8_t apps_music_get_format(void)
{
    return s_current_format;
}

uint8_t apps_music_get_format_at(uint32_t track_idx)
{
    apps_music_entry_t one;
    if (apps_music_fill_page((uint16_t)track_idx, &one, 1) != 1) {
        return 0;
    }
    return one.format;
}

const char *apps_music_format_name(uint8_t fmt)
{
    switch (fmt) {
    case FORMAT_WAV:  return "WAV";
    case FORMAT_MP3:  return "MP3";
    case FORMAT_FLAC: return "FLAC";
    case FORMAT_AAC:  return "AAC";
    case FORMAT_APE:  return "APE";
    case FORMAT_AIFF: return "AIFF";
    default:          return "?";
    }
}
