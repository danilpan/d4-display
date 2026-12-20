#include "touch_cst9217.h"
#include "board.h"
#include "i2c_bus.h"
#include "lcd_co5300.h"

#include "esp_lcd_touch_cst9217.h"

static esp_lcd_touch_handle_t s_touch;

esp_err_t touch_cst9217_init(void) {
    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    // Макро вендора не задаёт scl_speed_hz (0) - новый i2c_master driver
    // отвергает это как invalid scl frequency. Остальная шина уже работает на
    // 400 кГц (i2c_bus_init), держим то же значение.
    io_config.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_err_t err = esp_lcd_new_panel_io_i2c(i2c_bus_handle(), &io_config, &io_handle);
    if (err != ESP_OK) {
        return err;
    }

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = LCD_CO5300_H_RES,
        .y_max = LCD_CO5300_V_RES,
        .rst_gpio_num = BOARD_TOUCH_RST_GPIO,
        .int_gpio_num = BOARD_TOUCH_INT_GPIO,
        .levels = {.reset = 0, .interrupt = 0},
        .flags = {.swap_xy = 0, .mirror_x = 0, .mirror_y = 0},
    };
    return esp_lcd_touch_new_i2c_cst9217(io_handle, &tp_cfg, &s_touch);
}

bool touch_cst9217_read(uint16_t *x, uint16_t *y) {
    if (s_touch == NULL) {
        // Тач не инициализирован (ошибка на старте либо PREVIEW-режим, см.
        // power_mode.h - в нём touch_cst9217_init() сознательно не
        // вызывается) - lv_port.c всё равно опрашивает indev каждый кадр.
        return false;
    }
    esp_lcd_touch_read_data(s_touch);
    esp_lcd_touch_point_data_t point;
    uint8_t count = 0;
    if (esp_lcd_touch_get_data(s_touch, &point, &count, 1) != ESP_OK || count == 0) {
        return false;
    }
    *x = point.x;
    *y = point.y;
    return true;
}
