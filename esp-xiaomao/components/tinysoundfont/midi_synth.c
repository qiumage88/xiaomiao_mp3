/**
 * TinySoundFont / TinyMidiLoader implementation unit.
 * Prefer PSRAM for large SF2 working sets; fall back to internal heap.
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

static void *xiaomiao_sf_malloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        p = heap_caps_malloc(size, MALLOC_CAP_DEFAULT);
    }
    return p;
}

static void *xiaomiao_sf_realloc(void *ptr, size_t size)
{
    void *p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p && size) {
        p = heap_caps_realloc(ptr, size, MALLOC_CAP_DEFAULT);
    }
    return p;
}

static void xiaomiao_sf_free(void *ptr)
{
    heap_caps_free(ptr);
}

#define TSF_MALLOC  xiaomiao_sf_malloc
#define TSF_REALLOC xiaomiao_sf_realloc
#define TSF_FREE    xiaomiao_sf_free
#define TML_MALLOC  xiaomiao_sf_malloc
#define TML_REALLOC xiaomiao_sf_realloc
#define TML_FREE    xiaomiao_sf_free

/* Only memory load APIs are used; keep unsafe fopen paths out of the binary. */
#define TSF_NO_STDIO
#define TML_NO_STDIO

/* Prefer fewer filter updates per sample (CPU win on ESP32 soft-float). */
#define TSF_RENDER_EFFECTSAMPLEBLOCK 128

/*
 * Keep SF2 pcm as int16 and render with on-the-fly float conversion.
 * Stock TSF converts the whole smpl chunk to float (~2x size): a 2.5MB
 * microGM needs ~5MB floats + the original file and will OOM on ESP32's
 * ~4MB transparent SPIRAM. Zero-copy samples stay inside the caller's buffer.
 */
#define TSF_SAMPLES_AS_SHORT

#define TSF_IMPLEMENTATION
#include "tsf.h"

#define TML_IMPLEMENTATION
#include "tml.h"

#include <stdint.h>

/** Unique active MIDI keys (pre-release), sorted ascending. Returns count. */
int tsf_get_active_keys(const tsf *f, uint8_t *keys_out, int max_keys)
{
    if (!f || !keys_out || max_keys <= 0) {
        return 0;
    }

    uint8_t seen[128];
    memset(seen, 0, sizeof(seen));
    int n = 0;

    const struct tsf_voice *v = f->voices;
    const struct tsf_voice *vEnd = v + f->voiceNum;
    for (; v != vEnd; v++) {
        if (v->playingPreset == -1) {
            continue;
        }
        if (v->ampenv.segment >= TSF_SEGMENT_RELEASE) {
            continue;
        }
        int key = v->playingKey;
        if (key < 0 || key > 127 || seen[key]) {
            continue;
        }
        seen[key] = 1;
        if (n < max_keys) {
            keys_out[n++] = (uint8_t)key;
        }
    }

    /* Insertion sort — n is tiny (≤ max voices). */
    for (int i = 1; i < n; i++) {
        uint8_t k = keys_out[i];
        int j = i - 1;
        while (j >= 0 && keys_out[j] > k) {
            keys_out[j + 1] = keys_out[j];
            j--;
        }
        keys_out[j + 1] = k;
    }
    return n;
}
