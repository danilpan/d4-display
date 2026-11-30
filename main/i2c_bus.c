#include "i2c_bus.h"
#include "board.h"

#include <string.h>

#define I2C_XFER_TIMEOUT_MS 100

static i2c_master_bus_handle_t s_bus = NULL;

esp_err_t i2c_bus_init(void) {
    i2c_master_bus_config_t cfg = {
        .i2c_port = -1,
        .sda_io_num = BOARD_I2C_SDA_GPIO,
        .scl_io_num = BOARD_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return i2c_new_master_bus(&cfg, &s_bus);
}

i2c_master_bus_handle_t i2c_bus_handle(void) {
    return s_bus;
}

esp_err_t i2c_bus_add_device(uint16_t addr, uint32_t scl_speed_hz, i2c_master_dev_handle_t *out_dev) {
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = scl_speed_hz,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, out_dev);
}

esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len) {
    return i2c_master_transmit_receive(dev, &reg, 1, buf, len, I2C_XFER_TIMEOUT_MS);
}

esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) {
    uint8_t packet[2] = {reg, value};
    return i2c_master_transmit(dev, packet, sizeof(packet), I2C_XFER_TIMEOUT_MS);
}

esp_err_t i2c_bus_write_regs(i2c_master_dev_handle_t dev, uint8_t reg, const uint8_t *data, size_t len) {
    uint8_t packet[1 + 8]; // регистры этого проекта (RTC/IMU) пишутся максимум по 8 байт разом
    if (len > sizeof(packet) - 1) {
        return ESP_ERR_INVALID_ARG;
    }
    packet[0] = reg;
    memcpy(&packet[1], data, len);
    return i2c_master_transmit(dev, packet, 1 + len, I2C_XFER_TIMEOUT_MS);
}
