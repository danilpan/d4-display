// Прошивка дисплея D4 (ESP-NOW -> BLE GATT -> UI). См. CLAUDE.md в корне
// репозитория и main/board.h (распиновка со ссылкой на источник).
//
// Этот первый проход поднимает то, что можно сделать без дополнительных
// решений: общую шину I2C, RTC (PCF85063) и акселерометр IMU (QMI8658) для
// крена/тангажа - оба пункта прямо названы в CLAUDE.md ("Данные", уровень 1).
//
// Сознательно НЕ реализовано в этом проходе:
//  - Рендер на AMOLED (CO5300) и тач (CST9217): нужна точная последовательность
//    инициализации панели/LVGL из BSP вендора, тут её переносить вслепую
//    рискованно - лучше отдельным шагом со сверкой по вендорскому BSP.
//  - Приём ESP-NOW от OBD-узла и BLE GATT к приложению: форматы сообщений не
//    согласованы (см. CLAUDE.md "Открытые вопросы").
//  - AXP2101 (питание/заряд) и TCA9554 (экспандер прерываний): пока не нужны
//    для вывода крена/тангажа и времени, добавить при необходимости кнопок/IRQ.
//  - Приём времени от телефона/CAN (RTC читается, но не устанавливается -
//    пока нет источника достоверного времени).

#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "i2c_bus.h"
#include "imu_qmi8658.h"
#include "rtc_pcf85063.h"

void app_main(void) {
    printf("# D4 display v0.1 starting...\n");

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
