#pragma once
#include "lvgl.h"
// Иконки температурных экранов: маски A8 (перекрашиваются при показе) и
// положение левого верхнего угла на экране 466x466 по макету.
typedef struct {
    const lv_image_dsc_t *img;
    int16_t x, y;
} gauge_icon_t;
extern const gauge_icon_t gauge_icon_coolant;
extern const gauge_icon_t gauge_icon_trans;
extern const gauge_icon_t gauge_icon_compressor;
