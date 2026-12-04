#pragma once

#include <stdbool.h>

typedef struct {
    int light_pct;   /**< 0..100 */
    int bat_mv;      /**< Battery voltage in mV (after diode/divider reconstruction). */
    int bat_pct;     /**< 0..100 estimated SoC */
    int bat_raw;     /**< Averaged ADC raw (debug/calibration). */
    bool valid;
} adc_sensor_reading_t;

void adc_sensors_init(void);
adc_sensor_reading_t adc_sensors_read(void);
