#pragma once

#include <stdint.h>
#include "d4_config.h"
#include "esp_err.h"

// BLE GATT-сервер дисплея (peripheral, NimBLE): настройка из приложения.
// Спецификация - d4-app/docs/ble_protocol.md. Работает только в полном режиме
// (зажигание вкл.); в режиме стоянки радио выключено.
//
// Коллбэки NimBLE работают в своём таске - ничего не применяют сами, а кладут
// событие в очередь; главный цикл забирает их через ble_link_poll() (LVGL и
// I2C трогать из таска BLE нельзя).

typedef enum {
    BLE_LINK_EVT_CONFIG, // применить новую конфигурацию (уже сохранена в NVS)
    BLE_LINK_EVT_SET_TIME,
} ble_link_evt_type_t;

typedef struct {
    ble_link_evt_type_t type;
    d4_config_t config;     // BLE_LINK_EVT_CONFIG
    int64_t epoch;          // BLE_LINK_EVT_SET_TIME: unix-время, сек (UTC)
    int32_t tz_offset_min;  // BLE_LINK_EVT_SET_TIME: смещение местного времени от UTC
} ble_link_evt_t;

// current - актуальная конфигурация (отдаётся при чтении характеристики).
esp_err_t ble_link_init(const d4_config_t *current);

// Забирает одно событие, если есть. true - событие записано в *out.
bool ble_link_poll(ble_link_evt_t *out);

// Обновляет конфигурацию, которую видит читающее приложение.
void ble_link_set_current(const d4_config_t *cfg);
