#include "ui.h"
#include "clock_face.h"
#include "lvgl.h"

#define CLOCK_DIAMETER 400 // панель 466x466 - оставляем отступ от безеля

static lv_obj_t *s_sync_label;

void ui_init(void) {
    lv_obj_t *screen = lv_screen_active();
    clock_face_create(screen, CLOCK_DIAMETER);

    s_sync_label = lv_label_create(screen);
    lv_label_set_text(s_sync_label, "");
    lv_obj_align(s_sync_label, LV_ALIGN_CENTER, 0, 140); // под центром, не вылезает за безель
}

void ui_set_time(int hour, int minute, int second, bool integrity_lost) {
    clock_face_set_time(hour, minute, second);
    lv_label_set_text(s_sync_label, integrity_lost ? "no sync" : "");
}
