#pragma once

#include "lvgl.h"

// Аналоговый циферблат - первый из визуальных режимов DAO Motion (см.
// CLAUDE.md: часы/4 угла подвески/Terrain Response/крен-тангаж/обои), с
// которого решили начать реализацию UI. Круглая шкала с засечками (lv_scale)
// + три стрелки (lv_line, вращаются через transform_rotation вокруг общего
// центра). Модуль держит одну стрелочную группу (на экране она одна).

// Создаёт циферблат на parent (обычно lv_screen_active()), вписанный в круг
// диаметром diameter, по центру parent.
void clock_face_create(lv_obj_t *parent, int32_t diameter);

// hour: 0-23 (переводится в 12-часовой внутри), minute/second: 0-59.
void clock_face_set_time(int hour, int minute, int second);
