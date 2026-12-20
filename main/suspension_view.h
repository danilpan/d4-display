#pragma once

#include "lvgl.h"

// Экран «4 CORNER HEIGHTS» - высота подвески по четырём углам. Геометрия и
// цвета - из референса владельца проекта (d4_suspension_466_1.svg, 466x466 =
// панель 1:1, координаты без пересчёта). Топо-фон сгенерирован из SVG
// (tools/gen_susp_topo.py -> susp_topo.c).
//
// Шрифты (susp_font_50/30/17) - Eurostile, лицензионный: сгенерированные
// susp_font_*.c в git не попадают (см. .gitignore), команды - в
// suspension_view.c.

// Создаёт экран на parent (466x466). Индикатора страниц нет: список виджетов
// настраивается из приложения, фиксированные точки не имеют смысла.
void suspension_view_create(lv_obj_t *parent);

// Высоты в мм по углам; NAN = нет данных (показывается "--").
void suspension_view_set(float fl, float fr, float rl, float rr);
