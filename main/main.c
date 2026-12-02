// Прошивка дисплея D4 (ESP-NOW -> BLE GATT -> UI). См. CLAUDE.md в корне
// репозитория и main/board.h (распиновка со ссылкой на источник).
//
// Этот первый проход поднимает то, что можно сделать без дополнительных
// решений: общую шину I2C, RTC (PCF85063) и акселерометр IMU (QMI8658) для
// крена/тангажа - оба пункта прямо названы в CLAUDE.md ("Данные", уровень 1).
//
// Приём телеметрии/DTC по ESP-NOW от OBD-узла реализован (espnow_link.h,
// d4_protocol.h - формат и пэйринг согласованы, см. CLAUDE.md "Формат
// сообщений ESP-NOW"). Пока нет рендера, принятые данные просто печатаются в
// консоль, как RTC/IMU.
//
// Сознательно НЕ реализовано в этом проходе:
//  - Рендер на AMOLED (CO5300) и тач (CST9217): нужна точная последовательность
//    инициализации панели/LVGL из BSP вендора, тут её переносить вслепую
//    рискованно - лучше отдельным шагом со сверкой по вендорскому BSP.
//  - BLE GATT к приложению: формат сообщений не согласован (см. CLAUDE.md
//    "Открытые вопросы").
//  - AXP2101 (питание/заряд) и TCA9554 (экспандер прерываний): пока не нужны
//    для вывода крена/тангажа и времени, добавить при необходимости кнопок/IRQ.
//  - Приём времени от телефона/CAN (RTC читается, но не устанавливается -
//    пока нет источника достоверного времени).

#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "d4_protocol.h"
#include "espnow_link.h"
#include "i2c_bus.h"
#include "imu_qmi8658.h"
#include "rtc_pcf85063.h"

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

    for (;;) {
        if (rtc_err == ESP_OK) {
            rtc_time_t t;
            if (rtc_pcf85063_get_time(&t) == ESP_OK) {
                printf("# rtc: %04d-%02d-%02d %02d:%02d:%02d%s\n",
                       t.year, t.month, t.day, t.hour, t.minute, t.second,
                       t.clock_integrity_lost ? " (integrity lost - требует установки)" : "");
            }
        }

        if (imu_err == ESP_OK) {
            float roll, pitch;
            if (imu_qmi8658_read_tilt(&roll, &pitch) == ESP_OK) {
                printf("roll=%.1f pitch=%.1f\n", roll, pitch);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
