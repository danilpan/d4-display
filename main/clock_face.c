#include "clock_face.h"

// Геометрия и цвета взяты буквально из референса владельца проекта
// (d4_clock_466.svg, 466x466 - совпадает с нашей панелью 1:1, поэтому все
// числа ниже - абсолютные пиксели из SVG, без пересчёта).
//
//   <circle cx="233" cy="233" r="233" fill="#000000"/>                - фон на весь экран
//   <rect x="-6" y="-204" width="12" height="43" .../> rotate(30..330) - 8 засечек (не на 12/3/6/9)
//   <text font-family="Eurostile LT Bold" font-size="68" fill="#F2F2EC">  - цифры 12/3/6/9
//   <path d="M-12 0 L-7.5 -130 L7.5 -130 L12 0 Z" .../>                - часовая стрелка (трапеция)
//   <path d="M-11.5 0 L-7 -145 L7 -145 L11.5 0 Z" .../>                - минутная стрелка (трапеция)
//   <circle r="32" fill="#2E2E2E"/>                                    - втулка

#define PANEL_CENTER 233 // панель 466x466, см. clock_face.h

#define TICK_OUTER_R 204
#define TICK_LEN     43
#define TICK_WIDTH   12

#define DIGIT_RADIUS 167

// Трапеция по точкам пути из SVG: ширина у втулки (база), ширина у кончика
// (уже), длина. Рисуется один раз на lv_canvas (две заливки треугольником -
// ровный скос, в отличие от прежней версии из двух прямоугольников со
// ступенькой на стыке), дальше канвас целиком поворачивается как картинка.
#define HOUR_HAND_LEN     130
#define HOUR_HAND_BASE_W  24 // 2*12, см. "M-12 0 ... 12 0"
#define HOUR_HAND_TIP_W   15 // 2*7.5, см. "L-7.5 -130 L7.5 -130"

#define MIN_HAND_LEN    145
#define MIN_HAND_BASE_W 23 // 2*11.5
#define MIN_HAND_TIP_W  14 // 2*7

#define HUB_RADIUS 32

// Шрифт лицензионный (EurostileLT-Bold) - сам .ttf и сконвертированный из
// него clock_font_eurostile_68.c в git не попадают (см. .gitignore), генерить
// локально перед сборкой:
//   npx lv_font_conv --font eurostile-lt-bold.ttf --size 68 --bpp 4 --format lvgl
//     --range 0x30-0x39 --lv-include lvgl.h -o main/clock_font_eurostile_68.c
//     --lv-font-name clock_font_eurostile_68
extern const lv_font_t clock_font_eurostile_68;

static lv_obj_t *s_parent;
static lv_obj_t *s_hour_hand;
static lv_obj_t *s_min_hand;

// lv_canvas хранит указатель на буфер, не копию - своя статика на стрелку.
// ARGB8888 - нужен альфа-канал, чтобы углы вокруг трапеции были прозрачными,
// а не чёрным прямоугольником.
static uint8_t s_hour_canvas_buf[HOUR_HAND_BASE_W * HOUR_HAND_LEN * 4];
static uint8_t s_min_canvas_buf[MIN_HAND_BASE_W * MIN_HAND_LEN * 4];

static lv_color_t face_color(void) {
    return lv_color_hex(0xF2F2EC);
}

// Рисует стрелку-трапецию (широкое основание у втулки, узкий кончик) один
// раз на lv_canvas - двумя залитыми треугольниками (lv_draw_triangle), без
// ступеньки на стыке, в отличие от прежней версии из двух прямоугольников
// разной ширины. Канвас занимает прямоугольник [base_w x length] с базой по
// нижнему краю (local y=length) и кончиком по верхнему (local y=0) - дальше
// позиционируется/поворачивается как единая картинка, тем же способом, что
// и прежние прямоугольные сегменты (pivot на базе = центр циферблата).
static lv_obj_t *make_hand(lv_obj_t *parent, uint8_t *buf, int32_t base_w, int32_t tip_w, int32_t length) {
    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_obj_set_style_border_width(canvas, 0, 0);
    lv_canvas_set_buffer(canvas, buf, base_w, length, LV_COLOR_FORMAT_ARGB8888);
    // Трапецию растеризуем сами (суперсэмплинг 4x4, покрытие -> альфа): две заливки
    // lv_draw_triangle давали видимый шов по общей диагонали (края сглаживались раздельно).
    const lv_color_t fc = face_color();
    for (int32_t y = 0; y < length; y++) {
        float t = ((float)y + 0.5f) / (float)length;           // 0 - кончик, 1 - база
        for (int32_t x = 0; x < base_w; x++) {
            int cover = 0;
            for (int sy = 0; sy < 4; sy++) {
                float py = ((float)y + (sy + 0.5f) / 4.0f) / (float)length;
                float w = (float)tip_w + (float)(base_w - tip_w) * py;
                float xl = ((float)base_w - w) * 0.5f;
                for (int sx = 0; sx < 4; sx++) {
                    float px = (float)x + (sx + 0.5f) / 4.0f;
                    if (px >= xl && px <= xl + w) cover++;
                }
            }
            (void)t;
            uint8_t *p = buf + ((size_t)y * (size_t)base_w + (size_t)x) * 4;
            p[0] = fc.blue;
            p[1] = fc.green;
            p[2] = fc.red;
            p[3] = (uint8_t)(cover * 255 / 16);
        }
    }
    lv_obj_invalidate(canvas);

    lv_obj_set_pos(canvas, PANEL_CENTER - base_w / 2, PANEL_CENTER - length);
    lv_obj_set_style_transform_pivot_x(canvas, base_w / 2, 0);
    lv_obj_set_style_transform_pivot_y(canvas, length, 0);
    return canvas;
}

static void add_digit(lv_obj_t *parent, const char *text, int32_t dx, int32_t dy) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, face_color(), 0);
    lv_obj_set_style_text_font(label, &clock_font_eurostile_68, 0);
    lv_obj_align(label, LV_ALIGN_CENTER, dx, dy); // dx/dy - от центра ЭКРАНА, совпадает с центром циферблата
}

void clock_face_create(lv_obj_t *parent) {
    s_parent = parent;
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    // lv_scale только для 8 засечек (1/2/4/5/7/8/10/11) - 12/3/6/9 нарочно
    // "major" с длиной/шириной 0 (цифра вместо засечки), а сама дуга/кольцо
    // шкалы (LV_PART_MAIN) скрыта - в референсе нет соединяющего кольца.
    lv_obj_t *scale = lv_scale_create(parent);
    lv_obj_set_size(scale, TICK_OUTER_R * 2, TICK_OUTER_R * 2);
    lv_obj_align(scale, LV_ALIGN_CENTER, 0, 0);
    lv_scale_set_mode(scale, LV_SCALE_MODE_ROUND_INNER);
    // 13, не 12: у lv_scale угол = tick_idx * angle_range / (total_tick_count-1)
    // (формула для линейной шкалы, где 1й и последний тик - на разных
    // концах). На полном круге (angle_range=360) с total_tick_count=12 шаг
    // получается 360/11≈32.7° вместо 30° - засечки "уезжают". Лишняя 13я
    // точка (идёт по индексу 12, тоже major - совпадает по углу с индексом 0
    // и невидима) даёт верный шаг 360/12=30°.
    lv_scale_set_total_tick_count(scale, 13);
    lv_scale_set_major_tick_every(scale, 3); // major - позиции 12/3/6/9, там цифра вместо засечки
    lv_scale_set_range(scale, 0, 12);
    lv_scale_set_angle_range(scale, 360);
    lv_scale_set_rotation(scale, 270); // 0 (час "12") наверху, по часовой стрелке
    lv_scale_set_label_show(scale, false); // свои цифры - отдельными label, ниже

    lv_obj_set_style_length(scale, TICK_LEN, LV_PART_ITEMS);
    lv_obj_set_style_line_width(scale, TICK_WIDTH, LV_PART_ITEMS);
    lv_obj_set_style_line_color(scale, face_color(), LV_PART_ITEMS);

    lv_obj_set_style_length(scale, 0, LV_PART_INDICATOR);
    lv_obj_set_style_line_width(scale, 0, LV_PART_INDICATOR);

    lv_obj_set_style_border_width(scale, 0, 0);
    lv_obj_set_style_bg_opa(scale, LV_OPA_TRANSP, 0);
    lv_obj_set_style_arc_opa(scale, LV_OPA_TRANSP, LV_PART_MAIN); // скрыть кольцо шкалы - в референсе его нет
    lv_obj_set_style_line_width(scale, 0, LV_PART_MAIN);

    add_digit(parent, "12", 0, -DIGIT_RADIUS);
    add_digit(parent, "3", DIGIT_RADIUS, 0);
    add_digit(parent, "6", 0, DIGIT_RADIUS);
    add_digit(parent, "9", -DIGIT_RADIUS, 0);

    s_hour_hand = make_hand(parent, s_hour_canvas_buf, HOUR_HAND_BASE_W, HOUR_HAND_TIP_W, HOUR_HAND_LEN);
    s_min_hand = make_hand(parent, s_min_canvas_buf, MIN_HAND_BASE_W, MIN_HAND_TIP_W, MIN_HAND_LEN);

    lv_obj_t *hub = lv_obj_create(parent);
    lv_obj_remove_style_all(hub);
    lv_obj_set_size(hub, HUB_RADIUS * 2, HUB_RADIUS * 2);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, lv_color_hex(0x2E2E2E), 0);
    lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
    lv_obj_align(hub, LV_ALIGN_CENTER, 0, 0);

    clock_face_set_time(0, 0);
}

void clock_face_set_time(int hour, int minute) {
    // В состоянии покоя стрелка (см. make_hand()) уже указывает вверх (на
    // "12"), как rotate(0) в SVG - поправка +180° не нужна.
    float min_angle = (minute / 60.0f) * 360.0f;
    float hour_angle = (((hour % 12) + minute / 60.0f) / 12.0f) * 360.0f;

    lv_obj_set_style_transform_rotation(s_hour_hand, (int32_t)(hour_angle * 10.0f), 0);
    lv_obj_set_style_transform_rotation(s_min_hand, (int32_t)(min_angle * 10.0f), 0);

    // LVGL не до конца учитывает повёрнутый bbox при точечной инвалидации -
    // старая позиция стрелки не стирается, остаются "хвосты" (см. историю
    // коммитов). Проще и надёжнее перерисовать всю область циферблата
    // целиком - раз в минуту это ничего не стоит.
    lv_obj_invalidate(s_parent);
}
