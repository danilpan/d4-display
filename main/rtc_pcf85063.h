#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    int year;    // 2000-2099
    int month;   // 1-12
    int day;     // 1-31
    int weekday; // 0-6, 0 = воскресенье (как в регистре PCF85063)
    int hour;    // 0-23
    int minute;
    int second;
    bool clock_integrity_lost; // true, если флаг OS взведён (питание пропадало)
} rtc_time_t;

esp_err_t rtc_pcf85063_init(void);
esp_err_t rtc_pcf85063_get_time(rtc_time_t *out);
esp_err_t rtc_pcf85063_set_time(const rtc_time_t *t);
