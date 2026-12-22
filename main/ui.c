#include "ui.h"
#include "clock_face.h"
#include "suspension_view.h"
#include "terrain_view.h"
#include "gauge_view.h"
#include "photo_view.h"
#include "attitude.h"
#include "d4_config.h"
#include "ble_link.h"
#include <stdio.h>
#include <math.h>
#include "lvgl.h"

static lv_obj_t *s_content; // см. ui_antiburn_tick() - всё содержимое экрана рисуется сюда, не прямо на screen
static lv_obj_t *s_sync_label;
// Навигация: часы - "домашний" экран. Двойной тап уходит в режим виджетов
// (первый виджет) и обратно на часы; в режиме виджетов свайп влево/вправо
// листает виджеты по кругу. На часах свайпы ничего не делают.
// Реализованные виджеты (страницы), см. GAUGES[] ниже. Какие из них
// показываются и в каком порядке - решает конфигурация из приложения
// (ui_apply_config()).
// Страницы: 0 - подвеска, 1 - Terrain, дальше - универсальные круговые
// индикаторы из таблицы GAUGES. Пороги - ориентировочные, уточнить по
// реальным данным; оформление ВРЕМЕННОЕ (заменить на SVG владельца).
static const struct {
    d4_gauge_t id;
    gauge_view_cfg_t cfg;
} GAUGES[] = {
    {D4_GAUGE_COOLANT,         {"ENGINE",        GV_TEMP,         NULL,     0,  40, 130, 105, 115, "COOLANT TEMP",   2, &gauge_icon_coolant}},
    {D4_GAUGE_OIL_TEMP,        {"ENGINE",        GV_TEMP,         NULL,     0,  40, 160, 130, 145, "OIL TEMP",       2, NULL}},
    {D4_GAUGE_TRANS_TEMP,      {"TRANSMISSION",  GV_TEMP,         NULL,     0,  20, 140, 110, 130, "FLUID TEMP",     3, &gauge_icon_trans}},
    {D4_GAUGE_OIL_LEVEL,       {"ENGINE",        GV_VOLUME_L,     NULL,     1,   0,   9, NAN, NAN, "OIL LEVEL",      2, NULL}},
    {D4_GAUGE_COMPRESSOR_TEMP, {"COMPRESSOR",    GV_TEMP,         NULL,     0,   0, 120,  90, 105, "AIR SUSPENSION", 3, &gauge_icon_compressor}},
    // Единицы давления в канале не определены (сырое значение DID 0x3B07).
    {D4_GAUGE_GALLERY_PRESSURE,{"SUSPENSION",    GV_PLAIN,        "RAW",    0,   0, 600, NAN, NAN, "AIR PRESSURE",   2, NULL}},
    {D4_GAUGE_RPM,             {"RPM",           GV_PLAIN,        "RPM",    0,   0,6000,5000,5500, "ENGINE SPEED",   2, NULL}},
    {D4_GAUGE_SPEED,           {"SPEED",         GV_PLAIN,        "KM/H",   0,   0, 240, NAN, NAN, "VEHICLE",        2, NULL}},
    {D4_GAUGE_MAP,             {"MAP",           GV_PRESSURE_KPA, NULL,     0,   0, 240, NAN, NAN, "MANIFOLD PRESS", 2, NULL}},
    {D4_GAUGE_INTAKE_TEMP,     {"INTAKE",        GV_TEMP,         NULL,     0, -20,  70,  60,  65, "AIR TEMP",       2, NULL}},
    {D4_GAUGE_ENGINE_LOAD,     {"ENGINE",        GV_PLAIN,        "%",      0,   0, 100, NAN, NAN, "LOAD",           2, NULL}},
    {D4_GAUGE_THROTTLE,        {"THROTTLE",      GV_PLAIN,        "%",      0,   0, 100, NAN, NAN, "POSITION",       2, NULL}},
    {D4_GAUGE_IGNITION_ANGLE,  {"IGNITION",      GV_PLAIN,        "\xC2\xB0", 0, -10,  50, NAN, NAN, "TIMING ADVANCE", 2, NULL}},
    {D4_GAUGE_EST_GEAR,        {"GEAR",          GV_PLAIN,        "",       0,   0,   6, NAN, NAN, "ESTIMATED",      0, NULL}},
};
#define GAUGE_N      (sizeof(GAUGES) / sizeof(GAUGES[0]))
#define PHOTO_PAGE   (2 + GAUGE_N)
#define WIDGET_COUNT (3 + GAUGE_N)
static gauge_view_t *s_gauge_views[GAUGE_N];

static d4_gauge_t impl_gauge(int w) {
    if (w == 0) return D4_GAUGE_SUSP_HEIGHT;
    if (w == 1) return D4_GAUGE_TERRAIN;
    if (w == PHOTO_PAGE) return D4_GAUGE_PHOTO;
    return GAUGES[w - 2].id;
}
static uint8_t s_active[WIDGET_COUNT]; // индексы страниц включённых виджетов, в порядке показа
static int s_active_n;
#define SLIDE_MS          220
#define SCREEN_W          466

static lv_obj_t *s_dots[WIDGET_COUNT]; // индикатор очередности виджетов (только в режиме виджетов)
static lv_obj_t *s_dots_box;
static lv_obj_t *s_clock_page;
static lv_obj_t *s_widgets[WIDGET_COUNT];
static bool s_in_widgets;
static bool s_in_settings;   // экран настроек (долгое нажатие на часах)
static lv_obj_t *s_settings_page;
static lv_obj_t *s_settings_status;
static lv_obj_t *s_passkey_overlay; // поверх всего: код сопряжения
static lv_obj_t *s_passkey_label;
extern const lv_font_t susp_font_50; // Eurostile, цифры 0-9 (см. suspension_view.c)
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

static void prepare_page(lv_obj_t *page);

static void slide(lv_obj_t *from, lv_obj_t *to, int dir) { // dir=+1: новый виджет приезжает справа
    prepare_page(to);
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

// Запекает фон шкалы перед первым показом страницы (см. gauge_view_prepare).
static void prepare_page(lv_obj_t *page) {
    for (unsigned g = 0; g < GAUGE_N; g++) {
        if (s_widgets[2 + g] == page) gauge_view_prepare(s_gauge_views[g]);
    }
}

static void show_only(lv_obj_t *page) {
    prepare_page(page);
    lv_obj_t *all[WIDGET_COUNT + 1] = {s_clock_page};
    for (int i = 0; i < WIDGET_COUNT; i++) all[i + 1] = s_widgets[i];
    for (int i = 0; i < WIDGET_COUNT + 1; i++) {
        lv_anim_delete(all[i], set_x_cb);
        lv_obj_set_x(all[i], 0);
        if (all[i] == page) lv_obj_remove_flag(all[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(all[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static void settings_show(bool on);

void ui_gesture(ui_gesture_t g) {
    if (g == UI_GESTURE_LONG_PRESS) { // долгое нажатие на часах - экран настроек
        if (!s_in_widgets && !s_in_settings) settings_show(true);
        return;
    }
    if (s_in_settings || (s_passkey_overlay && !lv_obj_has_flag(s_passkey_overlay, LV_OBJ_FLAG_HIDDEN))) return;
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

// LVGL считает коротким кликом любое отпускание без прокрутки - и свайп тоже (корень не
// скроллится). Два свайпа подряд тогда давали "двойной клик" и экран прыгал на часы.
// Поэтому двойной тап игнорируем, если только что был жест-свайп.
#define SWIPE_DOUBLE_TAP_GUARD_MS 700
static uint32_t s_last_swipe_tick;
static bool s_swipe_seen;

static void on_double_click(lv_event_t *e) {
    (void)e;
    if (s_swipe_seen && lv_tick_elaps(s_last_swipe_tick) < SWIPE_DOUBLE_TAP_GUARD_MS) return;
    ui_gesture(UI_GESTURE_DOUBLE_TAP);
}

static void on_gesture(lv_event_t *e) {
    (void)e;
    s_last_swipe_tick = lv_tick_get();
    s_swipe_seen = true;
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
    if (d == LV_DIR_LEFT) ui_gesture(UI_GESTURE_SWIPE_LEFT);
    else if (d == LV_DIR_RIGHT) ui_gesture(UI_GESTURE_SWIPE_RIGHT);
}

// Выбирает из конфигурации реализованные виджеты в заданном порядке
// (нереализованные - расход топлива и т.п. - пропускаются, пока для них нет
// страниц). Если открытый сейчас виджет выключили - возвращаемся на часы.
void ui_apply_config(const d4_config_t *cfg) {
    for (unsigned g = 0; g < GAUGE_N; g++) {
        gauge_view_set_units(s_gauge_views[g], cfg->temp_unit, cfg->pressure_unit, cfg->volume_unit);
    }
    uint8_t prev_page = s_active_n > 0 ? s_active[s_cur_widget] : 0xFF;
    s_active_n = 0;
    for (int i = 0; i < cfg->gauge_count; i++) {
        for (int w = 0; w < WIDGET_COUNT; w++) {
            if (impl_gauge(w) == (d4_gauge_t)cfg->gauges[i]) s_active[s_active_n++] = (uint8_t)w;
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


// ---- Экран настроек (минимум: привязка телефонов) ---------------------------

static char s_att_msg[40]; // итог последней калибровки крена (показывается вместо строки Pairing)

static void settings_refresh(void) {
    if (!s_in_settings) return;
    char b[96];
    if (!ble_link_is_up()) {
        snprintf(b, sizeof b, "Bluetooth is off");
    } else {
        char second[40];
        if (s_att_msg[0]) snprintf(second, sizeof second, "%s", s_att_msg);
        else snprintf(second, sizeof second, "Pairing: %s", ble_link_pairing_open() ? "OPEN" : "closed");
        snprintf(b, sizeof b, "Phones paired: %d\n%s", ble_link_bond_count(), second);
    }
    lv_label_set_text(s_settings_status, b);
}

static void settings_timer_cb(lv_timer_t *t) { (void)t; settings_refresh(); }

static void settings_show(bool on) {
    s_in_settings = on;
    s_att_msg[0] = 0;
    if (on) {
        lv_obj_remove_flag(s_settings_page, LV_OBJ_FLAG_HIDDEN);
        settings_refresh();
    } else {
        lv_obj_add_flag(s_settings_page, LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_pair_btn(lv_event_t *e) { (void)e; ble_link_open_pairing(120); settings_refresh(); }
static void on_forget_btn(lv_event_t *e) { (void)e; ble_link_forget_all(); settings_refresh(); }
static void on_calibrate_btn(lv_event_t *e) {
    (void)e;
    float r, p;
    if (attitude_calibrate(&r, &p) == ESP_OK) snprintf(s_att_msg, sizeof s_att_msg, "Level set: %.1f / %.1f", r, p);
    else snprintf(s_att_msg, sizeof s_att_msg, "Calibration failed");
    settings_refresh();
}
static void on_back_btn(lv_event_t *e) { (void)e; settings_show(false); }

static void on_long_press(lv_event_t *e) {
    (void)e;
    ui_gesture(UI_GESTURE_LONG_PRESS);
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, int32_t y, lv_event_cb_t cb) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, 260, 52);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x3A3660), 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    return b;
}

static void settings_create(lv_obj_t *parent) {
    s_settings_page = make_page(parent);
    lv_obj_set_style_bg_color(s_settings_page, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_settings_page, LV_OPA_COVER, 0);
    lv_obj_t *title = lv_label_create(s_settings_page);
    lv_label_set_text(title, "Settings");
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 50);
    s_settings_status = lv_label_create(s_settings_page);
    lv_obj_set_style_text_color(s_settings_status, lv_color_hex(0xBDB8EC), 0);
    lv_obj_set_style_text_align(s_settings_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_settings_status, 300);
    lv_obj_align(s_settings_status, LV_ALIGN_TOP_MID, 0, 95);
    make_button(s_settings_page, "Pair new phone", 145, on_pair_btn);
    make_button(s_settings_page, "Forget all phones", 203, on_forget_btn);
    make_button(s_settings_page, "Calibrate attitude", 261, on_calibrate_btn);
    make_button(s_settings_page, "Back", 319, on_back_btn);
    lv_obj_add_flag(s_settings_page, LV_OBJ_FLAG_HIDDEN);
    lv_timer_create(settings_timer_cb, 500, NULL);
}

static void passkey_create(lv_obj_t *parent) {
    s_passkey_overlay = make_page(parent);
    lv_obj_set_style_bg_color(s_passkey_overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_passkey_overlay, LV_OPA_COVER, 0);
    lv_obj_t *t = lv_label_create(s_passkey_overlay);
    lv_label_set_text(t, "Pairing code");
    lv_obj_set_style_text_color(t, lv_color_hex(0xBDB8EC), 0);
    lv_obj_align(t, LV_ALIGN_CENTER, 0, -70);
    s_passkey_label = lv_label_create(s_passkey_overlay);
    lv_obj_set_style_text_font(s_passkey_label, &susp_font_50, 0);
    lv_obj_set_style_text_color(s_passkey_label, lv_color_white(), 0);
    lv_label_set_text(s_passkey_label, "000000");
    lv_obj_align(s_passkey_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_t *h = lv_label_create(s_passkey_overlay);
    lv_label_set_text(h, "Enter it on your phone");
    lv_obj_set_style_text_color(h, lv_color_hex(0x8E88C9), 0);
    lv_obj_align(h, LV_ALIGN_CENTER, 0, 70);
    lv_obj_add_flag(s_passkey_overlay, LV_OBJ_FLAG_HIDDEN);
}

void ui_show_passkey(uint32_t code) {
    char b[16];
    snprintf(b, sizeof b, "%06u", (unsigned)(code % 1000000)); // в шрифте только цифры - без пробела
    lv_label_set_text(s_passkey_label, b);
    lv_obj_remove_flag(s_passkey_overlay, LV_OBJ_FLAG_HIDDEN);
}

void ui_hide_passkey(void) { lv_obj_add_flag(s_passkey_overlay, LV_OBJ_FLAG_HIDDEN); }

void ui_photo_refresh(void) { photo_view_refresh(); }

void ui_set_gauge(d4_gauge_t id, bool valid, float value) {
    for (unsigned g = 0; g < GAUGE_N; g++) {
        if (GAUGES[g].id == id) {
            gauge_view_set(s_gauge_views[g], valid, value);
            return;
        }
    }
}

void ui_set_trans_temp(bool valid, float temp_c) { ui_set_gauge(D4_GAUGE_TRANS_TEMP, valid, temp_c); }

void ui_set_terrain(bool valid, uint8_t raw) { terrain_view_set(valid, raw); }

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
    s_widgets[1] = make_page(s_content);
    terrain_view_create(s_widgets[1]);
    for (unsigned g = 0; g < GAUGE_N; g++) {
        s_widgets[2 + g] = make_page(s_content);
        s_gauge_views[g] = gauge_view_create(s_widgets[2 + g], &GAUGES[g].cfg);
    }
    s_widgets[PHOTO_PAGE] = make_page(s_content);
    photo_view_create(s_widgets[PHOTO_PAGE]);
    suspension_view_set(NAN, NAN, NAN, NAN);
    dots_create(s_content); // поверх страниц

    s_sync_label = lv_label_create(s_clock_page);
    lv_label_set_text(s_sync_label, "");
    lv_obj_set_style_text_color(s_sync_label, lv_color_white(), 0);
    lv_obj_align(s_sync_label, LV_ALIGN_CENTER, 0, 208); // под цифрой "6", внутри safe area (r=218)

    make_unclickable(s_content);
    settings_create(s_content); // после make_unclickable: кнопкам нужен клик
    passkey_create(s_content);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    // GESTURE_BUBBLE здесь нельзя: LVGL тогда ищет получателя жеста среди
    // родителей экрана, не находит и жест (свайп) не приходит вообще.
    lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(screen, on_double_click, LV_EVENT_DOUBLE_CLICKED, NULL);
    lv_obj_add_event_cb(screen, on_gesture, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(screen, on_long_press, LV_EVENT_LONG_PRESSED, NULL);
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
