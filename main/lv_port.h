#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

// Минимальный порт LVGL9 под нашу панель/тач - без esp-bsp/esp_lvgl_port, по
// тем же причинам, что и в lcd_co5300.c/touch_cst9217.c (держать интеграцию
// простой и понятной, а не тащить готовый BSP целиком). См. CLAUDE.md ->
// "Прошивка дисплея".
//
// CONFIG_LV_OS_NONE=y (дефолт managed-компонента lvgl/lvgl) - LVGL не
// управляет своим потоком/мьютексом, вызываем lv_timer_handler() сами из
// app_main (единственный таск, трогающий LVGL).

// Поднимает lv_init(), буфер кадра, flush через panel, тик-таймер и
// входное устройство (тач, см. touch_cst9217.h). panel/io должны быть уже
// инициализированы (lcd_co5300_init), touch - тоже (touch_cst9217_init).
// io нужен, чтобы подписаться на on_color_trans_done - esp_lcd_panel_draw_bitmap
// асинхронный (очередь DMA), lv_display_flush_ready() нельзя звать сразу
// после него, иначе LVGL начнёт рендерить следующий кусок в тот же буфер,
// пока DMA ещё читает из него предыдущий (рваная картинка на экране).
esp_err_t lv_port_init(esp_lcd_panel_handle_t panel, esp_lcd_panel_io_handle_t io);

// Сколько кусков (partial flush) отправлено на панель с запуска - для health.c.
uint32_t lv_port_flush_count(void);
