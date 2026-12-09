#pragma once

#include "lvgl.h"

// Аналоговый циферблат - первый из визуальных режимов DAO Motion (см.
// CLAUDE.md: часы/4 угла подвески/Terrain Response/крен-тангаж/обои).
// Дизайн подогнан под фото штатных часов Discovery 4 (тёмный циферблат,
// цифры 12/3/6/9, засечки на остальных часах, часовая+минутная стрелка без
// секундной - на референсе секундной стрелки не видно).

// Создаёт циферблат на parent (обычно lv_screen_active()), вписанный в круг
// диаметром diameter, по центру parent. Красит фон parent в тёмный - весь
// экран, не только сам циферблат.
void clock_face_create(lv_obj_t *parent, int32_t diameter);

// hour: 0-23 (переводится в 12-часовой внутри), minute: 0-59.
void clock_face_set_time(int hour, int minute);
