#pragma once

#include "lvgl.h"

// Аналоговый циферблат - первый из визуальных режимов DAO Motion (см.
// CLAUDE.md: часы/4 угла подвески/Terrain Response/крен-тангаж/обои).
// Геометрия и цвета - точно по референсу владельца проекта
// (d4_clock_466.svg, 466x466, см. main/clock_face.c): радиусы засечек/цифр/
// стрелок, цвет #F2F2EC, втулка #2E2E2E. Эта версия не параметризована по
// диаметру - числа в clock_face.c привязаны к панели 466x466 (как в SVG).

// Создаёт циферблат на parent (обычно lv_screen_active(), должен быть
// 466x466 - как в SVG-референсе). Красит фон parent в чёрный - весь экран,
// не только сам циферблат.
void clock_face_create(lv_obj_t *parent);

// hour: 0-23 (переводится в 12-часовой внутри), minute: 0-59.
void clock_face_set_time(int hour, int minute);
