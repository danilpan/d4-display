#pragma once
#include "lvgl.h"

typedef struct {
    const lv_point_precise_t *pts;
    uint16_t n;
} susp_topo_line_t;

extern const susp_topo_line_t susp_topo_lines[];
extern const int susp_topo_line_count;
