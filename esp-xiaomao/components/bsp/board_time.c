#include "board_time.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "sys/time.h"

#include <string.h>

static const char *TAG = "board_time";

static int64_t s_boot_us;
static time_t s_base_epoch;
static bool s_have_time;
static int s_tz_offset_min;

static time_t parse_build_epoch(void)
{
    struct tm tm_build = {0};
    char month[4] = {0};
    int day = 1;
    int year = 2026;
    int hour = 0;
    int min = 0;
    int sec = 0;

#ifdef __DATE__
    sscanf(__DATE__, "%3s %d %d", month, &day, &year);
#endif
#ifdef __TIME__
    sscanf(__TIME__, "%d:%d:%d", &hour, &min, &sec);
#endif

    static const char *months[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    tm_build.tm_mday = day;
    tm_build.tm_year = year - 1900;
    for (int i = 0; i < 12; i++) {
        if (strncmp(month, months[i], 3) == 0) {
            tm_build.tm_mon = i;
            break;
        }
    }
    tm_build.tm_hour = hour;
    tm_build.tm_min = min;
    tm_build.tm_sec = sec;
    return mktime(&tm_build);
}

static time_t now_epoch(void)
{
    int64_t elapsed_us = esp_timer_get_time() - s_boot_us;
    return s_base_epoch + (time_t)(elapsed_us / 1000000LL);
}

void board_time_init(void)
{
    s_boot_us = esp_timer_get_time();
    s_base_epoch = parse_build_epoch();
    s_have_time = true;
    ESP_LOGI(TAG, "Clock base from build time");
}

void board_time_set_tz_offset_min(int minutes)
{
    s_tz_offset_min = minutes;
}

bool board_time_get_local(struct tm *out)
{
    if (!out || !s_have_time) {
        return false;
    }

    time_t t = now_epoch() + (s_tz_offset_min * 60);
    localtime_r(&t, out);
    return true;
}

time_t board_time_get_epoch(void)
{
    if (!s_have_time) {
        return 0;
    }
    return now_epoch();
}

void board_time_set_local(const struct tm *in)
{
    if (!in) {
        return;
    }
    struct tm copy = *in;
    time_t target = mktime(&copy);
    time_t tz = s_tz_offset_min * 60;
    s_base_epoch = target - tz - (time_t)((esp_timer_get_time() - s_boot_us) / 1000000LL);
    s_have_time = true;
}

void board_time_adjust_minutes(int delta)
{
    struct tm tm_now;
    if (!board_time_get_local(&tm_now)) {
        return;
    }
    time_t t = mktime(&tm_now) + (delta * 60);
    localtime_r(&t, &tm_now);
    board_time_set_local(&tm_now);
}

void board_time_adjust_hours(int delta)
{
    board_time_adjust_minutes(delta * 60);
}
