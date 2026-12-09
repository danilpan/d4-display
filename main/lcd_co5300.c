#include "lcd_co5300.h"
#include "board.h"

#include <string.h>

#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"

#define LCD_HOST            SPI2_HOST
#define LCD_PCLK_HZ         (40 * 1000 * 1000)
#define LCD_DMA_CHUNK_LINES 80 // как в примерах вендора/esp_lcd_co5300 - ограничивает размер DMA-буфера

esp_err_t lcd_co5300_init(esp_lcd_panel_handle_t *out_panel, esp_lcd_panel_io_handle_t *out_io) {
    spi_bus_config_t buscfg = CO5300_PANEL_BUS_QSPI_CONFIG(
        BOARD_LCD_PCLK_GPIO, BOARD_LCD_DATA0_GPIO, BOARD_LCD_DATA1_GPIO,
        BOARD_LCD_DATA2_GPIO, BOARD_LCD_DATA3_GPIO,
        LCD_CO5300_H_RES * LCD_DMA_CHUNK_LINES * sizeof(uint16_t));
    esp_err_t err = spi_bus_initialize(LCD_HOST, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        return err;
    }

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = CO5300_PANEL_IO_QSPI_CONFIG(BOARD_LCD_CS_GPIO, NULL, NULL);
    io_config.pclk_hz = LCD_PCLK_HZ;
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle);
    if (err != ESP_OK) {
        return err;
    }

    // vendor_config без init_cmds - используем встроенную дефолтную
    // последовательность инициализации CO5300 из esp_lcd_co5300, а не
    // самодельную (см. комментарий в lcd_co5300.h).
    static const co5300_vendor_config_t vendor_config = {
        .flags = {.use_qspi_interface = 1},
    };
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = BOARD_LCD_RST_GPIO,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *)&vendor_config,
    };
    esp_lcd_panel_handle_t panel = NULL;
    err = esp_lcd_new_panel_co5300(io_handle, &panel_config, &panel);
    if (err != ESP_OK) {
        return err;
    }

    // x_gap=6 - как в вендорском BSP (waveshare/esp32_s3_touch_amoled_1_75)
    // для этой же панели. Без этого смещения правый край картинки уезжал в
    // неверно адресуемую область GRAM контроллера - визуально выглядело как
    // вертикальная зелёная полоска у правого края экрана (подтверждено: на
    // вендорской прошивке с set_gap артефакта нет, на нашей без него - был).
    err = esp_lcd_panel_set_gap(panel, 6, 0);
    if (err != ESP_OK) {
        return err;
    }

    err = esp_lcd_panel_reset(panel);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_lcd_panel_init(panel);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_lcd_panel_disp_on_off(panel, true);
    if (err != ESP_OK) {
        return err;
    }

    *out_panel = panel;
    *out_io = io_handle;
    return ESP_OK;
}

esp_err_t lcd_co5300_fill_color(esp_lcd_panel_handle_t panel, uint16_t color_rgb565) {
    size_t chunk_px = (size_t)LCD_CO5300_H_RES * LCD_DMA_CHUNK_LINES;
    uint16_t *line_buf = heap_caps_malloc(chunk_px * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (line_buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    for (size_t i = 0; i < chunk_px; i++) {
        line_buf[i] = color_rgb565;
    }

    esp_err_t err = ESP_OK;
    for (int y = 0; y < LCD_CO5300_V_RES; y += LCD_DMA_CHUNK_LINES) {
        int lines = LCD_DMA_CHUNK_LINES;
        if (y + lines > LCD_CO5300_V_RES) {
            lines = LCD_CO5300_V_RES - y;
        }
        err = esp_lcd_panel_draw_bitmap(panel, 0, y, LCD_CO5300_H_RES, y + lines, line_buf);
        if (err != ESP_OK) {
            break;
        }
    }

    heap_caps_free(line_buf);
    return err;
}
