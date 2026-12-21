#pragma once

#include <stdbool.h>
#include "d4_config.h"

// Первый реальный режим экрана - аналоговый циферблат (clock_face.h), первый
// из визуальных режимов DAO Motion (см. CLAUDE.md «Данные»). Остальные режимы
// (4 угла подвески, Terrain Response, крен/тангаж, обои) - следующие шаги,
// переключение между режимами пока не реализовано (экран с часами - пока
// единственный).

// Создаёт экран с циферблатом на lv_screen_active(). Вызывать после
// lv_port_init().
void ui_init(void);

void ui_set_time(int hour, int minute, int second, bool integrity_lost);

// Сдвигает всё содержимое экрана на несколько пикселей по небольшому циклу
// позиций - защита AMOLED от выгорания (см. CLAUDE.md "Режим стоянки
// дисплея", "pixel shift"). Вызывать раз в несколько минут из основного
// цикла, не чаще - дёшево, но незаметный сдвиг не нужен делать на каждый кадр.
void ui_antiburn_tick(void);

// Жесты (приходят от тача через LVGL, см. ui.c; вызываются и напрямую - для
// симулятора/тестов). Часы - домашний экран: двойной тап переключает часы <->
// виджеты, в режиме виджетов свайп влево/вправо листает виджеты.
typedef enum {
    UI_GESTURE_DOUBLE_TAP,
    UI_GESTURE_SWIPE_LEFT,
    UI_GESTURE_SWIPE_RIGHT,
    UI_GESTURE_LONG_PRESS, // на часах: экран настроек
} ui_gesture_t;
void ui_gesture(ui_gesture_t g);

// Высоты подвески по углам, мм; NAN - нет данных.
void ui_set_suspension(float fl, float fr, float rl, float rr);

// Применяет настройки из приложения: какие виджеты показывать и в каком порядке.
void ui_apply_config(const d4_config_t *cfg);

// Код сопряжения BLE (passkey) поверх всего экрана - пока телефон привязывается.
void ui_show_passkey(uint32_t code);
void ui_hide_passkey(void);

// Режим Terrain Response (байт 7 кадра 0x422); valid=false - нет данных.
void ui_set_terrain(bool valid, uint8_t raw);

// Температура АКПП, °C; valid=false - нет данных.
void ui_set_trans_temp(bool valid, float temp_c);

// Универсальный круговой индикатор по id виджета (обороты, скорость, температуры,
// давление, нагрузка и т.д.). value - в базовых единицах: °C, кПа, л, %, градусы,
// км/ч, об/мин; valid=false - нет данных. Неизвестный id игнорируется.
void ui_set_gauge(d4_gauge_t id, bool valid, float value);

// Страница-фото: перечитать фото из хранилища (после приёма по BLE).
void ui_photo_refresh(void);
