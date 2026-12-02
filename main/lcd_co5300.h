#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

// Панель CO5300 (QSPI) - см. CLAUDE.md -> "Прошивка дисплея". Инициализация
// идёт через официальный компонент esp_lcd_co5300 (espressif/esp-iot-solution)
// с его встроенной дефолтной последовательностью команд для этого контроллера
// - сознательно не переносим регистровые команды вручную (риск "вслепую",
// см. CLAUDE.md).

#define LCD_CO5300_H_RES 466
#define LCD_CO5300_V_RES 466

// Поднимает QSPI-шину (SPI2_HOST) и панель, включает дисплей. *out_panel и
// *out_io валидны только при ESP_OK. out_io нужен вызывающему, чтобы
// подписаться на on_color_trans_done (см. lv_port.c - esp_lcd_panel_draw_bitmap
// асинхронный, ставит передачу в очередь DMA и возвращается сразу).
esp_err_t lcd_co5300_init(esp_lcd_panel_handle_t *out_panel, esp_lcd_panel_io_handle_t *out_io);

// Заливает весь экран одним цветом (RGB565, соответствует rgb_ele_order=RGB
// из lcd_co5300_init) - для визуальной проверки рендера на столе.
esp_err_t lcd_co5300_fill_color(esp_lcd_panel_handle_t panel, uint16_t color_rgb565);
