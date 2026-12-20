// Настольный симулятор экрана часов. Окно 466x466 (SDL2) или, с --shot,
// безоконный рендер одного кадра в PPM (для автоматической проверки/скриншотов).
//
//   ./d4_sim                       окно, время - системное
//   ./d4_sim --time 10:08          окно, фиксированное время
//   ./d4_sim --shot out.ppm [--time 10:08] [--round]
//
// --round: обнулить пиксели вне круга диаметром 466 (видимая область круглой
// панели под куполом).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>

#include "lvgl.h"
#include "ui.h"

#define W 466
#define H 466

static uint32_t tick_cb(void) { return SDL_GetTicks(); }

static void nop_flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    (void)a; (void)px;
    lv_display_flush_ready(d);
}

static int write_ppm(const char *path, lv_obj_t *obj, int round) {
    lv_draw_buf_t *snap = lv_snapshot_take(obj, LV_COLOR_FORMAT_RGB565);
    if (!snap) { fprintf(stderr, "snapshot failed\n"); return 1; }
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++) {
        const uint16_t *row = (const uint16_t *)((const uint8_t *)snap->data + (size_t)y * snap->header.stride);
        for (int x = 0; x < W; x++) {
            uint16_t p = row[x];
            uint8_t r = ((p >> 11) & 0x1F) * 255 / 31;
            uint8_t g = ((p >> 5) & 0x3F) * 255 / 63;
            uint8_t b = (p & 0x1F) * 255 / 31;
            if (round) {
                int dx = x - W / 2, dy = y - H / 2;
                if (dx * dx + dy * dy > (W / 2) * (W / 2)) r = g = b = 0;
            }
            fputc(r, f); fputc(g, f); fputc(b, f);
        }
    }
    fclose(f);
    lv_draw_buf_destroy(snap);
    return 0;
}

int main(int argc, char **argv) {
    const char *shot = NULL;
    int hh = -1, mm = -1, round = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--time") && i + 1 < argc) {
            if (sscanf(argv[++i], "%d:%d", &hh, &mm) != 2) { fprintf(stderr, "bad --time\n"); return 2; }
        } else if (!strcmp(argv[i], "--round")) round = 1;
        else { fprintf(stderr, "usage: %s [--shot out.ppm] [--time HH:MM] [--round]\n", argv[0]); return 2; }
    }

    lv_init();
    lv_tick_set_cb(tick_cb);

    if (shot) {
        static uint8_t buf[W * 40 * 2];
        lv_display_t *d = lv_display_create(W, H);
        lv_display_set_buffers(d, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
        lv_display_set_flush_cb(d, nop_flush);
    } else {
        lv_display_t *d = lv_sdl_window_create(W, H);
        lv_sdl_window_set_title(d, "D4 clock simulator");
        lv_sdl_mouse_create();
    }

    ui_init();

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    int cur_h = hh >= 0 ? hh : tmv.tm_hour, cur_m = hh >= 0 ? mm : tmv.tm_min;
    ui_set_time(cur_h, cur_m, tmv.tm_sec, false);

    if (shot) {
        for (int i = 0; i < 5; i++) { lv_timer_handler(); SDL_Delay(5); }
        return write_ppm(shot, lv_screen_active(), round);
    }

    uint32_t last = 0;
    for (;;) {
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
