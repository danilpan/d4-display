#pragma once

#include <stdbool.h>
#include "lvgl.h"

// Универсальный круговой индикатор температуры: дуга 270° с зонами
// (норма/предупреждение/опасность), крупное значение и подпись.
// ВРЕМЕННОЕ оформление (свой дизайн в стиле остальных экранов) - заменить на
// SVG-референс владельца проекта. Шрифты: susp_font_50 (цифры, "-") и
// terrain_font_30 (A-Z, "°") - Eurostile, генерятся локально.

typedef struct {
    const char *title;   // подпись, заглавными: "TRANSMISSION"
    float min_c, max_c;  // диапазон шкалы, °C
    float warn_c;        // с этой температуры дуга оранжевая
    float danger_c;      // с этой - красная
} gauge_view_cfg_t;

typedef struct gauge_view gauge_view_t;

gauge_view_t *gauge_view_create(lv_obj_t *parent, const gauge_view_cfg_t *cfg);

// valid=false - нет данных ("--", дуга пустая). value_c - всегда °C.
void gauge_view_set(gauge_view_t *g, bool valid, float value_c);

// false - °C, true - °F (перевод только для отображения, шкала и пороги в °C).
void gauge_view_set_fahrenheit(gauge_view_t *g, bool fahrenheit);
