#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * CPU is locked at 240 MHz (no dynamic scaling).
 * Enum kept for call-site compatibility; values are ignored by apply().
 */
typedef enum {
    CPU_POWER_BLANK = 240,
    CPU_POWER_STANDBY = 240,
    CPU_POWER_LOCAL = 240,
    CPU_POWER_TTS = 240,
    CPU_POWER_BT = 240,
} cpu_power_mhz_t;

void cpu_power_init(void);
void cpu_power_apply(cpu_power_mhz_t mhz);
int cpu_power_get_mhz(void);

#ifdef __cplusplus
}
#endif
