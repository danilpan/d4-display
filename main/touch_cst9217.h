#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Тач CST9217 (I2C, адрес 0x5A - см. board.h) - см. CLAUDE.md -> "Прошивка
// дисплея". Инициализация через официальный компонент
// waveshare/esp_lcd_touch_cst9217 (поверх общего espressif/esp_lcd_touch) на
// общей I2C-шине с RTC/IMU (i2c_bus.h).

esp_err_t touch_cst9217_init(void);

// Опрашивает контроллер и возвращает координаты первого касания. Панель
// однокасательная для наших целей - второй/третий палец не разбираем.
bool touch_cst9217_read(uint16_t *x, uint16_t *y);
