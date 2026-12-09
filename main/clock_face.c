#include "clock_face.h"

#define HAND_HOUR_LEN_PCT 46
#define HAND_MIN_LEN_PCT  72

#define HAND_HOUR_WIDTH 10
#define HAND_MIN_WIDTH  7

#define NUMERAL_INSET 40 // px от края циферблата до цифр 12/3/6/9

static lv_obj_t *s_parent;
static lv_obj_t *s_hour_hand;
static lv_obj_t *s_min_hand;

// lv_line хранит указатель на массив точек, а не копию - каждой стрелке
// нужен свой статический массив, живущий всё время существования объекта.
static lv_point_precise_t s_hour_points[2];
static lv_point_precise_t s_min_points[2];

// Точки (0,0)->(0,length): в состоянии покоя (rotation=0) стрелка указывает
// вниз (ось Y экрана растёт вниз) - поэтому в clock_face_set_time() к углу
// добавляется +180°, чтобы rotation=0 по факту соответствовал 6 часам, а не
// 12. Pivot стоит в (0,0) - в центре циферблата, куда позиционируется сам
// объект (см. clock_face_create()).
static lv_obj_t *make_hand(lv_obj_t *parent, lv_point_precise_t *points, int32_t length, int32_t width) {
    points[0].x = 0;
    points[0].y = 0;
    points[1].x = 0;
    points[1].y = length;

    lv_obj_t *line = lv_line_create(parent);
    lv_line_set_points(line, points, 2);
    lv_obj_set_style_line_width(line, width, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_style_line_color(line, lv_color_white(), 0);
    lv_obj_set_style_transform_pivot_x(line, 0, 0);
    lv_obj_set_style_transform_pivot_y(line, 0, 0);
    return line;
}

static void add_numeral(lv_obj_t *scale, const char *text, lv_align_t align, int32_t dx, int32_t dy) {
    lv_obj_t *label = lv_label_create(lv_obj_get_parent(scale));
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_align_to(label, scale, align, dx, dy);
}

void clock_face_create(lv_obj_t *parent, int32_t diameter) {
    s_parent = parent;
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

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
    lv_scale_set_rotation(scale, 270); // 0 (час "12") наверху, по часовой стрелке
    lv_scale_set_label_show(scale, false); // свои цифры 12/3/6/9 - вручную, ниже
    lv_obj_set_style_length(scale, 6, LV_PART_ITEMS);
    lv_obj_set_style_length(scale, 12, LV_PART_INDICATOR);
    lv_obj_set_style_line_color(scale, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_line_color(scale, lv_color_white(), LV_PART_INDICATOR);
    lv_obj_set_style_border_width(scale, 0, 0);
    lv_obj_set_style_bg_opa(scale, LV_OPA_TRANSP, 0);

    // Как на референсе (штатные часы D4): только 12/3/6/9 цифрами, остальные
    // часы - просто засечки (уже нарисованы шкалой выше).
    add_numeral(scale, "12", LV_ALIGN_TOP_MID, 0, NUMERAL_INSET);
    add_numeral(scale, "6", LV_ALIGN_BOTTOM_MID, 0, -NUMERAL_INSET);
    add_numeral(scale, "3", LV_ALIGN_RIGHT_MID, -NUMERAL_INSET, 0);
    add_numeral(scale, "9", LV_ALIGN_LEFT_MID, NUMERAL_INSET, 0);

    s_hour_hand = make_hand(parent, s_hour_points, radius * HAND_HOUR_LEN_PCT / 100, HAND_HOUR_WIDTH);
    s_min_hand = make_hand(parent, s_min_points, radius * HAND_MIN_LEN_PCT / 100, HAND_MIN_WIDTH);

    lv_obj_set_pos(s_hour_hand, cx, cy);
    lv_obj_set_pos(s_min_hand, cx, cy);

    lv_obj_t *hub = lv_obj_create(parent);
    lv_obj_set_size(hub, 14, 14);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, lv_color_white(), 0);
    lv_obj_set_style_border_width(hub, 0, 0);
    lv_obj_align(hub, LV_ALIGN_CENTER, 0, 0);

    clock_face_set_time(0, 0);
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

void clock_face_set_time(int hour, int minute) {
    float min_angle = (minute / 60.0f) * 360.0f;
    float hour_angle = (((hour % 12) + minute / 60.0f) / 12.0f) * 360.0f;

    lv_obj_set_style_transform_rotation(s_hour_hand, angle_to_rotation(hour_angle), 0);
    lv_obj_set_style_transform_rotation(s_min_hand, angle_to_rotation(min_angle), 0);

    // LVGL не до конца учитывает повёрнутый bbox стрелки (lv_line + transform)
    // при точечной инвалидации - старая позиция стрелки не стирается,
    // остаются "хвосты" (см. историю коммитов). Проще и надёжнее перерисовать
    // всю область циферблата целиком - раз в минуту это ничего не стоит.
    lv_obj_invalidate(s_parent);
}
