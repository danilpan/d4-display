#include "lv_port.h"
#include "lcd_co5300.h"
#include "touch_cst9217.h"

#include <stdio.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "lvgl.h"

#define LV_TICK_PERIOD_MS 5
#define LV_BUF_LINES      40 // максимум; при нехватке памяти ниже перебираются меньшие. Было: 80 строк (74 КБ) не влезали: после Wi-Fi+BLE самый большой DMA-блок ~32 КБ, lv_port_init падал с NO_MEM. Единый буфер, без двойной буферизации

static esp_lcd_panel_handle_t s_panel;
static volatile uint32_t s_flush_count;

uint32_t lv_port_flush_count(void) { return s_flush_count; }

static void tick_cb(void *arg) {
    (void)arg;
    lv_tick_inc(LV_TICK_PERIOD_MS);
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    (void)disp;

    // esp_lcd_co5300 не трогает data_endian (не читает это поле вообще) -
    // панель ждёт RGB565 старшим байтом вперёд, а LVGL/наш буфер хранит его в
    // естественном для ESP32 (little-endian) порядке. Без свопа серые тона
    // уезжают в зелёный/голубой (R=G=B=0x2E превращается в ~(96,164,72) -
    // заметно зелёный), а сглаженные края шрифта/линий дают розово-зелёную
    // кайму - потому что полутона (не чистые 0x0000/0xFFFF) куда
    // чувствительнее к перепутанным байтам, чем закрашенные области.
    int32_t w = area->x2 - area->x1 + 1;
    int32_t h = area->y2 - area->y1 + 1;
    uint16_t *pixels = (uint16_t *)px_map;
    size_t count = (size_t)w * (size_t)h;
    for (size_t i = 0; i < count; i++) {
        pixels[i] = __builtin_bswap16(pixels[i]);
    }

    // lv_display_flush_ready() вызывается из color_trans_done_cb() ниже,
    // когда DMA реально закончит читать px_map - не раньше (см. lv_port.h).
    esp_lcd_panel_draw_bitmap(s_panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, px_map);
}

static bool color_trans_done_cb(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx) {
    (void)io;
    (void)edata;
    lv_display_t *disp = (lv_display_t *)user_ctx;
    s_flush_count++;
    lv_display_flush_ready(disp);
    return false; // не нужно будить таск с более высоким приоритетом
}

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    static bool was_pressed = false;
    uint16_t x, y;
    bool pressed = touch_cst9217_read(&x, &y);

    if (pressed) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }

    if (pressed && !was_pressed) {
        printf("# touch: down x=%u y=%u\n", x, y);
    } else if (!pressed && was_pressed) {
        printf("# touch: up\n");
    }
    was_pressed = pressed;
}

esp_err_t lv_port_init(esp_lcd_panel_handle_t panel, esp_lcd_panel_io_handle_t io) {
    s_panel = panel;
    lv_init();

    const esp_timer_create_args_t tick_timer_args = {
        .callback = tick_cb,
        .name = "lv_tick",
    };
    esp_timer_handle_t tick_timer = NULL;
    esp_err_t err = esp_timer_create(&tick_timer_args, &tick_timer);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_timer_start_periodic(tick_timer, (uint64_t)LV_TICK_PERIOD_MS * 1000ULL);
    if (err != ESP_OK) {
        return err;
    }

    lv_display_t *disp = lv_display_create(LCD_CO5300_H_RES, LCD_CO5300_V_RES);
    if (disp == NULL) {
        return ESP_ERR_NO_MEM;
    }
    // Чем больше строк в буфере, тем меньше кусков на кадр (поворот стрелок
    // пересчитывается на каждый кусок). Берём самый большой, что влезает.
    static const int try_lines[] = {LV_BUF_LINES, 30, 20};
    size_t buf_size = 0;
    void *buf = NULL;
    for (size_t i = 0; i < sizeof(try_lines) / sizeof(try_lines[0]) && buf == NULL; i++) {
        buf_size = (size_t)LCD_CO5300_H_RES * try_lines[i] * sizeof(uint16_t);
        buf = heap_caps_malloc(buf_size, MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
        if (buf != NULL) {
            printf("# lvgl: draw buffer %d lines (%u KB)\n", try_lines[i], (unsigned)(buf_size / 1024));
        }
    }
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    lv_display_set_buffers(disp, buf, NULL, buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush_cb);

    const esp_lcd_panel_io_callbacks_t io_cbs = {
        .on_color_trans_done = color_trans_done_cb,
    };
    err = esp_lcd_panel_io_register_event_callbacks(io, &io_cbs, disp);
    if (err != ESP_OK) {
        return err;
    }

    lv_indev_t *indev = lv_indev_create();
    if (indev == NULL) {
        return ESP_ERR_NO_MEM;
    }
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    // Двойной тап в LVGL: два касания не дальше scroll_limit (по умолчанию 10 px) друг от друга и
    // не дольше long_press_time (400 мс) между отпусканиями - для пальца на панели 466x466 слишком строго.
    // long_press_time заодно задаёт долгое нажатие (экран настроек на часах).
    lv_indev_set_long_press_time(indev, 600);
    lv_indev_set_scroll_limit(indev, 24);
    lv_indev_set_read_cb(indev, touch_read_cb);

    return ESP_OK;
}
