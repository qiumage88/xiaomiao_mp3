#include "cpu_power.h"

#include "esp_log.h"
#include "esp_private/esp_clk.h"
#include "soc/rtc.h"

static const char *TAG = "cpu_power";

#define CPU_FIXED_MHZ 240

static bool s_inited;

void cpu_power_init(void)
{
    if (s_inited) {
        return;
    }

    rtc_cpu_freq_config_t conf;
    if (!rtc_clk_cpu_freq_mhz_to_config(CPU_FIXED_MHZ, &conf)) {
        ESP_LOGE(TAG, "unsupported %d MHz", CPU_FIXED_MHZ);
        return;
    }
    rtc_clk_cpu_freq_set_config(&conf);
    s_inited = true;
    ESP_LOGI(TAG, "locked at %d MHz (no dynamic scaling)", CPU_FIXED_MHZ);
}

void cpu_power_apply(cpu_power_mhz_t mhz)
{
    (void)mhz;
    /* Fixed 240 MHz — ignore requests. */
}

int cpu_power_get_mhz(void)
{
    return esp_clk_cpu_freq() / 1000000;
}
