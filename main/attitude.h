#pragma once

#include "esp_err.h"

// Крен/тангаж с калибровкой: нулевое положение (машина стоит ровно) хранится в
// NVS и вычитается из показаний IMU. Калибровка - из экрана настроек дисплея.
esp_err_t attitude_read(float *roll_deg, float *pitch_deg);

// Запоминает текущий наклон как нулевой (среднее по ~10 отсчётам).
esp_err_t attitude_calibrate(float *roll_deg, float *pitch_deg);
