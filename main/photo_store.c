#include "photo_store.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <string.h>

#define NVS_NS  "d4photo"
#define NVS_KEY "valid" // CRC-32 действительного фото; нет ключа - фото нет
#define SECTOR  4096u

static const esp_partition_t *s_part;
static const uint8_t *s_map;
static uint32_t s_expect_size, s_expect_crc, s_received;

static const esp_partition_t *part(void) {
    if (!s_part) s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x41, "photo");
    return s_part;
}

static void set_valid(bool valid, uint32_t crc) {
    nvs_flash_init();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (valid) nvs_set_u32(h, NVS_KEY, crc);
    else nvs_erase_key(h, NVS_KEY);
    nvs_commit(h);
    nvs_close(h);
}

static bool is_valid(void) {
    nvs_flash_init();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;
    uint32_t crc;
    bool ok = nvs_get_u32(h, NVS_KEY, &crc) == ESP_OK;
    nvs_close(h);
    return ok;
}

static const uint8_t *map_all(void) {
    if (s_map) return s_map;
    const esp_partition_t *p = part();
    if (!p) return NULL;
    const void *ptr = NULL;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &h) != ESP_OK) return NULL;
    s_map = ptr;
    return s_map;
}

esp_err_t photo_store_begin(uint32_t size, uint32_t crc32) {
    if (!part() || size != PHOTO_SIZE) return ESP_ERR_INVALID_ARG;
    set_valid(false, 0);
    s_expect_size = size;
    s_expect_crc = crc32;
    s_received = 0;
    return ESP_OK;
}

esp_err_t photo_store_write(uint32_t offset, const uint8_t *data, size_t len) {
    if (!part() || s_expect_size == 0 || offset != s_received || offset + len > s_expect_size) {
        return ESP_ERR_INVALID_STATE;
    }
    // Сектор стирается прямо перед первой записью в него - так подвисания экрана
    // (стирание блокирует кэш флеша) короткие и распределены по передаче.
    uint32_t first = offset / SECTOR, last = (offset + len - 1) / SECTOR;
    for (uint32_t sec = first; sec <= last; sec++) {
        if (sec * SECTOR >= offset) { // сектор начинается в этом куске - его ещё не стирали
            esp_err_t e = esp_partition_erase_range(part(), sec * SECTOR, SECTOR);
            if (e != ESP_OK) return e;
        }
    }
    esp_err_t e = esp_partition_write(part(), offset, data, len);
    if (e == ESP_OK) s_received += len;
    return e;
}

esp_err_t photo_store_end(void) {
    if (!part() || s_expect_size == 0 || s_received != s_expect_size) return ESP_ERR_INVALID_STATE;
    const uint8_t *m = map_all();
    if (!m) return ESP_FAIL;
    uint32_t crc = esp_rom_crc32_le(0, m, s_expect_size);
    s_expect_size = 0;
    if (crc != s_expect_crc) return ESP_ERR_INVALID_CRC;
    set_valid(true, crc);
    return ESP_OK;
}

const uint8_t *photo_store_data(void) {
    return is_valid() ? map_all() : NULL;
}
