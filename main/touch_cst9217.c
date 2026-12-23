#include "touch_cst9217.h"
#include "board.h"
#include "i2c_bus.h"
#include "lcd_co5300.h"

#include "esp_lcd_touch_cst9217.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static esp_lcd_touch_handle_t s_touch;

esp_err_t touch_cst9217_init(void) {
    static esp_lcd_panel_io_handle_t io_handle; // один раз: повторный add_device на тот же адрес отвергается
    if (io_handle == NULL) {
        esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
        // Макро вендора не задаёт scl_speed_hz (0) - новый i2c_master driver
        // отвергает это как invalid scl frequency. Остальная шина уже работает на
        // 400 кГц (i2c_bus_init), держим то же значение.
        io_config.scl_speed_hz = 400000;
        esp_err_t err = esp_lcd_new_panel_io_i2c(i2c_bus_handle(), &io_config, &io_handle);
        if (err != ESP_OK) {
            io_handle = NULL;
            return err;
        }
    }

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = LCD_CO5300_H_RES,
        .y_max = LCD_CO5300_V_RES,
        .rst_gpio_num = BOARD_TOUCH_RST_GPIO,
        .int_gpio_num = BOARD_TOUCH_INT_GPIO,
        .levels = {.reset = 0, .interrupt = 0},
        .flags = {.swap_xy = 0, .mirror_x = 0, .mirror_y = 0},
    };
    // Драйвер ждёт после сброса всего 50 мс - контроллеру иногда мало (тогда "Enter command mode failed").
    // Даём время на старт и повторяем с растущей паузой.
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 4 && err != ESP_OK; attempt++) {
        vTaskDelay(pdMS_TO_TICKS(100 + attempt * 150));
        err = esp_lcd_touch_new_i2c_cst9217(io_handle, &tp_cfg, &s_touch);
        if (err != ESP_OK) printf("# touch: attempt %d failed (%s)\n", attempt + 1, esp_err_to_name(err));
    }
    return err;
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
