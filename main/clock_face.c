#include "clock_face.h"

#define HAND_HOUR_LEN_PCT 52
#define HAND_MIN_LEN_PCT  76
#define HAND_SEC_LEN_PCT  84

#define HAND_HOUR_WIDTH 7
#define HAND_MIN_WIDTH  5
#define HAND_SEC_WIDTH  2

static lv_obj_t *s_parent;
static lv_obj_t *s_hour_hand;
static lv_obj_t *s_min_hand;
static lv_obj_t *s_sec_hand;

// lv_line хранит указатель на массив точек, а не копию - каждой стрелке
// нужен свой статический массив, живущий всё время существования объекта.
static lv_point_precise_t s_hour_points[2];
static lv_point_precise_t s_min_points[2];
static lv_point_precise_t s_sec_points[2];

// Точки (0,0)->(0,length): в состоянии покоя (rotation=0) стрелка указывает
// вниз (ось Y экрана растёт вниз) - поэтому в clock_face_set_time() к углу
// добавляется +180°, чтобы rotation=0 по факту соответствовал 6 часам, а не
// 12. Pivot стоит в (0,0) - в центре циферблата, куда позиционируется сам
// объект (см. clock_face_create()).
static lv_obj_t *make_hand(lv_obj_t *parent, lv_point_precise_t *points, int32_t length,
                            int32_t width, lv_color_t color) {
    points[0].x = 0;
    points[0].y = 0;
    points[1].x = 0;
    points[1].y = length;

    lv_obj_t *line = lv_line_create(parent);
    lv_line_set_points(line, points, 2);
    lv_obj_set_style_line_width(line, width, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_style_line_color(line, color, 0);
    lv_obj_set_style_transform_pivot_x(line, 0, 0);
    lv_obj_set_style_transform_pivot_y(line, 0, 0);
    return line;
}

void clock_face_create(lv_obj_t *parent, int32_t diameter) {
    s_parent = parent;
    int32_t cx = lv_obj_get_width(parent) / 2;
    int32_t cy = lv_obj_get_height(parent) / 2;
    int32_t radius = diameter / 2;

    lv_obj_t *scale = lv_scale_create(parent);
    lv_obj_set_size(scale, diameter, diameter);
    lv_obj_align(scale, LV_ALIGN_CENTER, 0, 0);
    lv_scale_set_mode(scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_total_tick_count(scale, 60);
    lv_scale_set_major_tick_every(scale, 5);
    lv_scale_set_range(scale, 0, 60);
    lv_scale_set_angle_range(scale, 360);
    lv_scale_set_rotation(scale, 270); // 0 (минута "0"/час "12") наверху, по часовой стрелке
    lv_scale_set_label_show(scale, false);
    lv_obj_set_style_length(scale, 10, LV_PART_ITEMS);
    lv_obj_set_style_length(scale, 20, LV_PART_INDICATOR);

    s_hour_hand = make_hand(parent, s_hour_points, radius * HAND_HOUR_LEN_PCT / 100,
                             HAND_HOUR_WIDTH, lv_color_white());
    s_min_hand = make_hand(parent, s_min_points, radius * HAND_MIN_LEN_PCT / 100,
                            HAND_MIN_WIDTH, lv_color_white());
    s_sec_hand = make_hand(parent, s_sec_points, radius * HAND_SEC_LEN_PCT / 100,
                            HAND_SEC_WIDTH, lv_palette_main(LV_PALETTE_RED));

    lv_obj_set_pos(s_hour_hand, cx, cy);
    lv_obj_set_pos(s_min_hand, cx, cy);
    lv_obj_set_pos(s_sec_hand, cx, cy);

    lv_obj_t *hub = lv_obj_create(parent);
    lv_obj_set_size(hub, 16, 16);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, lv_palette_main(LV_PALETTE_RED), 0);
    lv_obj_set_style_border_width(hub, 0, 0);
    lv_obj_align(hub, LV_ALIGN_CENTER, 0, 0);

    clock_face_set_time(0, 0, 0);
}

static int32_t angle_to_rotation(float angle_deg) {
    float r = angle_deg + 180.0f; // стрелка в покое (rotation=0) указывает вниз, не вверх
    while (r < 0.0f) {
        r += 360.0f;
    }
    while (r >= 360.0f) {
        r -= 360.0f;
    }
    return (int32_t)(r * 10.0f); // transform_rotation - в десятых долях градуса
}

void clock_face_set_time(int hour, int minute, int second) {
    float sec_angle = (second / 60.0f) * 360.0f;
    float min_angle = ((minute + second / 60.0f) / 60.0f) * 360.0f;
    float hour_angle = (((hour % 12) + minute / 60.0f) / 12.0f) * 360.0f;

    lv_obj_set_style_transform_rotation(s_hour_hand, angle_to_rotation(hour_angle), 0);
    lv_obj_set_style_transform_rotation(s_min_hand, angle_to_rotation(min_angle), 0);
    lv_obj_set_style_transform_rotation(s_sec_hand, angle_to_rotation(sec_angle), 0);

    // LVGL не до конца учитывает повёрнутый bbox стрелки (lv_line + transform)
    // при точечной инвалидации - старая позиция стрелки не стирается,
    // остаются "хвосты". Проще и надёжнее перерисовать всю область
    // циферблата целиком - раз в секунду это ничего не стоит по CPU.
    lv_obj_invalidate(s_parent);
}
