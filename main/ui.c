#include "ui.h"
#include "clock_face.h"
#include "suspension_view.h"
#include <math.h>
#include "lvgl.h"

static lv_obj_t *s_content; // см. ui_antiburn_tick() - всё содержимое экрана рисуется сюда, не прямо на screen
static lv_obj_t *s_sync_label;
static lv_obj_t *s_page[2]; // 0 - часы, 1 - высота подвески
static int s_cur_page;

#define PAGE_COUNT_DOTS 11 // как в референсе: 11 точек, подвеска - четвёртая (индекс 3)

static lv_obj_t *make_page(lv_obj_t *parent) {
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(p, 0, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

void ui_show_page(int page) {
    s_cur_page = page % 2;
    for (int i = 0; i < 2; i++) {
        if (i == s_cur_page) lv_obj_remove_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_tap(lv_event_t *e) {
    (void)e;
    ui_show_page(s_cur_page + 1);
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

    s_page[0] = make_page(s_content);
    s_page[1] = make_page(s_content);
    clock_face_create(s_page[0]);
    suspension_view_create(s_page[1], 3, PAGE_COUNT_DOTS);
    suspension_view_set(NAN, NAN, NAN, NAN);

    // Пока переключение страниц - тап по экрану (временно, до нормальной
    // навигации/жестов).
    lv_obj_add_flag(s_content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_content, on_tap, LV_EVENT_CLICKED, NULL);
    ui_show_page(0);

    s_sync_label = lv_label_create(s_page[0]);
    lv_label_set_text(s_sync_label, "");
    lv_obj_set_style_text_color(s_sync_label, lv_color_white(), 0);
    lv_obj_align(s_sync_label, LV_ALIGN_CENTER, 0, 208); // под цифрой "6", внутри safe area (r=218)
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
