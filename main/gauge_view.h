#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include "lvgl.h"

// Универсальный круговой индикатор: дуга 270° с зонами (норма/предупреждение/
// опасность), крупное значение и подпись. Подходит для температур, давления,
// объёма и простых величин (обороты, скорость, %, градусы).
// ВРЕМЕННОЕ оформление (свой дизайн в стиле остальных экранов) - заменить на
// SVG-референс владельца проекта. Шрифты: susp_font_50 (цифры, "-", ".") и
// terrain_font_30 (A-Z, "°", "/", "%") - Eurostile, генерятся локально.

typedef enum {
    GV_PLAIN,        // как есть, подпись единицы - cfg.unit
    GV_TEMP,         // значение в °C, переводится в °F по настройке
    GV_PRESSURE_KPA, // значение в кПа, показ в кПа/бар/psi по настройке
    GV_VOLUME_L,     // значение в литрах, показ в л/qt по настройке
} gauge_kind_t;

typedef struct {
    const char *title;  // подпись, заглавными: "TRANSMISSION"
    gauge_kind_t kind;
    const char *unit;   // только для GV_PLAIN
    uint8_t decimals;   // знаков после запятой (для GV_PLAIN)
    float min, max;     // диапазон шкалы в базовых единицах (°C, кПа, л)
    float warn;         // с этого значения дуга оранжевая; NAN - зоны выключены
    float danger;       // с этого - красная; NAN - нет
} gauge_view_cfg_t;

typedef struct gauge_view gauge_view_t;

gauge_view_t *gauge_view_create(lv_obj_t *parent, const gauge_view_cfg_t *cfg);

// valid=false - нет данных ("--", дуга пустая). value - в базовых единицах.
void gauge_view_set(gauge_view_t *g, bool valid, float value);

// Единицы показа из настроек (перевод только для отображения; шкала и пороги
// остаются в базовых единицах).
void gauge_view_set_units(gauge_view_t *g, int temp_unit, int pressure_unit, int volume_unit);
