#include "attitude.h"

esp_err_t attitude_read(float *roll_deg, float *pitch_deg) { *roll_deg = 0; *pitch_deg = 0; return ESP_OK; }
esp_err_t attitude_calibrate(float *roll_deg, float *pitch_deg) {
    if (roll_deg) *roll_deg = 0.4f;
    if (pitch_deg) *pitch_deg = -0.2f;
    return ESP_OK;
}
