#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Фото для страницы-фото: сырой RGB565 466x466 (little-endian, как буфер
// LVGL), 434 312 байт, хранится в разделе `photo`. Передаётся по BLE из
// приложения: begin -> последовательные куски -> end (проверка CRC-32).
// Фото считается действительным, только если end прошёл успешно.
#define PHOTO_SIZE (466 * 466 * 2)

// Начинает приём: помечает фото недействительным. size должен быть PHOTO_SIZE.
esp_err_t photo_store_begin(uint32_t size, uint32_t crc32);
// Кусок по смещению; смещения только подряд (offset == принято на данный момент).
esp_err_t photo_store_write(uint32_t offset, const uint8_t *data, size_t len);
// Проверяет размер и CRC-32 (zlib), при успехе помечает фото действительным.
esp_err_t photo_store_end(void);

// Указатель на данные (PHOTO_SIZE байт) или NULL, если действительного фото нет.
// Данные читаются прямо из флеша (mmap).
const uint8_t *photo_store_data(void);
