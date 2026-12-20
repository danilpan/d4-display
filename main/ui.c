#include "ui.h"
#include "clock_face.h"
#include "suspension_view.h"
#include "d4_config.h"
#include <math.h>
#include "lvgl.h"

static lv_obj_t *s_content; // см. ui_antiburn_tick() - всё содержимое экрана рисуется сюда, не прямо на screen
static lv_obj_t *s_sync_label;
// Навигация: часы - "домашний" экран. Двойной тап уходит в режим виджетов
// (первый виджет) и обратно на часы; в режиме виджетов свайп влево/вправо
// листает виджеты по кругу. На часах свайпы ничего не делают.
// Реализованные виджеты (страницы). Новый виджет - добавить в IMPL_GAUGE[],
// создать страницу в ui_init(). Какие из них показываются и в каком порядке -
// решает конфигурация из приложения (ui_apply_config()).
#define WIDGET_COUNT      1
static const d4_gauge_t IMPL_GAUGE[WIDGET_COUNT] = {D4_GAUGE_SUSP_HEIGHT};
static uint8_t s_active[WIDGET_COUNT]; // индексы страниц включённых виджетов, в порядке показа
static int s_active_n;
#define SLIDE_MS          220
#define SCREEN_W          466

static lv_obj_t *s_dots[WIDGET_COUNT]; // индикатор очередности виджетов (только в режиме виджетов)
static lv_obj_t *s_dots_box;
static lv_obj_t *s_clock_page;
static lv_obj_t *s_widgets[WIDGET_COUNT];
static bool s_in_widgets;
static int s_cur_widget; // позиция в s_active[]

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

// Одна точка на каждый включённый виджет (их число/порядок будет задавать
// приложение), текущий - крупнее и ярче. Геометрия как в прежнем референсе:
// шаг 13 px, центр x=233, y=424, r=3 (текущая r=5), неактивные ~45% яркости.
static void dots_create(lv_obj_t *parent) {
    s_dots_box = lv_obj_create(parent);
    lv_obj_remove_style_all(s_dots_box);
    lv_obj_set_size(s_dots_box, SCREEN_W, SCREEN_W);
    lv_obj_set_pos(s_dots_box, 0, 0);
    for (int i = 0; i < WIDGET_COUNT; i++) {
        s_dots[i] = lv_obj_create(s_dots_box);
        lv_obj_remove_style_all(s_dots[i]);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(0xF2F2F7), 0);
    }
}

static void dots_update(void) {
    if (s_in_widgets) lv_obj_remove_flag(s_dots_box, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_dots_box, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < WIDGET_COUNT; i++) {
        if (i >= s_active_n) {
            lv_obj_add_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN);
        int r = (i == s_cur_widget) ? 5 : 3;
        lv_obj_set_size(s_dots[i], r * 2, r * 2);
        lv_obj_set_pos(s_dots[i], (int32_t)(233 + (i - (s_active_n - 1) / 2.0f) * 13) - r, 424 - r);
        lv_obj_set_style_bg_opa(s_dots[i], i == s_cur_widget ? LV_OPA_COVER : (lv_opa_t)115, 0);
    }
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
        } else if (s_active_n > 0) { // нет включённых виджетов - остаёмся на часах
            s_in_widgets = true;
            show_only(s_widgets[s_active[s_cur_widget]]);
        }
    } else if (s_in_widgets && s_active_n > 1) {
        int dir = (g == UI_GESTURE_SWIPE_LEFT) ? +1 : -1; // свайп влево - следующий виджет
        int next = (s_cur_widget + dir + s_active_n) % s_active_n;
        slide(s_widgets[s_active[s_cur_widget]], s_widgets[s_active[next]], dir);
        s_cur_widget = next;
    }
    dots_update();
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

// Выбирает из конфигурации реализованные виджеты в заданном порядке
// (нереализованные - расход топлива и т.п. - пропускаются, пока для них нет
// страниц). Если открытый сейчас виджет выключили - возвращаемся на часы.
void ui_apply_config(const d4_config_t *cfg) {
    uint8_t prev_page = s_active_n > 0 ? s_active[s_cur_widget] : 0xFF;
    s_active_n = 0;
    for (int i = 0; i < cfg->gauge_count; i++) {
        for (int w = 0; w < WIDGET_COUNT; w++) {
            if (IMPL_GAUGE[w] == (d4_gauge_t)cfg->gauges[i]) s_active[s_active_n++] = (uint8_t)w;
        }
    }
    s_cur_widget = 0;
    for (int i = 0; i < s_active_n; i++) {
        if (s_active[i] == prev_page) s_cur_widget = i; // остаёмся на том же виджете, если он ещё включён
    }
    if (s_in_widgets) {
        if (s_active_n == 0) {
            s_in_widgets = false;
            show_only(s_clock_page);
        } else {
            show_only(s_widgets[s_active[s_cur_widget]]);
        }
    }
    dots_update();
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
    suspension_view_create(s_widgets[0]);
    suspension_view_set(NAN, NAN, NAN, NAN);
    dots_create(s_content); // поверх страниц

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
    for (int w = 0; w < WIDGET_COUNT; w++) s_active[w] = (uint8_t)w;
    s_active_n = WIDGET_COUNT;
    show_only(s_clock_page);
    dots_update();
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
