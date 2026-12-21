#include "gauge_view.h"
#include "susp_topo.h"
#include "d4_config.h"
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
    int temp_unit, pressure_unit, volume_unit;
    bool valid;
    float val;
};

static lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, lv_color_t c) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 300);
    return l;
}

// Значение и подпись единицы с учётом настроек.
static void format_value(const gauge_view_t *g, char *buf, size_t n, const char **unit) {
    float v = g->val;
    switch (g->cfg.kind) {
    case GV_TEMP:
        if (g->temp_unit == D4_TEMP_F) v = v * 9.0f / 5.0f + 32.0f;
        snprintf(buf, n, "%d", (int)lroundf(v));
        *unit = g->temp_unit == D4_TEMP_F ? "\xC2\xB0" "F" : "\xC2\xB0" "C";
        break;
    case GV_PRESSURE_KPA:
        if (g->pressure_unit == D4_PRESSURE_BAR) {
            snprintf(buf, n, "%.1f", v / 100.0f);
            *unit = "BAR";
        } else if (g->pressure_unit == D4_PRESSURE_PSI) {
            snprintf(buf, n, "%d", (int)lroundf(v * 0.145038f));
            *unit = "PSI";
        } else {
            snprintf(buf, n, "%d", (int)lroundf(v));
            *unit = "KPA";
        }
        break;
    case GV_VOLUME_L:
        if (g->volume_unit == D4_VOLUME_QT) {
            snprintf(buf, n, "%.1f", v * 1.05669f);
            *unit = "QT";
        } else {
            snprintf(buf, n, "%.1f", v);
            *unit = "L";
        }
        break;
    default:
        snprintf(buf, n, "%.*f", g->cfg.decimals, v);
        *unit = g->cfg.unit ? g->cfg.unit : "";
        break;
    }
}

static void refresh(gauge_view_t *g) {
    char b[16];
    const char *unit = "";
    format_value(g, b, sizeof b, &unit);
    lv_label_set_text(g->unit, unit);
    if (!g->valid) {
        lv_label_set_text(g->value, "--");
        lv_arc_set_value(g->arc, 0);
        lv_obj_set_style_arc_color(g->arc, lv_color_hex(COL_OK), LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(g->arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
        return;
    }
    lv_label_set_text(g->value, b);

    float span = g->cfg.max - g->cfg.min;
    float frac = (g->val - g->cfg.min) / span;
    frac = frac < 0 ? 0 : frac > 1 ? 1 : frac;
    lv_arc_set_value(g->arc, (int32_t)lroundf(frac * 1000));
    uint32_t col = COL_OK;
    if (!isnan(g->cfg.danger) && g->val >= g->cfg.danger) col = COL_DANGER;
    else if (!isnan(g->cfg.warn) && g->val >= g->cfg.warn) col = COL_WARN;
    lv_obj_set_style_arc_color(g->arc, lv_color_hex(col), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(g->arc, LV_OPA_COVER, LV_PART_INDICATOR);
}

// Топографический фон одной отрисовкой на страницу, а не отдельным lv_line на
// каждую линию: ~33 объекта на страницу x 14 страниц съели бы десятки КБ кучи.
static void topo_draw(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(COL_TOPO);
    d.width = 1;
    d.opa = LV_OPA_COVER;
    for (int i = 0; i < susp_topo_line_count; i++) {
        const lv_point_precise_t *p = susp_topo_lines[i].pts;
        for (uint32_t k = 1; k < susp_topo_lines[i].n; k++) {
            d.p1.x = (float)a.x1 + p[k - 1].x;
            d.p1.y = (float)a.y1 + p[k - 1].y;
            d.p2.x = (float)a.x1 + p[k].x;
            d.p2.y = (float)a.y1 + p[k].y;
            lv_draw_line(layer, &d);
        }
    }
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

    lv_obj_add_event_cb(root, topo_draw, LV_EVENT_DRAW_MAIN, NULL);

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
    lv_obj_align(g->unit, LV_ALIGN_CENTER, 0, 60);

    refresh(g);
    return g;
}

void gauge_view_set(gauge_view_t *g, bool valid, float value) {
    g->valid = valid;
    g->val = value;
    refresh(g);
}

void gauge_view_set_units(gauge_view_t *g, int temp_unit, int pressure_unit, int volume_unit) {
    g->temp_unit = temp_unit;
    g->pressure_unit = pressure_unit;
    g->volume_unit = volume_unit;
    refresh(g);
}
