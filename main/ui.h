#pragma once

#include <stdbool.h>

// Первый реальный режим экрана - аналоговый циферблат (clock_face.h), первый
// из визуальных режимов DAO Motion (см. CLAUDE.md «Данные»). Остальные режимы
// (4 угла подвески, Terrain Response, крен/тангаж, обои) - следующие шаги,
// переключение между режимами пока не реализовано (экран с часами - пока
// единственный).

// Создаёт экран с циферблатом на lv_screen_active(). Вызывать после
// lv_port_init().
void ui_init(void);

void ui_set_time(int hour, int minute, int second, bool integrity_lost);
