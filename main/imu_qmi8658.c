// Драйвер QMI8658 (IMU), только акселерометр (для крена/тангажа). Регистровая
// карта и порядок инициализации (reset -> ADDR_AI -> CTRL2 range/ODR ->
// CTRL7 enable) - см.
// https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/examples/arduino/libraries/SensorLib/src/REG/QMI8658Constants.h
// и .../SensorQMI8658.hpp (вендор использует эту библиотеку в своих примерах
// для этой платы).

#include "imu_qmi8658.h"
#include "board.h"
#include "i2c_bus.h"

#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REG_WHOAMI     0x00
#define REG_CTRL1      0x02
#define REG_CTRL2      0x03
#define REG_CTRL7      0x08
#define REG_STATUS0    0x2E
#define REG_AX_L       0x35
#define REG_RST_RESULT 0x4D
#define REG_RESET      0x60

#define WHOAMI_DEFAULT     0x05
#define RESET_CMD          0xB0
#define RST_RESULT_OK      0x80
#define RESET_TIMEOUT_MS   500
#define DATA_READY_TIMEOUT_MS 100

#define CTRL1_ADDR_AI_BIT (1 << 6)
#define CTRL7_ACCEL_EN_BIT (1 << 0)
#define STATUS0_ACCEL_DATA_READY (1 << 0)

// ACC_RANGE_8G=2 (см. enum AccelRange у вендора); масштаб = 8g/32768.
#define ACCEL_RANGE_CODE 2
#define ACCEL_SCALE_G    (8.0f / 32768.0f)
// ACC_ODR_LOWPOWER_21Hz=13 - этого достаточно для статического крена/тангажа,
// без гироскопа высокая частота не нужна.
#define ACCEL_ODR_CODE 13

static i2c_master_dev_handle_t s_dev;

static esp_err_t rmw_reg(uint8_t reg, uint8_t mask, uint8_t value) {
    uint8_t cur;
    esp_err_t err = i2c_bus_read_regs(s_dev, reg, &cur, 1);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t next = (uint8_t)((cur & mask) | value);
    return i2c_bus_write_reg(s_dev, reg, next);
}

esp_err_t imu_qmi8658_init(void) {
    esp_err_t err = i2c_bus_add_device(BOARD_QMI8658_ADDR, 400000, &s_dev);
    if (err != ESP_OK) {
        return err;
    }

    err = i2c_bus_write_reg(s_dev, REG_RESET, RESET_CMD);
    if (err != ESP_OK) {
        return err;
    }
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(RESET_TIMEOUT_MS);
    for (;;) {
        uint8_t result = 0;
        i2c_bus_read_regs(s_dev, REG_RST_RESULT, &result, 1);
        if (result == RST_RESULT_OK) {
            break;
        }
        if (xTaskGetTickCount() >= deadline) {
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    err = rmw_reg(REG_CTRL1, 0xFF, CTRL1_ADDR_AI_BIT);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t who = 0;
    err = i2c_bus_read_regs(s_dev, REG_WHOAMI, &who, 1);
    if (err != ESP_OK) {
        return err;
    }
    if (who != WHOAMI_DEFAULT) {
        return ESP_ERR_NOT_FOUND;
    }

    // CTRL2: биты 6:4 - диапазон акселерометра (маска 0x8F), биты 3:0 - ODR (маска 0xF0).
    err = rmw_reg(REG_CTRL2, 0x8F, (uint8_t)(ACCEL_RANGE_CODE << 4));
    if (err != ESP_OK) {
        return err;
    }
    err = rmw_reg(REG_CTRL2, 0xF0, ACCEL_ODR_CODE);
    if (err != ESP_OK) {
        return err;
    }

    return rmw_reg(REG_CTRL7, 0xFF, CTRL7_ACCEL_EN_BIT);
}

esp_err_t imu_qmi8658_read_tilt(float *roll_deg, float *pitch_deg) {
    // ACC_ODR_LOWPOWER_21Hz - датчик измеряет с duty cycle, а не непрерывно:
    // AX_L..AZ_H могут быть неполными/рваными, если прочитать их не в момент
    // готовности. Ждём STATUS0_ACCEL_DATA_READY (см. getDataReady() в
    // SensorQMI8658.hpp ASYNC_MODE, accel-only: readRegister(STATUS0) & 0x01).
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(DATA_READY_TIMEOUT_MS);
    for (;;) {
        uint8_t status = 0;
        esp_err_t err = i2c_bus_read_regs(s_dev, REG_STATUS0, &status, 1);
        if (err != ESP_OK) {
            return err;
        }
        if (status & STATUS0_ACCEL_DATA_READY) {
            break;
        }
        if (xTaskGetTickCount() >= deadline) {
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }

    uint8_t buf[6];
    esp_err_t err = i2c_bus_read_regs(s_dev, REG_AX_L, buf, sizeof(buf));
    if (err != ESP_OK) {
        return err;
    }

    int16_t raw_x = (int16_t)((buf[1] << 8) | buf[0]);
    int16_t raw_y = (int16_t)((buf[3] << 8) | buf[2]);
    int16_t raw_z = (int16_t)((buf[5] << 8) | buf[4]);

    float ax = raw_x * ACCEL_SCALE_G;
    float ay = raw_y * ACCEL_SCALE_G;
    float az = raw_z * ACCEL_SCALE_G;

    *roll_deg = atan2f(ay, az) * 180.0f / (float)M_PI;
    *pitch_deg = atan2f(-ax, sqrtf(ay * ay + az * az)) * 180.0f / (float)M_PI;
    return ESP_OK;
}
