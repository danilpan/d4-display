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
// вызывается из этого же цикла). Первый реальный экран - аналоговый циферблат
// (ui.c/clock_face.c), один из визуальных режимов DAO Motion (см. CLAUDE.md
// "Данные"); переключение между режимами (4 угла подвески, Terrain Response,
// крен/тангаж...) пока не реализовано.
//
// Режим стоянки (power_mode.h, см. CLAUDE.md "Режим стоянки дисплея") решает
// до какой глубины инициализировать периферию на этом запуске: FULL (зажигание
// вкл.) поднимает всё как раньше; PREVIEW (разбужено движением на стоянке)
// поднимает только LCD/UI на минимальной яркости, без ESP-NOW/тача - до
// события "зажигание включилось" или истечения окна предпросмотра
// power_mode_decide_boot() сама решает, что из этого показывать, а когда
// нечего показывать - уходит в глубокий сон и не возвращается вовсе
// (app_main в этом случае не продолжает выполняться на этом запуске).
//
// Телеметрия/DTC по ESP-NOW от узла пока только печатается в консоль
// (espnow_rx_cb) - в UI ещё не выведена, экран с часами её не показывает.
//
// Сознательно НЕ реализовано в этом проходе:
//  - BLE GATT к приложению: формат сообщений не согласован (см. CLAUDE.md
//    "Открытые вопросы").
//  - AXP2101 (питание/заряд) и TCA9554 (экспандер прерываний): пока не нужны
//    для вывода крена/тангажа и времени, добавить при необходимости кнопок/IRQ.
//    В частности, AXP2101 НЕ отключает питание RTC/IMU/тача на время
//    глубокого сна (см. CLAUDE.md "Режим стоянки дисплея" - "AXP2101:
//    проверить...") - реальный ток в сне будет выше целевого ~1 мА, пока не
//    замерено и не сделано.
//  - Приём времени от телефона/CAN (RTC читается, но не устанавливается -
//    пока нет источника достоверного времени).
//  - Пробуждение касанием экрана из глубокого сна (см. CLAUDE.md - "желательно,
//    если тач умеет будить из сна" - не проверено, какой режим энергосбережения
//    поддерживает CST9217, вслепую не реализовывали).

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "d4_protocol.h"
#include "ble_link.h"
#include "d4_config.h"
#include "espnow_link.h"
#include "health.h"
#include "i2c_bus.h"
#include "imu_qmi8658.h"
#include "attitude.h"
#include "lcd_co5300.h"
#include "lv_port.h"
#include "power_mode.h"
#include "rtc_pcf85063.h"
#include "touch_cst9217.h"
#include "ui.h"

#define LV_LOOP_PERIOD_MS       10 // 50 мс давало потолок 20 кадров/с; сон ниже подстраивается под lv_timer_handler()
#define SENSOR_PRINT_PERIOD_MS 1000
#define ANTIBURN_PERIOD_MS     (5 * 60 * 1000) // см. CLAUDE.md "Режим стоянки дисплея" - pixel shift

// Последний снимок высот от узла. Пишется из ESP-NOW-коллбэка (wifi-таск),
// читается в главном цикле - LVGL из коллбэка трогать нельзя.
static volatile d4_suspension_msg_t s_susp_rx;
static volatile bool s_susp_new;
static volatile d4_terrain_msg_t s_terrain_rx;
static volatile bool s_terrain_new;
static volatile d4_trans_temp_msg_t s_trans_rx;
static volatile bool s_trans_new;
static volatile d4_telemetry_msg_t s_tel_rx;
static volatile bool s_tel_new;
static volatile bool s_tel_seen;
static volatile d4_air_msg_t s_air_rx;
static volatile bool s_air_new;

static d4_config_t s_cfg; // настройки из приложения (NVS), см. d4_config.h
static bool s_ble_up;

static void fill_link_status(ble_link_status_t *out);

// BLE поднимается только в полном режиме (зажигание вкл.): в стоянке радио выключено.
static void start_ble(void) {
    if (s_ble_up) return;
    ble_link_set_status_provider(fill_link_status);
    esp_err_t err = ble_link_init(&s_cfg);
    printf("# ble: init %s\n", err == ESP_OK ? "ok" : esp_err_to_name(err));
    s_ble_up = (err == ESP_OK);
}

// Применяет событие от приложения (вызывать из главного цикла - LVGL/I2C не потокобезопасны).
static void handle_ble_event(const ble_link_evt_t *e, bool ui_ok, esp_err_t rtc_err) {
    if (e->type == BLE_LINK_EVT_CONFIG) {
        s_cfg = e->config;
        power_mode_set_user_brightness(s_cfg.brightness);
        if (ui_ok) ui_apply_config(&s_cfg);
    } else if (e->type == BLE_LINK_EVT_PASSKEY) {
        printf("# ble: pairing code shown on screen\n");
        if (ui_ok) ui_show_passkey(e->passkey);
    } else if (e->type == BLE_LINK_EVT_PHOTO) {
        if (ui_ok) ui_photo_refresh();
    } else if (e->type == BLE_LINK_EVT_PAIR_DONE) {
        if (ui_ok) ui_hide_passkey();
    } else if (e->type == BLE_LINK_EVT_SET_TIME) {
        if (rtc_err != ESP_OK) {
            printf("# ble: set_time ignored - RTC not available\n");
            return;
        }
        time_t local = (time_t)(e->epoch + (int64_t)e->tz_offset_min * 60);
        struct tm tm;
        gmtime_r(&local, &tm);
        rtc_time_t t = {.year = tm.tm_year + 1900, .month = tm.tm_mon + 1, .day = tm.tm_mday, .weekday = tm.tm_wday,
                        .hour = tm.tm_hour, .minute = tm.tm_min, .second = tm.tm_sec};
        esp_err_t err = rtc_pcf85063_set_time(&t);
        printf("# ble: RTC set to %04d-%02d-%02d %02d:%02d:%02d (%s)\n", t.year, t.month, t.day, t.hour, t.minute,
               t.second, err == ESP_OK ? "ok" : esp_err_to_name(err));
    }
}

// Состояние цепочки для приложения (читается из таска BLE).
static void fill_link_status(ble_link_status_t *out) {
    uint32_t age = espnow_link_peer_age_ms();
    out->node_age_ms = age;
    out->node_linked = age < 30000; // HELLO узла раз в 10 с
    if (s_tel_seen) {
        d4_telemetry_msg_t t;
        memcpy(&t, (const void *)&s_tel_rx, sizeof(t));
        out->vbat_valid = true;
        out->vbat_v = t.vbat_v;
        out->dtc_present = (t.flags & D4_FLAG_DTC_PRESENT) != 0;
    }
}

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
        memcpy((void *)&s_tel_rx, data, sizeof(d4_telemetry_msg_t));
        s_tel_new = true;
        s_tel_seen = true;
    } else if (type == D4_MSG_AIR && len >= sizeof(d4_air_msg_t)) {
        memcpy((void *)&s_air_rx, data, sizeof(d4_air_msg_t));
        s_air_new = true;
    } else if (type == D4_MSG_SUSPENSION && len >= sizeof(d4_suspension_msg_t)) {
        memcpy((void *)&s_susp_rx, data, sizeof(d4_suspension_msg_t));
        s_susp_new = true;
    } else if (type == D4_MSG_TERRAIN && len >= sizeof(d4_terrain_msg_t)) {
        memcpy((void *)&s_terrain_rx, data, sizeof(d4_terrain_msg_t));
        s_terrain_new = true;
    } else if (type == D4_MSG_TRANS_TEMP && len >= sizeof(d4_trans_temp_msg_t)) {
        memcpy((void *)&s_trans_rx, data, sizeof(d4_trans_temp_msg_t));
        s_trans_new = true;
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

    power_mode_gpio_init();

    ESP_ERROR_CHECK(i2c_bus_init());

    esp_err_t rtc_err = rtc_pcf85063_init();
    if (rtc_err != ESP_OK) {
        printf("# rtc: init failed (%s)\n", esp_err_to_name(rtc_err));
    }

    esp_err_t imu_err = imu_qmi8658_init();
    if (imu_err != ESP_OK) {
        printf("# imu: init failed (%s)\n", esp_err_to_name(imu_err));
    }

    // Может не вернуться вовсе - если ничего показывать не нужно, сама
    // уходит в esp_deep_sleep_start() (см. power_mode.h).
    power_mode_t mode = power_mode_decide_boot();
    bool full = (mode == POWER_MODE_FULL);

    if (full) {
        if (espnow_link_init(espnow_rx_cb) != ESP_OK) {
            printf("# espnow: init failed, continuing without it\n");
        }
        d4_config_load(&s_cfg);
        power_mode_set_user_brightness(s_cfg.brightness);
        start_ble();
    } else {
        d4_config_load(&s_cfg);
        power_mode_set_user_brightness(s_cfg.brightness);
        printf("# power: PREVIEW - skipping ESP-NOW/touch init (ignition off)\n");
    }

    esp_lcd_panel_handle_t lcd_panel = NULL;
    esp_lcd_panel_io_handle_t lcd_io = NULL;
    esp_err_t lcd_err = lcd_co5300_init(&lcd_panel, &lcd_io);
    if (lcd_err != ESP_OK) {
        printf("# lcd: init failed (%s)\n", esp_err_to_name(lcd_err));
    }

    // В PREVIEW тач не нужен (нет взаимодействия, только показать часы) -
    // не поднимаем, чтобы быстрее вернуться в сон. Если зажигание включат
    // во время PREVIEW, main-loop ниже поднимет его при переходе в FULL.
    esp_err_t touch_err = ESP_ERR_NOT_FINISHED;
    if (full) {
        touch_err = touch_cst9217_init();
        if (touch_err != ESP_OK) {
            printf("# touch: init failed (%s)\n", esp_err_to_name(touch_err));
        }
    }

    bool ui_ok = false;
    if (lcd_err == ESP_OK) {
        if (lv_port_init(lcd_panel, lcd_io) != ESP_OK) {
            printf("# lvgl: port init failed\n");
        } else {
            ui_init();
            ui_apply_config(&s_cfg);
            ui_ok = true;
            printf("# lvgl: ui up (%s)\n", full ? "FULL" : "PREVIEW");
            if (!full) {
                power_mode_apply_preview_brightness(lcd_panel);
            }
        }
    }

    TickType_t next_sensor_print = xTaskGetTickCount();
    TickType_t next_antiburn = xTaskGetTickCount() + pdMS_TO_TICKS(ANTIBURN_PERIOD_MS);

    for (;;) {
        if ((int32_t)(xTaskGetTickCount() - next_sensor_print) >= 0) {
            if (rtc_err == ESP_OK) {
                rtc_time_t t;
                if (rtc_pcf85063_get_time(&t) == ESP_OK) {
                    printf("# rtc: %04d-%02d-%02d %02d:%02d:%02d%s\n",
                           t.year, t.month, t.day, t.hour, t.minute, t.second,
                           t.clock_integrity_lost ? " (integrity lost - требует установки)" : "");
                    if (ui_ok) {
                        ui_set_time(t.hour, t.minute, t.second, t.clock_integrity_lost);
                    }
                }
            }

            if (imu_err == ESP_OK) {
                float roll, pitch;
                if (attitude_read(&roll, &pitch) == ESP_OK) {
                    printf("roll=%.1f pitch=%.1f\n", roll, pitch);
                }
            }

            next_sensor_print = xTaskGetTickCount() + pdMS_TO_TICKS(SENSOR_PRINT_PERIOD_MS);
        }

        if (ui_ok && (int32_t)(xTaskGetTickCount() - next_antiburn) >= 0) {
            ui_antiburn_tick();
            next_antiburn = xTaskGetTickCount() + pdMS_TO_TICKS(ANTIBURN_PERIOD_MS);
        }

        // Следит за зажиганием/окном предпросмотра. Когда пора спать - сама
        // гасит панель и уходит в esp_deep_sleep_start(), не возвращается.
        power_mode_step_t step = power_mode_loop_step(&mode, lcd_panel);
        if (step == POWER_MODE_STEP_PROMOTE_TO_FULL) {
            full = true;
            if (espnow_link_init(espnow_rx_cb) != ESP_OK) {
                printf("# espnow: init failed, continuing without it\n");
            }
            start_ble();
            if (touch_err != ESP_OK) {
                touch_err = touch_cst9217_init();
                if (touch_err != ESP_OK) {
                    printf("# touch: init failed (%s)\n", esp_err_to_name(touch_err));
                }
            }
        }

        if (ui_ok && s_trans_new) {
            d4_trans_temp_msg_t t;
            memcpy(&t, (const void *)&s_trans_rx, sizeof(t));
            s_trans_new = false;
            ui_set_trans_temp(t.valid != 0, t.temp_c);
        }

        if (ui_ok && s_tel_new) {
            d4_telemetry_msg_t t;
            memcpy(&t, (const void *)&s_tel_rx, sizeof(t));
            s_tel_new = false;
            ui_set_gauge(D4_GAUGE_COOLANT, t.valid_mask & D4_VALID_COOLANT_TEMP, t.coolant_temp_c);
            ui_set_gauge(D4_GAUGE_RPM, t.valid_mask & D4_VALID_RPM, t.rpm);
            ui_set_gauge(D4_GAUGE_SPEED, t.valid_mask & D4_VALID_VEHICLE_SPEED, t.vehicle_speed_kmh);
            ui_set_gauge(D4_GAUGE_MAP, t.valid_mask & D4_VALID_INTAKE_MAP, t.intake_map_kpa);
            ui_set_gauge(D4_GAUGE_INTAKE_TEMP, t.valid_mask & D4_VALID_INTAKE_AIR_TEMP, t.intake_air_temp_c);
            ui_set_gauge(D4_GAUGE_ENGINE_LOAD, t.valid_mask & D4_VALID_ENGINE_LOAD, t.engine_load_pct);
            ui_set_gauge(D4_GAUGE_THROTTLE, t.valid_mask & D4_VALID_THROTTLE_POS, t.throttle_pos_pct);
            ui_set_gauge(D4_GAUGE_IGNITION_ANGLE, t.valid_mask & D4_VALID_TIMING_ADVANCE, t.timing_advance_deg);
        }

        if (ui_ok && s_air_new) {
            d4_air_msg_t a;
            memcpy(&a, (const void *)&s_air_rx, sizeof(a));
            s_air_new = false;
            ui_set_gauge(D4_GAUGE_GALLERY_PRESSURE, a.valid_mask & D4_AIR_PRESSURE, (float)a.pressure_raw);
            ui_set_gauge(D4_GAUGE_COMPRESSOR_TEMP, a.valid_mask & D4_AIR_COMP_TEMP, a.comp_temp_c);
        }

        if (ui_ok && s_terrain_new) {
            d4_terrain_msg_t t;
            memcpy(&t, (const void *)&s_terrain_rx, sizeof(t));
            s_terrain_new = false;
            ui_set_terrain(t.valid != 0, t.raw);
        }

        if (ui_ok && s_susp_new) {
            d4_suspension_msg_t m;
            memcpy(&m, (const void *)&s_susp_rx, sizeof(m));
            s_susp_new = false;
            float h[4];
            for (int i = 0; i < 4; i++) {
                h[i] = (m.valid_mask & (1u << i)) ? m.height[i] : NAN;
            }
            ui_set_suspension(h[0], h[1], h[2], h[3]);
        }

        ble_link_evt_t be;
        while (s_ble_up && ble_link_poll(&be)) {
            handle_ble_event(&be, ui_ok, rtc_err);
        }

        health_tick(lv_port_flush_count());

        uint32_t sleep_ms = LV_LOOP_PERIOD_MS;
        if (ui_ok) {
            uint32_t next = lv_timer_handler(); // мс до ближайшего таймера/кадра
            if (next < sleep_ms) sleep_ms = next < 1 ? 1 : next;
        }

        vTaskDelay(pdMS_TO_TICKS(sleep_ms) ? pdMS_TO_TICKS(sleep_ms) : 1);
    }
}
