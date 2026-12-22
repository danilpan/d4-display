#include "gauge_view.h"
#include "susp_topo.h"
#include "topo_bg.h"
#include "esp_heap_caps.h"
#include <string.h>
#include "d4_config.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

extern const lv_font_t gauge_font_92, gauge_font_26, gauge_font_22, gauge_font_16, gauge_font_14;

#define COL_BG     0x15131F
#define COL_TOPO   0x2C2944
#define COL_TEXT   0xF2F2F7
#define COL_TRACK  0x262338
#define COL_RING   0x4C476C
#define COL_MINOR  0x5A557F
#define COL_LABEL  0x7B77A3
#define COL_SUB    0x6F6A9E
#define COL_UNIT   0x8985AE
#define COL_DASH   0x6A6788
#define COL_OK     0xBDB8EC
#define COL_WARN   0xF5A524
#define COL_DANGER 0xF0524F

#define CX         233
#define CY         233
#define ARC_R      187   // радиус центральной линии дуги
#define ARC_WIDTH  14
#define ARC_START  150   // дуга 240°: от 150° (слева внизу) по часовой до 30°
#define ARC_SWEEP  240
#define RING_R     171   // внешний радиус тонкого кольца (ширина 4)
#define LABEL_R    131
#define TICK_MAJ_IN  146
#define TICK_MAJ_OUT 160
#define TICK_MIN_IN  151
#define TICK_MIN_OUT 158
#define LABELS     4     // подписей шкалы (3 интервала)

struct gauge_view {
    gauge_view_cfg_t cfg;
    lv_obj_t *root, *arc, *value, *unit, *dash[2];
    int temp_unit, pressure_unit, volume_unit;
    bool valid;
    float val;
    // Готовый фон страницы (топография + кольцо с зонами + засечки + подписи), RGB565 в PSRAM.
    // Строится при первом показе страницы (gauge_view_prepare) и при смене единиц.
    uint16_t *dial;
    lv_image_dsc_t dial_dsc;
    bool baked;
};

static lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, lv_color_t c) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 340);
    return l;
}

// Значение в единицах показа (по настройкам) и подпись единицы.
static float to_display(const gauge_view_t *g, float v, const char **unit) {
    switch (g->cfg.kind) {
    case GV_TEMP:
        if (unit) *unit = g->temp_unit == D4_TEMP_F ? "\xC2\xB0" "F" : "\xC2\xB0" "C";
        return g->temp_unit == D4_TEMP_F ? v * 9.0f / 5.0f + 32.0f : v;
    case GV_PRESSURE_KPA:
        if (g->pressure_unit == D4_PRESSURE_BAR) { if (unit) *unit = "BAR"; return v / 100.0f; }
        if (g->pressure_unit == D4_PRESSURE_PSI) { if (unit) *unit = "PSI"; return v * 0.145038f; }
        if (unit) *unit = "KPA";
        return v;
    case GV_VOLUME_L:
        if (g->volume_unit == D4_VOLUME_QT) { if (unit) *unit = "QT"; return v * 1.05669f; }
        if (unit) *unit = "L";
        return v;
    default:
        if (unit) *unit = g->cfg.unit ? g->cfg.unit : "";
        return v;
    }
}

static int value_decimals(const gauge_view_t *g) {
    switch (g->cfg.kind) {
    case GV_TEMP: return 0;
    case GV_PRESSURE_KPA: return g->pressure_unit == D4_PRESSURE_BAR ? 1 : 0;
    case GV_VOLUME_L: return 1;
    default: return g->cfg.decimals;
    }
}

// Подпись шкалы: целое, если значение близко к целому, иначе один знак.
static void format_tick(const gauge_view_t *g, float v, char *buf, size_t n) {
    float d = to_display(g, v, NULL);
    if (fabsf(d - roundf(d)) < 0.05f) snprintf(buf, n, "%d", (int)lroundf(d));
    else snprintf(buf, n, "%.1f", d);
}

static float frac_of(const gauge_view_t *g, float v) {
    float f = (v - g->cfg.min) / (g->cfg.max - g->cfg.min);
    return f < 0 ? 0 : f > 1 ? 1 : f;
}
static float angle_of(const gauge_view_t *g, float v) { return ARC_START + frac_of(g, v) * ARC_SWEEP; }

static uint32_t state_color(const gauge_view_t *g) {
    if (!isnan(g->cfg.danger) && g->val >= g->cfg.danger) return COL_DANGER;
    if (!isnan(g->cfg.warn) && g->val >= g->cfg.warn) return COL_WARN;
    return COL_OK;
}

static void refresh(gauge_view_t *g) {
    char b[16];
    const char *unit = "";
    float d = to_display(g, g->val, &unit);
    lv_label_set_text(g->unit, unit);
    lv_obj_invalidate(g->root); // подписи шкалы зависят от единиц
    for (int i = 0; i < 2; i++) {
        if (g->valid) lv_obj_add_flag(g->dash[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(g->dash[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (!g->valid) {
        lv_label_set_text(g->value, "");
        lv_arc_set_value(g->arc, 0);
        lv_obj_set_style_arc_opa(g->arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(g->arc, LV_OPA_TRANSP, LV_PART_KNOB);
        return;
    }
    snprintf(b, sizeof b, "%.*f", value_decimals(g), d);
    lv_label_set_text(g->value, b);

    lv_arc_set_value(g->arc, (int32_t)lroundf(frac_of(g, g->val) * 1000));
    uint32_t col = state_color(g);
    lv_obj_set_style_arc_color(g->arc, lv_color_hex(col), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(g->arc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(g->arc, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_text_color(g->value, lv_color_hex(col == COL_OK ? COL_TEXT : col), 0);
}

// Топографический фон одной отрисовкой на страницу, а не отдельным lv_line на
// каждую линию: ~33 объекта на страницу x 14 страниц съели бы десятки КБ кучи.
static void polar(const lv_area_t *a, float r, float deg, float *x, float *y) {
    float t = deg * (float)M_PI / 180.0f;
    *x = (float)a->x1 + CX + r * cosf(t);
    *y = (float)a->y1 + CY + r * sinf(t);
}

static void ring_arc(lv_layer_t *layer, const lv_area_t *a, float from, float to, uint32_t col) {
    if (to - from < 0.5f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(col);
    d.width = 4;
    d.radius = RING_R;
    d.center.x = a->x1 + CX;
    d.center.y = a->y1 + CY;
    d.start_angle = (int32_t)lroundf(from) % 360;
    d.end_angle = (int32_t)lroundf(to) % 360;
    d.opa = LV_OPA_COVER;
    lv_draw_arc(layer, &d);
}

static void tick(lv_layer_t *layer, const lv_area_t *a, float deg, float r0, float r1, uint32_t col, int w) {
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(col);
    d.width = w;
    d.opa = LV_OPA_COVER;
    float x0, y0, x1, y1;
    polar(a, r0, deg, &x0, &y0);
    polar(a, r1, deg, &x1, &y1);
    d.p1.x = x0; d.p1.y = y0;
    d.p2.x = x1; d.p2.y = y1;
    lv_draw_line(layer, &d);
}


// ---- Запечённый фон: кольцо, засечки и подписи один раз в буфер, а не 3 дуги + ~15 наклонных
// линий + подписи на каждом куске каждого кадра. ----
#define DW 466
#define DH 466

static void blend_px(uint16_t *px, int x, int y, uint32_t col, float a) {
    if (x < 0 || y < 0 || x >= DW || y >= DH || a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    uint16_t o = px[y * DW + x];
    int r = (o >> 11) & 31, g = (o >> 5) & 63, b = o & 31;
    int tr = (col >> 19) & 31, tg = (col >> 10) & 63, tb = (col >> 3) & 31;
    r += (int)((tr - r) * a + (tr >= r ? 0.5f : -0.5f));
    g += (int)((tg - g) * a + (tg >= g ? 0.5f : -0.5f));
    b += (int)((tb - b) * a + (tb >= b ? 0.5f : -0.5f));
    px[y * DW + x] = (uint16_t)((r << 11) | (g << 5) | b);
}

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// Тонкая линия заданной ширины с покрытием по расстоянию до отрезка.
static void thick_line(uint16_t *px, float x0, float y0, float x1, float y1, float w, uint32_t col) {
    float minx = fminf(x0, x1) - w - 1, maxx = fmaxf(x0, x1) + w + 1;
    float miny = fminf(y0, y1) - w - 1, maxy = fmaxf(y0, y1) + w + 1;
    float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
    for (int y = (int)floorf(miny); y <= (int)ceilf(maxy); y++) {
        for (int x = (int)floorf(minx); x <= (int)ceilf(maxx); x++) {
            float dx = (float)x + 0.5f - x0, dy = (float)y + 0.5f - y0;
            float t = len2 > 0 ? clamp01((dx * vx + dy * vy) / len2) : 0;
            float ex = dx - t * vx, ey = dy - t * vy;
            float dist = sqrtf(ex * ex + ey * ey);
            blend_px(px, x, y, col, clamp01(w * 0.5f + 0.5f - dist));
        }
    }
}

static void bake_tick(uint16_t *px, float deg, float r0, float r1, uint32_t col) {
    float t = deg * (float)M_PI / 180.0f;
    thick_line(px, CX + r0 * cosf(t), CY + r0 * sinf(t), CX + r1 * cosf(t), CY + r1 * sinf(t), 2.0f, col);
}

// Тонкое кольцо шириной 4 (внешний радиус RING_R) тремя зонами: норма / предупреждение / опасность.
static void bake_ring(uint16_t *px, const gauge_view_t *g) {
    float end = ARC_START + ARC_SWEEP;
    float wa = isnan(g->cfg.warn) ? end : angle_of(g, g->cfg.warn);
    float da = isnan(g->cfg.danger) ? end : angle_of(g, g->cfg.danger);
    const float rc = RING_R - 2.0f; // центральная линия
    for (int y = CY - RING_R - 2; y <= CY + RING_R + 2; y++) {
        for (int x = CX - RING_R - 2; x <= CX + RING_R + 2; x++) {
            float dx = (float)x + 0.5f - CX, dy = (float)y + 0.5f - CY;
            float d = sqrtf(dx * dx + dy * dy);
            float cov = clamp01(2.5f - fabsf(d - rc));
            if (cov <= 0) continue;
            float a = atan2f(dy, dx) * 180.0f / (float)M_PI;
            if (a < 0) a += 360.0f;
            float rel = a - ARC_START;
            if (rel < 0) rel += 360.0f;
            if (rel > ARC_SWEEP) continue;
            float ang = ARC_START + rel;
            uint32_t col = ang < wa ? COL_RING : ang < da ? COL_WARN : COL_DANGER;
            blend_px(px, x, y, col, cov);
        }
    }
}

static void bake_dial(gauge_view_t *g) {
    size_t bytes = (size_t)DW * DH * 2;
    if (g->dial == NULL) {
        g->dial = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (g->dial == NULL) return; // остаётся рисование на лету (dial_draw)
    }
    const lv_image_dsc_t *topo = topo_bg_get();
    if (topo) {
        memcpy(g->dial, topo->data, bytes);
    } else {
        uint16_t bg = (uint16_t)(((COL_BG >> 8) & 0xF800) | ((COL_BG >> 5) & 0x07E0) | ((COL_BG >> 3) & 0x001F));
        for (size_t i = 0; i < (size_t)DW * DH; i++) g->dial[i] = bg;
    }

    bake_ring(g->dial, g);
    float step = (float)ARC_SWEEP / (LABELS - 1);
    for (int i = 0; i < LABELS - 1; i++) {
        for (int m = 1; m <= g->cfg.minor; m++) {
            bake_tick(g->dial, ARC_START + i * step + step * m / (g->cfg.minor + 1), TICK_MIN_IN, TICK_MIN_OUT, COL_MINOR);
        }
    }
    for (int i = 0; i < LABELS; i++) bake_tick(g->dial, ARC_START + i * step, TICK_MAJ_IN, TICK_MAJ_OUT, COL_TEXT);

    // Подписи шкалы - через LVGL (их единицы), всего 4 вызова на буфер.
    lv_obj_t *canvas = lv_canvas_create(lv_screen_active());
    lv_canvas_set_buffer(canvas, g->dial, DW, DH, LV_COLOR_FORMAT_RGB565);
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    for (int i = 0; i < LABELS; i++) {
        float deg = ARC_START + i * step;
        char txt[12];
        format_tick(g, g->cfg.min + (g->cfg.max - g->cfg.min) * i / (LABELS - 1), txt, sizeof txt);
        float t = deg * (float)M_PI / 180.0f;
        float x = CX + LABEL_R * cosf(t), y = CY + LABEL_R * sinf(t);
        lv_draw_label_dsc_t ld;
        lv_draw_label_dsc_init(&ld);
        ld.color = lv_color_hex(COL_LABEL);
        ld.font = &gauge_font_16;
        ld.align = LV_TEXT_ALIGN_CENTER;
        ld.text = txt;
        ld.text_local = 1;
        lv_area_t la = {(int32_t)x - 40, (int32_t)y - 10, (int32_t)x + 40, (int32_t)y + 10};
        lv_draw_label(&layer, &ld, &la);
    }
    lv_canvas_finish_layer(canvas, &layer);
    lv_obj_delete(canvas); // буфер остаётся нашим

    g->dial_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    g->dial_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    g->dial_dsc.header.w = DW;
    g->dial_dsc.header.h = DH;
    g->dial_dsc.header.stride = DW * 2;
    g->dial_dsc.data_size = bytes;
    g->dial_dsc.data = (const uint8_t *)g->dial;
    g->baked = true;
    lv_obj_set_style_bg_image_src(g->root, &g->dial_dsc, 0);
    lv_obj_invalidate(g->root);
}

void gauge_view_prepare(gauge_view_t *g) {
    if (g != NULL && !g->baked) bake_dial(g);
}

// Фон страницы одной отрисовкой (топография, кольцо с зонами, засечки, подписи
// шкалы): отдельными объектами это съело бы десятки КБ кучи на каждую из страниц.
static void dial_draw(lv_event_t *e) {
    gauge_view_t *g = lv_event_get_user_data(e);
    if (g->baked) return; // всё уже в фоновой картинке
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);

    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(COL_TOPO);
    d.width = 1;
    d.opa = LV_OPA_COVER;
    // Фон уже готовой картинкой (bg_image_src корня) - линии только как запасной путь без PSRAM
    for (int i = 0; topo_bg_get() == NULL && i < susp_topo_line_count; i++) {
        const lv_point_precise_t *p = susp_topo_lines[i].pts;
        for (uint32_t k = 1; k < susp_topo_lines[i].n; k++) {
            d.p1.x = (float)a.x1 + p[k - 1].x;
            d.p1.y = (float)a.y1 + p[k - 1].y;
            d.p2.x = (float)a.x1 + p[k].x;
            d.p2.y = (float)a.y1 + p[k].y;
            lv_draw_line(layer, &d);
        }
    }

    // Кольцо: норма / предупреждение / опасность.
    float end = ARC_START + ARC_SWEEP;
    float wa = isnan(g->cfg.warn) ? end : angle_of(g, g->cfg.warn);
    float da = isnan(g->cfg.danger) ? end : angle_of(g, g->cfg.danger);
    ring_arc(layer, &a, ARC_START, wa, COL_RING);
    ring_arc(layer, &a, wa, da, COL_WARN);
    ring_arc(layer, &a, da, end, COL_DANGER);

    // Засечки и подписи.
    float step = (float)ARC_SWEEP / (LABELS - 1);
    for (int i = 0; i < LABELS - 1; i++) {
        for (int m = 1; m <= g->cfg.minor; m++) {
            tick(layer, &a, ARC_START + i * step + step * m / (g->cfg.minor + 1), TICK_MIN_IN, TICK_MIN_OUT, COL_MINOR, 2);
        }
    }
    for (int i = 0; i < LABELS; i++) {
        float deg = ARC_START + i * step;
        tick(layer, &a, deg, TICK_MAJ_IN, TICK_MAJ_OUT, COL_TEXT, 2);

        char txt[12];
        format_tick(g, g->cfg.min + (g->cfg.max - g->cfg.min) * i / (LABELS - 1), txt, sizeof txt);
        float x, y;
        polar(&a, LABEL_R, deg, &x, &y);
        lv_draw_label_dsc_t ld;
        lv_draw_label_dsc_init(&ld);
        ld.color = lv_color_hex(COL_LABEL);
        ld.font = &gauge_font_16;
        ld.align = LV_TEXT_ALIGN_CENTER;
        ld.text = txt;
        ld.text_local = 1;
        lv_area_t la = {(int32_t)x - 40, (int32_t)y - 10, (int32_t)x + 40, (int32_t)y + 10};
        lv_draw_label(layer, &ld, &la);
    }
}

gauge_view_t *gauge_view_create(lv_obj_t *parent, const gauge_view_cfg_t *cfg) {
    gauge_view_t *g = calloc(1, sizeof(*g));
    g->cfg = *cfg;

    lv_obj_t *root = lv_obj_create(parent);
    g->root = root;
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, 466, 466);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    const lv_image_dsc_t *topo = topo_bg_get();
    if (topo) lv_obj_set_style_bg_image_src(root, topo, 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(root, dial_draw, LV_EVENT_DRAW_MAIN, g);

    // Дорожка и заполненная часть дуги с бегунком.
    g->arc = lv_arc_create(root);
    lv_obj_set_size(g->arc, 2 * (ARC_R + ARC_WIDTH / 2), 2 * (ARC_R + ARC_WIDTH / 2));
    lv_obj_align(g->arc, LV_ALIGN_CENTER, 0, 0);
    lv_arc_set_bg_angles(g->arc, ARC_START, (ARC_START + ARC_SWEEP) % 360);
    lv_arc_set_range(g->arc, 0, 1000);
    lv_obj_remove_flag(g->arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(g->arc, ARC_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_width(g->arc, ARC_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g->arc, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(g->arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(g->arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(g->arc, lv_color_hex(COL_TEXT), LV_PART_KNOB);
    lv_obj_set_style_pad_all(g->arc, 2, LV_PART_KNOB);
    lv_obj_set_style_radius(g->arc, LV_RADIUS_CIRCLE, LV_PART_KNOB);

    if (cfg->icon) {
        lv_obj_t *ic = lv_image_create(root);
        lv_image_set_src(ic, cfg->icon->img);
        lv_obj_set_pos(ic, cfg->icon->x, cfg->icon->y);
        lv_obj_set_style_image_recolor(ic, lv_color_hex(COL_OK), 0);
        lv_obj_set_style_image_recolor_opa(ic, LV_OPA_COVER, 0);
    }

    g->value = label(root, &gauge_font_92, lv_color_hex(COL_TEXT));
    lv_obj_align(g->value, LV_ALIGN_CENTER, 0, 17);
    // «Нет данных»: два прочерка вместо числа.
    for (int i = 0; i < 2; i++) {
        g->dash[i] = lv_obj_create(root);
        lv_obj_remove_style_all(g->dash[i]);
        lv_obj_set_size(g->dash[i], 26, 12);
        lv_obj_set_pos(g->dash[i], i ? 241 : 201, 251);
        lv_obj_set_style_bg_color(g->dash[i], lv_color_hex(COL_DASH), 0);
        lv_obj_set_style_bg_opa(g->dash[i], LV_OPA_COVER, 0);
    }

    g->unit = label(root, &gauge_font_22, lv_color_hex(COL_UNIT));
    lv_obj_align(g->unit, LV_ALIGN_CENTER, 0, 72);

    lv_obj_t *title = label(root, &gauge_font_26, lv_color_hex(COL_TEXT));
    lv_label_set_text(title, cfg->title);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, 124);
    lv_obj_update_layout(title);
    lv_point_t ts;
    lv_text_get_size(&ts, cfg->title, &gauge_font_26, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int lw = ts.x < 120 ? ts.x : 120;
    lv_obj_t *ul = lv_obj_create(root);
    lv_obj_remove_style_all(ul);
    lv_obj_set_size(ul, lw, 2);
    lv_obj_set_pos(ul, CX - lw / 2, 374);
    lv_obj_set_style_bg_color(ul, lv_color_hex(COL_UNIT), 0);
    lv_obj_set_style_bg_opa(ul, LV_OPA_COVER, 0);

    if (cfg->subtitle) {
        lv_obj_t *sub = label(root, &gauge_font_14, lv_color_hex(COL_SUB));
        lv_obj_set_style_text_letter_space(sub, 1, 0);
        lv_label_set_text(sub, cfg->subtitle);
        lv_obj_align(sub, LV_ALIGN_CENTER, 0, 161);
    }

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
    if (g->baked) bake_dial(g); // подписи шкалы зависят от единиц
    refresh(g);
}
