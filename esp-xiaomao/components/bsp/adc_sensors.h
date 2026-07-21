#pragma once

#include <stdbool.h>

typedef struct {
    int light_pct;
    float temp_c;
    bool valid;
} adc_sensor_reading_t;

void adc_sensors_init(void);
adc_sensor_reading_t adc_sensors_read(void);
