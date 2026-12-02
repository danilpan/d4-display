// Прошивка дисплея D4 (ESP-NOW -> BLE GATT -> UI). См. CLAUDE.md в корне
// репозитория и main/board.h (распиновка со ссылкой на источник).
//
// Этот первый проход поднимает то, что можно сделать без дополнительных
// решений: общую шину I2C, RTC (PCF85063) и акселерометр IMU (QMI8658) для
// крена/тангажа - оба пункта прямо названы в CLAUDE.md ("Данные", уровень 1).
//
// Приём телеметрии/DTC по ESP-NOW от OBD-узла реализован (espnow_link.h,
// d4_protocol.h - формат и пэйринг согласованы, см. CLAUDE.md "Формат
// сообщений ESP-NOW").
//
// Рендер на AMOLED (CO5300, QSPI) поднят через официальный компонент
// esp_lcd_co5300 (lcd_co5300.c), тач (CST9217) - через
// waveshare/esp_lcd_touch_cst9217 (touch_cst9217.c). UI - LVGL9
// (lv_port.c/ui.c): минимальный самодельный порт без esp-bsp/esp_lvgl_port
// (CONFIG_LV_OS_NONE - LVGL не управляет своим потоком, lv_timer_handler()
// вызывается из этого же цикла). espnow_rx_cb вызывается из контекста
// Wi-Fi-таска, а не этого - поэтому телеметрия передаётся в UI через
// критическую секцию (s_telemetry_lock), а не прямым вызовом ui_set_telemetry
// из callback'а.
//
// Сознательно НЕ реализовано в этом проходе:
//  - BLE GATT к приложению: формат сообщений не согласован (см. CLAUDE.md
//    "Открытые вопросы").
//  - AXP2101 (питание/заряд) и TCA9554 (экспандер прерываний): пока не нужны
//    для вывода крена/тангажа и времени, добавить при необходимости кнопок/IRQ.
//  - Приём времени от телефона/CAN (RTC читается, но не устанавливается -
//    пока нет источника достоверного времени).

#include <stdio.h>
#include <string.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "d4_protocol.h"
#include "espnow_link.h"
#include "i2c_bus.h"
#include "imu_qmi8658.h"
#include "lcd_co5300.h"
#include "lv_port.h"
#include "rtc_pcf85063.h"
#include "touch_cst9217.h"
#include "ui.h"

#define LV_LOOP_PERIOD_MS       50
#define SENSOR_PRINT_PERIOD_MS 1000

static portMUX_TYPE s_telemetry_lock = portMUX_INITIALIZER_UNLOCKED;
static d4_telemetry_msg_t s_latest_telemetry;
static bool s_telemetry_pending = false;

static void espnow_rx_cb(const uint8_t *data, size_t len) {
    if (len < 1) {
        return;
    }
    uint8_t type = data[0];

    if (type == D4_MSG_TELEMETRY && len >= sizeof(d4_telemetry_msg_t)) {
        const d4_telemetry_msg_t *t = (const d4_telemetry_msg_t *)data;
        printf("# telemetry seq=%u rpm=%.0f speed=%.0fkmh coolant=%.0fC map=%.0fkPa"
               " iat=%.0fC load=%.0f%% throttle=%.0f%% timing=%.1fdeg vbat=%.2fV"
               " dtc=%u valid=0x%02x flags=0x%02x\n",
               t->seq, t->rpm, t->vehicle_speed_kmh, t->coolant_temp_c, t->intake_map_kpa,
               t->intake_air_temp_c, t->engine_load_pct, t->throttle_pos_pct,
               t->timing_advance_deg, t->vbat_v, t->dtc_count, t->valid_mask, t->flags);

        // espnow_rx_cb идёт из контекста Wi-Fi-таска - LVGL трогаем только из
        // app_main (CONFIG_LV_OS_NONE, нет встроенной блокировки), поэтому
        // просто кэшируем снимок под критической секцией, а ui_set_telemetry
        // вызывается ниже, в app_main.
        portENTER_CRITICAL(&s_telemetry_lock);
        s_latest_telemetry = *t;
        s_telemetry_pending = true;
        portEXIT_CRITICAL(&s_telemetry_lock);
    } else if (type == D4_MSG_DTC && len >= sizeof(d4_dtc_msg_t)) {
        const d4_dtc_msg_t *d = (const d4_dtc_msg_t *)data;
        if (d->count == 0) {
            printf("# telemetry dtc(source=0x%02x): none\n", d->source);
        } else {
            for (uint8_t i = 0; i < d->count && i < D4_DTC_MAX_CODES; i++) {
                printf("# telemetry dtc(source=0x%02x): %s\n", d->source, d->codes[i]);
            }
        }
    }
}

void app_main(void) {
    printf("# D4 display v0.1 starting...\n");

    if (espnow_link_init(espnow_rx_cb) != ESP_OK) {
        printf("# espnow: init failed, continuing without it\n");
    }

    ESP_ERROR_CHECK(i2c_bus_init());

    esp_err_t rtc_err = rtc_pcf85063_init();
    if (rtc_err != ESP_OK) {
        printf("# rtc: init failed (%s)\n", esp_err_to_name(rtc_err));
    }

    esp_err_t imu_err = imu_qmi8658_init();
    if (imu_err != ESP_OK) {
        printf("# imu: init failed (%s)\n", esp_err_to_name(imu_err));
    }

    esp_lcd_panel_handle_t lcd_panel = NULL;
    esp_lcd_panel_io_handle_t lcd_io = NULL;
    esp_err_t lcd_err = lcd_co5300_init(&lcd_panel, &lcd_io);
    if (lcd_err != ESP_OK) {
        printf("# lcd: init failed (%s)\n", esp_err_to_name(lcd_err));
    }

    esp_err_t touch_err = touch_cst9217_init();
    if (touch_err != ESP_OK) {
        printf("# touch: init failed (%s)\n", esp_err_to_name(touch_err));
    }

    bool ui_ok = false;
    if (lcd_err == ESP_OK) {
        if (lv_port_init(lcd_panel, lcd_io) != ESP_OK) {
            printf("# lvgl: port init failed\n");
        } else {
            ui_init();
            ui_ok = true;
            printf("# lvgl: ui up\n");
        }
    }

    TickType_t next_sensor_print = xTaskGetTickCount();

    for (;;) {
        if ((int32_t)(xTaskGetTickCount() - next_sensor_print) >= 0) {
            if (rtc_err == ESP_OK) {
                rtc_time_t t;
                if (rtc_pcf85063_get_time(&t) == ESP_OK) {
                    printf("# rtc: %04d-%02d-%02d %02d:%02d:%02d%s\n",
                           t.year, t.month, t.day, t.hour, t.minute, t.second,
                           t.clock_integrity_lost ? " (integrity lost - требует установки)" : "");
                    if (ui_ok) {
                        ui_set_time(t.year, t.month, t.day, t.hour, t.minute, t.second, t.clock_integrity_lost);
                    }
                }
            }

            if (imu_err == ESP_OK) {
                float roll, pitch;
                if (imu_qmi8658_read_tilt(&roll, &pitch) == ESP_OK) {
                    printf("roll=%.1f pitch=%.1f\n", roll, pitch);
                    if (ui_ok) {
                        ui_set_tilt(roll, pitch);
                    }
                }
            }

            next_sensor_print = xTaskGetTickCount() + pdMS_TO_TICKS(SENSOR_PRINT_PERIOD_MS);
        }

        if (ui_ok) {
            d4_telemetry_msg_t telemetry_copy;
            bool have_telemetry = false;
            portENTER_CRITICAL(&s_telemetry_lock);
            if (s_telemetry_pending) {
                telemetry_copy = s_latest_telemetry;
                s_telemetry_pending = false;
                have_telemetry = true;
            }
            portEXIT_CRITICAL(&s_telemetry_lock);
            if (have_telemetry) {
                ui_set_telemetry(&telemetry_copy);
            }

            lv_timer_handler();
        }

        vTaskDelay(pdMS_TO_TICKS(LV_LOOP_PERIOD_MS));
    }
}
