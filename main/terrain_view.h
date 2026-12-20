#pragma once

#include "lvgl.h"

// Экран «Terrain Response» (режимы езды). ВРЕМЕННОЕ оформление - собственное, в
// стиле экрана подвески (фон и топо-линии те же); заменить на SVG-референс
// владельца проекта, когда он будет. Шрифт terrain_font_30 - Eurostile (A-Z,
// цифры, пробел), лицензионный: генерится локально, в git не попадает.

void terrain_view_create(lv_obj_t *parent);

// raw - байт 7 кадра 0x422 (D4_TERRAIN_RAW_*), valid=false - нет данных.
void terrain_view_set(bool valid, uint8_t raw);
