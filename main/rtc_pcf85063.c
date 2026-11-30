// Драйвер PCF85063 (RTC). Регистровая карта - см.
// https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/examples/arduino/libraries/SensorLib/src/REG/PCF85063Constants.h
// (стандартная карта регистров PCF85063, подтверждена по исходникам
// библиотеки, которой пользуется вендор в своих примерах для этой платы).

#include "rtc_pcf85063.h"
#include "board.h"
#include "i2c_bus.h"

#define REG_CTRL1   0x00
#define REG_SEC     0x04
#define REG_MIN     0x05
#define REG_HR      0x06
#define REG_DAY     0x07
#define REG_WEEKDAY 0x08
#define REG_MONTH   0x09
#define REG_YEAR    0x0A

#define SEC_OS_FLAG_MASK 0x80

static i2c_master_dev_handle_t s_dev;

static uint8_t bcd_to_dec(uint8_t bcd) {
    return (uint8_t)(((bcd >> 4) * 10) + (bcd & 0x0F));
}

static uint8_t dec_to_bcd(uint8_t dec) {
    return (uint8_t)(((dec / 10) << 4) | (dec % 10));
}

esp_err_t rtc_pcf85063_init(void) {
    esp_err_t err = i2c_bus_add_device(BOARD_PCF85063_ADDR, 400000, &s_dev);
    if (err != ESP_OK) {
        return err;
    }
    // CTRL1 = 0: нормальный режим, 24-часовой формат, часы идут, без сброса/теста.
    return i2c_bus_write_reg(s_dev, REG_CTRL1, 0x00);
}

esp_err_t rtc_pcf85063_get_time(rtc_time_t *out) {
    uint8_t buf[7];
    esp_err_t err = i2c_bus_read_regs(s_dev, REG_SEC, buf, sizeof(buf));
    if (err != ESP_OK) {
        return err;
    }
    // buf: [SEC, MIN, HR, DAY, WEEKDAY, MONTH, YEAR]
    out->clock_integrity_lost = (buf[0] & SEC_OS_FLAG_MASK) != 0;
    out->second = bcd_to_dec(buf[0] & 0x7F);
    out->minute = bcd_to_dec(buf[1] & 0x7F);
    out->hour = bcd_to_dec(buf[2] & 0x3F);
    out->day = bcd_to_dec(buf[3] & 0x3F);
    out->weekday = buf[4] & 0x07;
    out->month = bcd_to_dec(buf[5] & 0x1F);
    out->year = 2000 + bcd_to_dec(buf[6]);
    return ESP_OK;
}

esp_err_t rtc_pcf85063_set_time(const rtc_time_t *t) {
    uint8_t buf[7] = {
        dec_to_bcd((uint8_t)t->second),
        dec_to_bcd((uint8_t)t->minute),
        dec_to_bcd((uint8_t)t->hour),
        dec_to_bcd((uint8_t)t->day),
        (uint8_t)(t->weekday & 0x07),
        dec_to_bcd((uint8_t)t->month),
        dec_to_bcd((uint8_t)(t->year - 2000)),
    };
    return i2c_bus_write_regs(s_dev, REG_SEC, buf, sizeof(buf));
}
