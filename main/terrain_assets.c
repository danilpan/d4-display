#include "terrain_assets.h"
#include "esp_partition.h"
#include "esp_log.h"

static const unsigned char *s_data;
static bool s_tried;

const unsigned char *terrain_assets_data(void) {
    if (s_tried) {
        return s_data;
    }
    s_tried = true;
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "terrain");
    if (!p) {
        ESP_LOGW("terrain", "раздел terrain не найден - картинки режимов недоступны");
        return NULL;
    }
    const void *ptr = NULL;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &ptr, &h) != ESP_OK) {
        ESP_LOGW("terrain", "mmap раздела terrain не удался");
        return NULL;
    }
    s_data = ptr;
    return s_data;
}
