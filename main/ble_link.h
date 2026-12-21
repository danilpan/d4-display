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
    BLE_LINK_EVT_PASSKEY,   // показать на экране код сопряжения (passkey)
    BLE_LINK_EVT_PAIR_DONE, // сопряжение закончилось (успех/отказ/разрыв) - убрать код с экрана
    BLE_LINK_EVT_PHOTO,     // новое фото принято и проверено - перерисовать страницу-фото
} ble_link_evt_type_t;

typedef struct {
    ble_link_evt_type_t type;
    d4_config_t config;     // BLE_LINK_EVT_CONFIG
    int64_t epoch;          // BLE_LINK_EVT_SET_TIME: unix-время, сек (UTC)
    int32_t tz_offset_min;  // BLE_LINK_EVT_SET_TIME: смещение местного времени от UTC
    uint32_t passkey;       // BLE_LINK_EVT_PASSKEY: 6 цифр
} ble_link_evt_t;

// current - актуальная конфигурация (отдаётся при чтении характеристики).
esp_err_t ble_link_init(const d4_config_t *current);

// Забирает одно событие, если есть. true - событие записано в *out.
bool ble_link_poll(ble_link_evt_t *out);

// Обновляет конфигурацию, которую видит читающее приложение.
void ble_link_set_current(const d4_config_t *cfg);

// --- Привязка (см. CLAUDE.md "BLE на дисплее") ---
// Характеристики требуют шифрования и аутентификации (LE Secure Connections,
// passkey показывается на экране дисплея). Уже привязанные телефоны
// подключаются без пароля; новые принимаются только пока открыто окно
// сопряжения: автоматически первые минуты после включения, если привязок ещё
// нет, иначе - из экрана настроек дисплея.
bool ble_link_is_up(void);
void ble_link_open_pairing(uint32_t seconds);
bool ble_link_pairing_open(void);      // окно открыто сейчас
int ble_link_bond_count(void);         // сколько телефонов привязано
void ble_link_forget_all(void);        // стереть все привязки и разорвать соединение

// --- Состояние цепочки для приложения (характеристика Status, только чтение) ---
// Главный модуль заполняет структуру по запросу (из таска BLE - только чтение
// потокобезопасных данных).
typedef struct {
    bool node_linked;     // OBD-узел на связи (подлинные кадры недавно)
    uint32_t node_age_ms; // с последнего подлинного кадра узла
    bool vbat_valid;
    float vbat_v;         // напряжение АКБ по телеметрии узла
    bool dtc_present;     // у узла есть ошибки (флаг телеметрии)
} ble_link_status_t;
void ble_link_set_status_provider(void (*fn)(ble_link_status_t *out));
