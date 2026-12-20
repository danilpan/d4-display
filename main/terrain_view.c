#include "terrain_view.h"
#include "d4_protocol.h"
#include "susp_topo.h"

// Шрифт генерируется локально из eurostile-lt-bold.ttf:
//   npx lv_font_conv --font eurostile-lt-bold.ttf --size 30 --bpp 4 --format lvgl
//     --range 0x20-0x5A,0xB0 --lv-include lvgl.h -o main/terrain_font_30.c --lv-font-name terrain_font_30
extern const lv_font_t terrain_font_30;

#define COL_BG     0x15131F
#define COL_TOPO   0x2C2944
#define COL_TEXT   0xF2F2F7
#define COL_ACTIVE 0xBDB8EC
#define COL_DIM    0x4A4670

typedef struct {
    uint8_t raw;
    const char *name;
} mode_t_;

// Порядок - как на селекторе Terrain Response.
static const mode_t_ MODES[] = {
    {D4_TERRAIN_RAW_GENERAL, "GENERAL"},
    {D4_TERRAIN_RAW_GGS, "GRASS/GRAVEL\nSNOW"},
    {D4_TERRAIN_RAW_MUD, "MUD\nRUTS"},
    {D4_TERRAIN_RAW_SAND, "SAND"},
    {D4_TERRAIN_RAW_ROCK, "ROCK\nCRAWL"},
};
#define MODE_COUNT ((int)(sizeof(MODES) / sizeof(MODES[0])))

static lv_obj_t *s_name;
static lv_obj_t *s_dot[MODE_COUNT];

static lv_obj_t *label(lv_obj_t *p, const char *s, int32_t cx, int32_t y) {
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, &terrain_font_30, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, s);
    lv_obj_set_width(l, 300);
    lv_obj_set_pos(l, cx - 150, y);
    return l;
}

void terrain_view_create(lv_obj_t *parent) {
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

    // Заголовок - как на экране подвески (строки на y=118/166 по базовой линии).
    label(root, "TERRAIN", 233, 118 - 30);
    lv_obj_t *rule = lv_obj_create(root);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 140, 130);
    lv_obj_set_size(rule, 186, 2);
    lv_obj_set_style_bg_color(rule, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    label(root, "RESPONSE", 233, 166 - 30);

    s_name = label(root, "--", 233, 215);

    for (int i = 0; i < MODE_COUNT; i++) {
        s_dot[i] = lv_obj_create(root);
        lv_obj_remove_style_all(s_dot[i]);
        lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
    }
    terrain_view_set(false, 0);
}

void terrain_view_set(bool valid, uint8_t raw) {
    int active = -1;
    if (valid) {
        for (int i = 0; i < MODE_COUNT; i++) {
            if (MODES[i].raw == raw) active = i;
        }
    }
    lv_label_set_text(s_name, active >= 0 ? MODES[active].name : "--");
    for (int i = 0; i < MODE_COUNT; i++) {
        int r = (i == active) ? 9 : 5;
        lv_obj_set_size(s_dot[i], r * 2, r * 2);
        lv_obj_set_pos(s_dot[i], 233 + (i - (MODE_COUNT - 1) / 2) * 38 - r, 365 - r);
        lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(i == active ? COL_ACTIVE : COL_DIM), 0);
    }
}
