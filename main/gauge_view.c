#include "gauge_view.h"
#include "susp_topo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

extern const lv_font_t susp_font_50;
extern const lv_font_t terrain_font_30;

#define COL_BG     0x15131F
#define COL_TOPO   0x2C2944
#define COL_TEXT   0xF2F2F7
#define COL_TRACK  0x2E2B48
#define COL_OK     0xBDB8EC
#define COL_WARN   0xFFB020
#define COL_DANGER 0xFF453A

#define ARC_SIZE   380 // диаметр дуги (по внешнему краю), safe area r=218
#define ARC_WIDTH  22
#define ARC_START  135 // дуга 270°: от 135° (слева внизу) по часовой до 45°
#define ARC_SWEEP  270

struct gauge_view {
    gauge_view_cfg_t cfg;
    lv_obj_t *arc, *value, *unit;
    bool fahrenheit, valid;
    float value_c;
};

static lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, lv_color_t c) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 300);
    return l;
}

static void refresh(gauge_view_t *g) {
    if (!g->valid) {
        lv_label_set_text(g->value, "--");
        lv_arc_set_value(g->arc, 0);
        lv_obj_set_style_arc_color(g->arc, lv_color_hex(COL_OK), LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(g->arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
        return;
    }
    char b[12];
    float shown = g->fahrenheit ? g->value_c * 9.0f / 5.0f + 32.0f : g->value_c;
    snprintf(b, sizeof b, "%d", (int)lroundf(shown));
    lv_label_set_text(g->value, b);

    float span = g->cfg.max_c - g->cfg.min_c;
    float frac = (g->value_c - g->cfg.min_c) / span;
    frac = frac < 0 ? 0 : frac > 1 ? 1 : frac;
    lv_arc_set_value(g->arc, (int32_t)lroundf(frac * 1000));
    uint32_t col = g->value_c >= g->cfg.danger_c ? COL_DANGER : g->value_c >= g->cfg.warn_c ? COL_WARN : COL_OK;
    lv_obj_set_style_arc_color(g->arc, lv_color_hex(col), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(g->arc, LV_OPA_COVER, LV_PART_INDICATOR);
}

gauge_view_t *gauge_view_create(lv_obj_t *parent, const gauge_view_cfg_t *cfg) {
    gauge_view_t *g = calloc(1, sizeof(*g));
    g->cfg = *cfg;

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, 466, 466);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < susp_topo_line_count; i++) {
        lv_obj_t *ln = lv_line_create(root);
        lv_line_set_points(ln, susp_topo_lines[i].pts, susp_topo_lines[i].n);
        lv_obj_set_style_line_color(ln, lv_color_hex(COL_TOPO), 0);
        lv_obj_set_style_line_width(ln, 1, 0);
    }

    g->arc = lv_arc_create(root);
    lv_obj_set_size(g->arc, ARC_SIZE, ARC_SIZE);
    lv_obj_align(g->arc, LV_ALIGN_CENTER, 0, 0);
    lv_arc_set_bg_angles(g->arc, ARC_START, (ARC_START + ARC_SWEEP) % 360);
    lv_arc_set_range(g->arc, 0, 1000);
    lv_obj_remove_style(g->arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(g->arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(g->arc, ARC_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_width(g->arc, ARC_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g->arc, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(g->arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(g->arc, true, LV_PART_INDICATOR);

    lv_obj_t *title = label(root, &terrain_font_30, lv_color_hex(COL_TEXT));
    lv_label_set_text(title, cfg->title);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -90);

    g->value = label(root, &susp_font_50, lv_color_hex(COL_TEXT));
    lv_obj_align(g->value, LV_ALIGN_CENTER, 0, -5);

    g->unit = label(root, &terrain_font_30, lv_color_hex(COL_OK));
    lv_label_set_text(g->unit, "\xC2\xB0" "C");
    lv_obj_align(g->unit, LV_ALIGN_CENTER, 0, 60);

    refresh(g);
    return g;
}

void gauge_view_set(gauge_view_t *g, bool valid, float value_c) {
    g->valid = valid;
    g->value_c = value_c;
    refresh(g);
}

void gauge_view_set_fahrenheit(gauge_view_t *g, bool f) {
    g->fahrenheit = f;
    lv_label_set_text(g->unit, f ? "\xC2\xB0" "F" : "\xC2\xB0" "C");
    refresh(g);
}
