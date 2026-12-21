// Настольный симулятор экрана часов. Два окна: часы 466x466 (то, что видно на
// панели) и справа служебная панель HUD со значениями, пришедшими из лога
// (d4-sniffer/replay_log.py -> UDP 127.0.0.1:9999). HUD - только для
// отладки симулятора, в прошивку не попадает.
//
//   ./d4_sim                              окна, время системное
//   ./d4_sim --time 10:08 [--port 9999]
//   ./d4_sim --shot out.ppm [--hud-shot hud.ppm] [--time 10:08] [--round]
//            [--feed "rpm=1112 coolant=46 fl=15 gear=D"]    безоконный рендер
//   ./d4_sim --verbose                    печатать принятые датаграммы
//
// --round: обнулить пиксели вне круга диаметром 466 (видимая область круглой
// панели под куполом).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>

#include "lvgl.h"
#include "telemetry.h"
#include "ui.h"

#define W 466
#define H 466
#define HUD_W 320

static uint32_t tick_cb(void) { return SDL_GetTicks(); }

static void nop_flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    (void)a; (void)px;
    lv_display_flush_ready(d);
}

static int write_ppm(const char *path, lv_obj_t *obj, int w, int h, int round) {
    lv_draw_buf_t *snap = lv_snapshot_take(obj, LV_COLOR_FORMAT_RGB565);
    if (!snap) { fprintf(stderr, "snapshot failed\n"); return 1; }
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++) {
        const uint16_t *row = (const uint16_t *)((const uint8_t *)snap->data + (size_t)y * snap->header.stride);
        for (int x = 0; x < w; x++) {
            uint16_t p = row[x];
            uint8_t r = ((p >> 11) & 0x1F) * 255 / 31;
            uint8_t g = ((p >> 5) & 0x3F) * 255 / 63;
            uint8_t b = (p & 0x1F) * 255 / 31;
            if (round) {
                int dx = x - w / 2, dy = y - h / 2;
                if (dx * dx + dy * dy > (w / 2) * (w / 2)) r = g = b = 0;
            }
            fputc(r, f); fputc(g, f); fputc(b, f);
        }
    }
    fclose(f);
    lv_draw_buf_destroy(snap);
    return 0;
}

// ---- HUD ------------------------------------------------------------------

static lv_obj_t *s_hud_label;

static void hud_create(lv_display_t *hud) {
    lv_obj_t *scr = lv_display_get_screen_active(hud);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    s_hud_label = lv_label_create(scr);
    lv_obj_set_style_text_color(s_hud_label, lv_color_hex(0xDDDDDD), 0);
    lv_obj_align(s_hud_label, LV_ALIGN_TOP_LEFT, 12, 12);
    lv_label_set_text(s_hud_label, "waiting for data\nUDP :9999");
}

static int fmt_val(char *dst, size_t n, const char *name, float v, const char *fmt) {
    if (isnan(v)) return snprintf(dst, n, "%-9s --\n", name);
    char val[24];
    snprintf(val, sizeof(val), fmt, v);
    return snprintf(dst, n, "%-9s %s\n", name, val);
}

static void hud_update(const sim_telemetry_t *t) {
    char buf[512];
    size_t o = 0;
    o += snprintf(buf + o, sizeof(buf) - o, "log t = %.1f s\n\n", t->t_log);
    o += fmt_val(buf + o, sizeof(buf) - o, "RPM", t->rpm, "%.0f");
    o += fmt_val(buf + o, sizeof(buf) - o, "coolant", t->coolant, "%.0f");
    o += fmt_val(buf + o, sizeof(buf) - o, "speed", t->speed, "%.0f");
    o += fmt_val(buf + o, sizeof(buf) - o, "oil", t->oil, "%.1f");
    o += fmt_val(buf + o, sizeof(buf) - o, "steer", t->steer, "%.1f");
    o += snprintf(buf + o, sizeof(buf) - o, "\nheight FL FR RL RR\n");
    float h[4] = {t->fl, t->fr, t->rl, t->rr};
    for (int i = 0; i < 4; i++) {
        if (isnan(h[i])) o += snprintf(buf + o, sizeof(buf) - o, " --");
        else o += snprintf(buf + o, sizeof(buf) - o, " %.0f", h[i]);
    }
    o += snprintf(buf + o, sizeof(buf) - o, "\n\nterrain  %s\ngear     %s\n",
                  t->terrain[0] ? t->terrain : "--", t->gear[0] ? t->gear : "--");
    lv_label_set_text(s_hud_label, buf);
}

// Строка режима из проигрывателя лога -> байт 7 кадра 0x422 (как в прошивке).
static void apply_gauges(const sim_telemetry_t *t) {
    for (int id = 0; id < 16; id++) if (!isnan(t->g[id])) ui_set_gauge((d4_gauge_t)id, true, t->g[id]);
    ui_set_gauge(D4_GAUGE_RPM, !isnan(t->rpm), t->rpm);
    ui_set_gauge(D4_GAUGE_COOLANT, !isnan(t->coolant), t->coolant);
    ui_set_gauge(D4_GAUGE_SPEED, !isnan(t->speed), t->speed);
    ui_set_gauge(D4_GAUGE_OIL_LEVEL, !isnan(t->oil), t->oil);
}

static void apply_terrain(const char *t) {
    static const struct { const char *n; uint8_t raw; } M[] = {
        {"normal", 0x60}, {"snow", 0x61}, {"sand", 0x63}, {"mud", 0x64}, {"rocks", 0x6B}};
    for (unsigned i = 0; i < sizeof(M) / sizeof(M[0]); i++) {
        if (!strcmp(t, M[i].n)) { ui_set_terrain(true, M[i].raw); return; }
    }
    ui_set_terrain(false, 0);
}

int main(int argc, char **argv) {
    int fahrenheit = 0; const char *doseq = NULL, *shot = NULL, *hud_shot = NULL, *feed = NULL;
    int page = 0, hh = -1, mm = -1, round = 0, port = 9999, verbose = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--do") && i + 1 < argc) doseq = argv[++i];
        else if (!strcmp(argv[i], "--hud-shot") && i + 1 < argc) hud_shot = argv[++i];
        else if (!strcmp(argv[i], "--feed") && i + 1 < argc) feed = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) {
            if (sscanf(argv[++i], "%d:%d", &hh, &mm) != 2) { fprintf(stderr, "bad --time\n"); return 2; }
        } else if (!strcmp(argv[i], "--page") && i + 1 < argc) page = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fahrenheit")) fahrenheit = 1;
        else if (!strcmp(argv[i], "--round")) round = 1;
        else if (!strcmp(argv[i], "--verbose")) verbose = 1;
        else {
            fprintf(stderr, "usage: %s [--shot out.ppm] [--hud-shot hud.ppm] [--feed \"k=v ...\"] [--page N] [--time HH:MM] [--round] [--port N] [--verbose]\n", argv[0]);
            return 2;
        }
    }

    lv_init();
    lv_tick_set_cb(tick_cb);

    lv_display_t *main_disp, *hud_disp;
    if (shot) {
        static uint8_t buf1[W * 40 * 2], buf2[HUD_W * 40 * 2];
        main_disp = lv_display_create(W, H);
        lv_display_set_buffers(main_disp, buf1, NULL, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(main_disp, nop_flush);
        hud_disp = lv_display_create(HUD_W, H);
        lv_display_set_buffers(hud_disp, buf2, NULL, sizeof(buf2), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(hud_disp, nop_flush);
    } else {
        main_disp = lv_sdl_window_create(W, H);
        lv_sdl_window_set_title(main_disp, "D4 clock simulator");
        lv_sdl_mouse_create();
        hud_disp = lv_sdl_window_create(HUD_W, H);
        lv_sdl_window_set_title(hud_disp, "D4 sim - HUD (log data)");
        SDL_SetWindowPosition(lv_sdl_window_get_window(main_disp), 80, 120);
        SDL_SetWindowPosition(lv_sdl_window_get_window(hud_disp), 80 + W + 20, 120);
    }

    lv_display_set_default(main_disp);
    ui_init(); // рисует на экране main_disp (через lv_screen_active())
    hud_create(hud_disp);
    if (page) ui_gesture(UI_GESTURE_DOUBLE_TAP); // --page 1 = сразу в виджеты

    sim_telemetry_t tel;
    telemetry_reset(&tel);
    if (feed) telemetry_apply_line(&tel, feed);
    hud_update(&tel);
    ui_set_suspension(tel.fl, tel.fr, tel.rl, tel.rr);
    apply_terrain(tel.terrain);
    ui_set_trans_temp(!isnan(tel.trans), tel.trans);
    apply_gauges(&tel);

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    ui_set_time(hh >= 0 ? hh : tmv.tm_hour, hh >= 0 ? mm : tmv.tm_min, tmv.tm_sec, false);

    if (fahrenheit) {
        d4_config_t c = {.gauge_count = D4_GAUGE_COUNT, .temp_unit = D4_TEMP_F, .brightness = 80};
        for (int i = 0; i < D4_GAUGE_COUNT; i++) c.gauges[i] = (uint8_t)i;
        ui_apply_config(&c);
    }

    // --do "dlr": последовательность жестов (d=двойной тап, l/r=свайп) - проверка навигации без мыши
    for (const char *c = doseq ? doseq : ""; *c; c++) {
        if (*c == 'd') ui_gesture(UI_GESTURE_DOUBLE_TAP);
        else if (*c == 'l') ui_gesture(UI_GESTURE_SWIPE_LEFT);
        else if (*c == 'r') ui_gesture(UI_GESTURE_SWIPE_RIGHT);
        else if (*c == 's') ui_gesture(UI_GESTURE_LONG_PRESS); // экран настроек
        else if (*c == 'k') ui_show_passkey(123456);          // код сопряжения
    }

    if (shot) {
        for (int i = 0; i < 80; i++) { lv_timer_handler(); SDL_Delay(5); } // ~400 мс: дожидаемся анимации слайда
        int rc = write_ppm(shot, lv_display_get_screen_active(main_disp), W, H, round);
        if (!rc && hud_shot) rc = write_ppm(hud_shot, lv_display_get_screen_active(hud_disp), HUD_W, H, 0);
        return rc;
    }

    int fd = telemetry_udp_open(port);
    if (fd < 0) fprintf(stderr, "UDP :%d не открылся (порт занят?) - данные из лога не придут\n", port);
    else fprintf(stderr, "слушаю UDP 127.0.0.1:%d\n", port);

    uint32_t last = 0;
    for (;;) {
        if (fd >= 0 && telemetry_udp_poll(fd, &tel)) {
            hud_update(&tel);
            ui_set_suspension(tel.fl, tel.fr, tel.rl, tel.rr);
    apply_terrain(tel.terrain);
    ui_set_trans_temp(!isnan(tel.trans), tel.trans);
    apply_gauges(&tel);
            if (verbose)
                fprintf(stderr, "t=%.1f rpm=%.0f coolant=%.0f oil=%.1f steer=%.1f fl=%.0f fr=%.0f rl=%.0f rr=%.0f terrain=%s gear=%s\n",
                        tel.t_log, tel.rpm, tel.coolant, tel.oil, tel.steer, tel.fl, tel.fr, tel.rl, tel.rr,
                        tel.terrain, tel.gear);
        }
        lv_timer_handler();
        SDL_Delay(5);
        if (hh < 0 && SDL_GetTicks() - last > 1000) {
            last = SDL_GetTicks();
            now = time(NULL);
            localtime_r(&now, &tmv);
            ui_set_time(tmv.tm_hour, tmv.tm_min, tmv.tm_sec, false);
        }
    }
}
