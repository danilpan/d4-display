#include "topo_bg.h"
#include "susp_topo.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include <stdio.h>
#include <math.h>
#include <stdbool.h>

#define W 466
#define H 466
#define COL_BG   0x15131F
#define COL_TOPO 0x2C2944


static uint16_t rgb565(uint32_t c) {
    return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

// Подмешивает COL_TOPO в пиксель с покрытием a (0..1).
static void plot(uint16_t *px, int x, int y, float a) {
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    uint16_t o = px[y * W + x];
    int r = (o >> 11) & 31, g = (o >> 5) & 63, b = o & 31;
    int tr = (COL_TOPO >> 19) & 31, tg = (COL_TOPO >> 10) & 63, tb = (COL_TOPO >> 3) & 31;
    r += (int)((tr - r) * a + (tr >= r ? 0.5f : -0.5f));
    g += (int)((tg - g) * a + (tg >= g ? 0.5f : -0.5f));
    b += (int)((tb - b) * a + (tb >= b ? 0.5f : -0.5f));
    px[y * W + x] = (uint16_t)((r << 11) | (g << 5) | b);
}

static inline float fpart(float v) { return v - floorf(v); }

static void wu_line(uint16_t *px, float x0, float y0, float x1, float y1) {
    bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
    if (steep) { float t = x0; x0 = y0; y0 = t; t = x1; x1 = y1; y1 = t; }
    if (x0 > x1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
    float dx = x1 - x0, dy = y1 - y0;
    float grad = dx < 1e-6f ? 1.0f : dy / dx;
    float y = y0;
    for (int x = (int)floorf(x0 + 0.5f); x <= (int)floorf(x1 + 0.5f); x++) {
        y = y0 + grad * ((float)x - x0);
        int yi = (int)floorf(y);
        float f = fpart(y);
        if (steep) { plot(px, yi, x, 1.0f - f); plot(px, yi + 1, x, f); }
        else       { plot(px, x, yi, 1.0f - f); plot(px, x, yi + 1, f); }
    }
}

static lv_image_dsc_t s_dsc;
static bool s_tried;

const lv_image_dsc_t *topo_bg_get(void) {
    if (s_dsc.data != NULL) return &s_dsc;
    if (s_tried) return NULL;
    s_tried = true;

    size_t bytes = (size_t)W * H * 2;
    void *buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        printf("# topo: no PSRAM for background, falling back to live lines\n");
        return NULL;
    }
    int64_t t0 = esp_timer_get_time();

    // Собственный растеризатор (сглаживание по Ву) прямо в буфер: через lv_draw_line
    // ~3700 отрезков занимали 9 с и упирались в внутреннюю RAM под временные слои.
    uint16_t *px = buf;
    const uint16_t bg565 = rgb565(COL_BG);
    for (size_t i = 0; i < (size_t)W * H; i++) px[i] = bg565;
    for (int i = 0; i < susp_topo_line_count; i++) {
        const lv_point_precise_t *p = susp_topo_lines[i].pts;
        for (uint32_t k = 1; k < susp_topo_lines[i].n; k++) {
            wu_line(px, p[k - 1].x, p[k - 1].y, p[k].x, p[k].y);
        }
    }

    s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_dsc.header.w = W;
    s_dsc.header.h = H;
    s_dsc.header.stride = W * 2;
    s_dsc.data_size = bytes;
    s_dsc.data = buf;
    printf("# topo: background rendered once in %lld ms\n", (long long)((esp_timer_get_time() - t0) / 1000));
    return &s_dsc;
}
