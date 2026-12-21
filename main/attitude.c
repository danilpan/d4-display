#include "attitude.h"
#include "imu_qmi8658.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define NVS_NS  "d4att"
#define NVS_KEY "zero"

typedef struct { float roll, pitch; } zero_t;
static zero_t s_zero;
static bool s_loaded;

static void load(void) {
    if (s_loaded) return;
    s_loaded = true;
    nvs_flash_init();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    zero_t z;
    size_t len = sizeof(z);
    if (nvs_get_blob(h, NVS_KEY, &z, &len) == ESP_OK && len == sizeof(z)) s_zero = z;
    nvs_close(h);
}

esp_err_t attitude_read(float *roll_deg, float *pitch_deg) {
    load();
    float r, p;
    esp_err_t e = imu_qmi8658_read_tilt(&r, &p);
    if (e != ESP_OK) return e;
    *roll_deg = r - s_zero.roll;
    *pitch_deg = p - s_zero.pitch;
    return ESP_OK;
}

esp_err_t attitude_calibrate(float *roll_deg, float *pitch_deg) {
    float sr = 0, sp = 0;
    int n = 0;
    for (int i = 0; i < 10; i++) {
        float r, p;
        if (imu_qmi8658_read_tilt(&r, &p) == ESP_OK) {
            sr += r;
            sp += p;
            n++;
        }
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    if (n < 5) return ESP_FAIL;
    s_zero.roll = sr / n;
    s_zero.pitch = sp / n;
    s_loaded = true;
    nvs_flash_init();
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_set_blob(h, NVS_KEY, &s_zero, sizeof(s_zero));
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (roll_deg) *roll_deg = s_zero.roll;
    if (pitch_deg) *pitch_deg = s_zero.pitch;
    return e;
}
