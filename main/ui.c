#include "ui.h"
#include "clock_face.h"
#include "suspension_view.h"
#include <math.h>
#include "lvgl.h"

static lv_obj_t *s_content; // см. ui_antiburn_tick() - всё содержимое экрана рисуется сюда, не прямо на screen
static lv_obj_t *s_sync_label;
// Навигация: часы - "домашний" экран. Двойной тап уходит в режим виджетов
// (первый виджет) и обратно на часы; в режиме виджетов свайп влево/вправо
// листает виджеты по кругу. На часах свайпы ничего не делают.
#define WIDGET_COUNT      1 // сейчас: подвеска. Новый виджет - добавить в s_widgets[] и сюда
#define SLIDE_MS          220
#define SCREEN_W          466
#define PAGE_COUNT_DOTS   11 // как в референсе: 11 точек, подвеска - четвёртая (индекс 3)

static lv_obj_t *s_clock_page;
static lv_obj_t *s_widgets[WIDGET_COUNT];
static bool s_in_widgets;
static int s_cur_widget;

static lv_obj_t *make_page(lv_obj_t *parent) {
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(p, 0, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

// Все нажатия/жесты должны доходить до экрана, а не оседать на дочерних
// объектах (lv_obj по умолчанию clickable) - снимаем флаг со всего поддерева.
static void make_unclickable(lv_obj_t *o) {
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n; i++) make_unclickable(lv_obj_get_child(o, i));
}

static void set_x_cb(void *obj, int32_t x) { lv_obj_set_x((lv_obj_t *)obj, x); }

static void hide_cb(lv_anim_t *a) { lv_obj_add_flag((lv_obj_t *)a->var, LV_OBJ_FLAG_HIDDEN); }

static void slide(lv_obj_t *from, lv_obj_t *to, int dir) { // dir=+1: новый виджет приезжает справа
    lv_obj_remove_flag(to, LV_OBJ_FLAG_HIDDEN);
    lv_anim_delete(from, set_x_cb);
    lv_anim_delete(to, set_x_cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_duration(&a, SLIDE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, set_x_cb);
    lv_anim_set_var(&a, to);
    lv_anim_set_values(&a, dir * SCREEN_W, 0);
    lv_anim_start(&a);
    lv_anim_set_var(&a, from);
    lv_anim_set_values(&a, lv_obj_get_x(from), -dir * SCREEN_W);
    lv_anim_set_completed_cb(&a, hide_cb);
    lv_anim_start(&a);
}

static void show_only(lv_obj_t *page) {
    lv_obj_t *all[WIDGET_COUNT + 1] = {s_clock_page};
    for (int i = 0; i < WIDGET_COUNT; i++) all[i + 1] = s_widgets[i];
    for (int i = 0; i < WIDGET_COUNT + 1; i++) {
        lv_anim_delete(all[i], set_x_cb);
        lv_obj_set_x(all[i], 0);
        if (all[i] == page) lv_obj_remove_flag(all[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(all[i], LV_OBJ_FLAG_HIDDEN);
    }
}

void ui_gesture(ui_gesture_t g) {
    if (g == UI_GESTURE_DOUBLE_TAP) {
        if (s_in_widgets) {
            s_in_widgets = false;
            show_only(s_clock_page);
        } else {
            s_in_widgets = true;
            show_only(s_widgets[s_cur_widget]);
        }
    } else if (s_in_widgets && WIDGET_COUNT > 1) {
        int dir = (g == UI_GESTURE_SWIPE_LEFT) ? +1 : -1; // свайп влево - следующий виджет
        int next = (s_cur_widget + dir + WIDGET_COUNT) % WIDGET_COUNT;
        slide(s_widgets[s_cur_widget], s_widgets[next], dir);
        s_cur_widget = next;
    }
}

static void on_double_click(lv_event_t *e) {
    (void)e;
    ui_gesture(UI_GESTURE_DOUBLE_TAP);
}

static void on_gesture(lv_event_t *e) {
    (void)e;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    if (d == LV_DIR_LEFT) ui_gesture(UI_GESTURE_SWIPE_LEFT);
    else if (d == LV_DIR_RIGHT) ui_gesture(UI_GESTURE_SWIPE_RIGHT);
}

void ui_set_suspension(float fl, float fr, float rl, float rr) {
    suspension_view_set(fl, fr, rl, rr);
}

void ui_init(void) {
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    // Контейнер на весь экран - clock_face_create() и всё остальное рисуется
    // в нём, а не прямо на screen, чтобы ui_antiburn_tick() мог двигать всё
    // содержимое целиком на несколько пикселей (защита AMOLED от выгорания
    // статичного циферблата, см. CLAUDE.md "Режим стоянки дисплея").
    s_content = lv_obj_create(screen);
    lv_obj_remove_style_all(s_content);
    lv_obj_set_size(s_content, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(s_content, 0, 0);
    lv_obj_set_style_bg_opa(s_content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_content, 0, 0);

    s_clock_page = make_page(s_content);
    s_widgets[0] = make_page(s_content);
    clock_face_create(s_clock_page);
    suspension_view_create(s_widgets[0], 3, PAGE_COUNT_DOTS);
    suspension_view_set(NAN, NAN, NAN, NAN);

    s_sync_label = lv_label_create(s_clock_page);
    lv_label_set_text(s_sync_label, "");
    lv_obj_set_style_text_color(s_sync_label, lv_color_white(), 0);
    lv_obj_align(s_sync_label, LV_ALIGN_CENTER, 0, 208); // под цифрой "6", внутри safe area (r=218)

    make_unclickable(s_content);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(screen, on_double_click, LV_EVENT_DOUBLE_CLICKED, NULL);
    lv_obj_add_event_cb(screen, on_gesture, LV_EVENT_GESTURE, NULL);
    s_in_widgets = false;
    show_only(s_clock_page);
}

void ui_set_time(int hour, int minute, int second, bool integrity_lost) {
    (void)second; // циферблат без секундной стрелки - см. clock_face.h
    clock_face_set_time(hour, minute);
    lv_label_set_text(s_sync_label, integrity_lost ? "no sync" : "");
}

void ui_antiburn_tick(void) {
    // Небольшой цикл смещений - экран и content чёрные в любом положении
    // (см. ui_init()), поэтому края при сдвиге не видны.
    static const int8_t offsets[][2] = {{0, 0}, {2, 0}, {0, 2}, {-2, 0}, {0, -2}};
    static uint8_t idx;
    idx = (idx + 1) % (sizeof(offsets) / sizeof(offsets[0]));
    lv_obj_set_pos(s_content, offsets[idx][0], offsets[idx][1]);
}
