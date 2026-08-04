#pragma once

#include <stdint.h>

#include "tsf.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Collect unique sounding MIDI keys (sorted). Returns count written. */
int tsf_get_active_keys(const tsf *f, uint8_t *keys_out, int max_keys);

#ifdef __cplusplus
}
#endif
