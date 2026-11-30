#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

// Общая шина I2C (GPIO14/15) на 400 кГц - её делят RTC, IMU, тач, AXP2101,
// TCA9554 и аудиокодеки. Инициализировать один раз.
esp_err_t i2c_bus_init(void);

i2c_master_bus_handle_t i2c_bus_handle(void);

// Регистрирует устройство на общей шине по 7-битному адресу.
esp_err_t i2c_bus_add_device(uint16_t addr, uint32_t scl_speed_hz, i2c_master_dev_handle_t *out_dev);

// Чтение/запись регистра(ов) по типовой схеме "адрес регистра, затем данные".
esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value);
esp_err_t i2c_bus_write_regs(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data, size_t len);
