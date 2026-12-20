#include "suspension_view.h"
#include "susp_topo.h"
#include <math.h>
#include <stdio.h>

// Шрифты генерируются локально из eurostile-lt-bold.ttf (лицензия не
// разрешает коммитить):
//   npx lv_font_conv --font eurostile-lt-bold.ttf --size 50 --bpp 4 --format lvgl
//     --range 0x30-0x39,0x2D --lv-include lvgl.h -o main/susp_font_50.c --lv-font-name susp_font_50
//   ... --size 30 --symbols "4 CORNERHIGTS" -o main/susp_font_30.c --lv-font-name susp_font_30
//   ... --size 17 --symbols "mm"             -o main/susp_font_17.c --lv-font-name susp_font_17
extern const lv_font_t susp_font_50;
extern const lv_font_t susp_font_30;
extern const lv_font_t susp_font_17;

#define COL_BG    0x15131F
#define COL_TOPO  0x2C2944
#define COL_TEXT  0xF2F2F7
#define COL_FILL  0xBDB8EC
#define COL_STROKE 0x8E88C9

static lv_obj_t *s_value[4]; // FL, FR, RL, RR
static float s_shown[4];     // что сейчас на экране (десятые мм, анимируется); NAN = "--"
#define ANIM_MS 600

// Фигура как в SVG: x/y/w/h - геометрия по центру обводки, а LVGL рисует
// border внутрь, поэтому раздуваем на sw/2 с каждой стороны.
static void shape(lv_obj_t *p, float x, float y, float w, float h, float r, float sw) {
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    int32_t ox = (int32_t)lroundf(x - sw / 2), oy = (int32_t)lroundf(y - sw / 2);
    lv_obj_set_pos(o, ox, oy);
    lv_obj_set_size(o, (int32_t)lroundf(x + w + sw / 2) - ox, (int32_t)lroundf(y + h + sw / 2) - oy);
    lv_obj_set_style_radius(o, (int32_t)lroundf(r + sw / 2), 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(COL_FILL), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(COL_STROKE), 0);
    lv_obj_set_style_border_width(o, (int32_t)lroundf(sw), 0);
}

// Текст по центру x с базовой линией y (как <text text-anchor="middle">).
static lv_obj_t *text(lv_obj_t *p, const lv_font_t *f, const char *s, int32_t cx, int32_t baseline) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, s);
    lv_obj_set_width(l, 240);
    lv_obj_set_pos(l, cx - 120, baseline - (f->line_height - f->base_line));
    return l;
}

void suspension_view_create(lv_obj_t *parent, int page_index, int page_count) {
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
        lv_obj_set_style_line_opa(ln, LV_OPA_COVER, 0);
    }

    text(root, &susp_font_30, "4 CORNER", 233, 118);
    lv_obj_t *rule = lv_obj_create(root);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 140, 130);
    lv_obj_set_size(rule, 186, 2);
    lv_obj_set_style_bg_color(rule, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    text(root, &susp_font_30, "HEIGHTS", 233, 166);

    // Шасси: оси, кардан, дифференциалы, раздатка, колёса (порядок как в SVG).
    shape(root, 176, 228, 114, 8, 4, 1.5f);   // передняя ось
    shape(root, 166, 337, 134, 10, 5, 1.5f);  // задняя ось
    shape(root, 228, 232, 10, 110, 5, 1.5f);  // кардан
    shape(root, 220, 219, 26, 26, 13, 2);     // передний дифф (cx233 cy232 r13)
    shape(root, 220, 270, 26, 34, 13, 2);     // раздатка (эллипс 13x17 в cy287)
    shape(root, 218, 327, 30, 30, 15, 2);     // задний дифф (cx233 cy342 r15)
    shape(root, 160, 205, 24, 54, 10, 2);     // колесо FL
    shape(root, 282, 205, 24, 54, 10, 2);     // FR
    shape(root, 146, 312, 28, 60, 11.7f, 2);  // RL
    shape(root, 292, 312, 28, 60, 11.7f, 2);  // RR

    static const int16_t cx[4] = {95, 371, 95, 371};
    static const int16_t by[4] = {246, 246, 356, 356};
    for (int i = 0; i < 4; i++) {
        s_value[i] = text(root, &susp_font_50, "--", cx[i], by[i]);
        text(root, &susp_font_17, "mm", cx[i], by[i] + 24);
    }

    for (int i = 0; i < page_count; i++) {
        int r = (i == page_index) ? 5 : 3;
        lv_obj_t *d = lv_obj_create(root);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, r * 2, r * 2);
        lv_obj_set_pos(d, (int32_t)(233 + (i - (page_count - 1) / 2.0f) * 13) - r, 424 - r);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(COL_TEXT), 0);
        lv_obj_set_style_bg_opa(d, i == page_index ? LV_OPA_COVER : (lv_opa_t)115, 0);
    }
}

static void show(int i) {
    char b[8];
    if (isnan(s_shown[i])) snprintf(b, sizeof b, "--");
    else snprintf(b, sizeof b, "%d", (int)lroundf(s_shown[i]));
    lv_label_set_text(s_value[i], b);
}

static void anim_cb(void *var, int32_t v) {
    int i = (int)(intptr_t)var;
    s_shown[i] = v / 10.0f;
    show(i);
}

// Данные приходят раз в ~секунду - число не прыгает, а плавно "доезжает" до
// нового значения (ease-out), чтобы экран выглядел живым.
void suspension_view_set(float fl, float fr, float rl, float rr) {
    float v[4] = {fl, fr, rl, rr};
    for (int i = 0; i < 4; i++) {
        lv_anim_delete((void *)(intptr_t)i, anim_cb);
        if (isnan(v[i]) || isnan(s_shown[i])) {
            s_shown[i] = v[i];
            show(i);
            continue;
        }
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, (void *)(intptr_t)i);
        lv_anim_set_exec_cb(&a, anim_cb);
        lv_anim_set_values(&a, (int32_t)lroundf(s_shown[i] * 10), (int32_t)lroundf(v[i] * 10));
        lv_anim_set_duration(&a, ANIM_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
}
