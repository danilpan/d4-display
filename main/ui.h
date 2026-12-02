#pragma once

#include <stdbool.h>
#include "d4_protocol.h"

// Первый проход UI на LVGL - просто показать живые данные, которые уже
// печатались в консоль (RTC, крен/тангаж, телеметрия узла), плюс кнопка для
// визуальной проверки, что тач доходит до виджетов LVGL, а не только до
// touch_cst9217_read(). См. CLAUDE.md -> "Прошивка дисплея".

// Создаёт экран и виджеты на lv_screen_active(). Вызывать после lv_port_init().
void ui_init(void);

void ui_set_time(int year, int month, int day, int hour, int minute, int second, bool integrity_lost);
void ui_set_tilt(float roll, float pitch);
void ui_set_telemetry(const d4_telemetry_msg_t *t);
