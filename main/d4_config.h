#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Настройки дисплея, задаваемые из приложения по BLE (формат - d4-app/docs/
// ble_protocol.md, характеристика Config). Хранятся в NVS, переживают
// перезагрузку.

typedef enum {
    D4_GAUGE_SUSP_HEIGHT = 0,
    D4_GAUGE_COOLANT,
    D4_GAUGE_OIL_TEMP,
    D4_GAUGE_TRANS_TEMP,
    D4_GAUGE_OIL_LEVEL,
    D4_GAUGE_COMPRESSOR_TEMP,
    D4_GAUGE_GALLERY_PRESSURE,
    D4_GAUGE_RPM,
    D4_GAUGE_SPEED,
    D4_GAUGE_MAP,
    D4_GAUGE_INTAKE_TEMP,
    D4_GAUGE_ENGINE_LOAD,
    D4_GAUGE_THROTTLE,
    D4_GAUGE_IGNITION_ANGLE,
    D4_GAUGE_EST_GEAR,
    D4_GAUGE_TERRAIN, // режимы езды (Terrain Response); в конец списка, чтобы не сдвигать id
    D4_GAUGE_PHOTO,   // страница с фото из приложения
    D4_GAUGE_COUNT,
} d4_gauge_t;

typedef enum { D4_TEMP_C, D4_TEMP_F } d4_temp_unit_t;
typedef enum { D4_PRESSURE_BAR, D4_PRESSURE_PSI, D4_PRESSURE_KPA } d4_pressure_unit_t;
typedef enum { D4_VOLUME_L, D4_VOLUME_QT } d4_volume_unit_t;

typedef struct {
    uint8_t gauge_count;            // включённые виджеты, в порядке показа
    uint8_t gauges[D4_GAUGE_COUNT]; // d4_gauge_t
    uint8_t temp_unit;              // d4_temp_unit_t
    uint8_t pressure_unit;          // d4_pressure_unit_t
    uint8_t volume_unit;            // d4_volume_unit_t
    uint8_t brightness;             // 5..100, %
} d4_config_t;

// Размер буфера, достаточный для d4_config_to_json().
#define D4_CONFIG_JSON_MAX 512

void d4_config_defaults(d4_config_t *cfg);

// Разбирает JSON из приложения. Неизвестные виджеты пропускаются, повторы
// отбрасываются, яркость ограничивается 5..100. ESP_ERR_INVALID_ARG при
// битом JSON / неверной версии / отсутствии gauges.
esp_err_t d4_config_from_json(const char *json, size_t len, d4_config_t *out);

// Сериализует в тот же формат (для чтения характеристики). Возвращает длину.
size_t d4_config_to_json(const d4_config_t *cfg, char *buf, size_t buf_size);

esp_err_t d4_config_load(d4_config_t *out); // из NVS; при отсутствии - defaults
esp_err_t d4_config_save(const d4_config_t *cfg);
