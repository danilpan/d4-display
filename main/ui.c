#include "ui.h"
#include "lvgl.h"

static lv_obj_t *s_time_label;
static lv_obj_t *s_tilt_label;
static lv_obj_t *s_telemetry_label;
static lv_obj_t *s_touch_label;

// Подтверждает, что тач доходит до событий виджетов LVGL (а не только до
// сырого touch_cst9217_read в lv_port.c) - показывает координаты последнего клика.
static void touch_btn_event_cb(lv_event_t *e) {
    lv_obj_t *label = (lv_obj_t *)lv_event_get_user_data(e);
    lv_point_t p = {0, 0};
    lv_indev_t *indev = lv_indev_active();
    if (indev != NULL) {
        lv_indev_get_point(indev, &p);
    }
    lv_label_set_text_fmt(label, "last tap: %ld,%ld", (long)p.x, (long)p.y);
}

void ui_init(void) {
    lv_obj_t *screen = lv_screen_active();

    // Круглая панель: чем дальше строка от вертикального центра, тем меньше
    // видимой (под безелем) ширины - длинные строки класть ближе к центру,
    // короткие можно и повыше/пониже. Все позиции - от LV_ALIGN_CENTER, чтобы
    // не путать две системы отсчёта (сверху/от центра).
    lv_obj_t *title = lv_label_create(screen);
    lv_label_set_text(title, "D4 Round Display");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -170);

    s_time_label = lv_label_create(screen);
    lv_label_set_text(s_time_label, "time: --");
    lv_obj_align(s_time_label, LV_ALIGN_CENTER, 0, -70);

    s_tilt_label = lv_label_create(screen);
    lv_label_set_text(s_tilt_label, "roll/pitch: --");
    lv_obj_align(s_tilt_label, LV_ALIGN_CENTER, 0, -10);

    s_telemetry_label = lv_label_create(screen);
    lv_label_set_text(s_telemetry_label, "telemetry: waiting for node...");
    lv_obj_align(s_telemetry_label, LV_ALIGN_CENTER, 0, 30);

    lv_obj_t *btn = lv_button_create(screen);
    lv_obj_align(btn, LV_ALIGN_CENTER, 0, 80);
    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "tap me");

    s_touch_label = lv_label_create(screen);
    lv_label_set_text(s_touch_label, "last tap: --");
    lv_obj_align(s_touch_label, LV_ALIGN_CENTER, 0, 130);

    lv_obj_add_event_cb(btn, touch_btn_event_cb, LV_EVENT_CLICKED, s_touch_label);
}

void ui_set_time(int year, int month, int day, int hour, int minute, int second, bool integrity_lost) {
    // Короче, чем "YYYY-MM-DD HH:MM:SS (no sync)" - на круглой панели рядом с
    // центром строка такой длины не влезает по ширине под безелем.
    lv_label_set_text_fmt(s_time_label, "%02d:%02d:%02d%s", hour, minute, second,
                           integrity_lost ? "*" : "");
}

void ui_set_tilt(float roll, float pitch) {
    lv_label_set_text_fmt(s_tilt_label, "roll/pitch: %.1f / %.1f", roll, pitch);
}

void ui_set_telemetry(const d4_telemetry_msg_t *t) {
    lv_label_set_text_fmt(s_telemetry_label, "rpm=%.0f speed=%.0f coolant=%.0f",
                           t->rpm, t->vehicle_speed_kmh, t->coolant_temp_c);
}
