#include "d4_config.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NVS_NAMESPACE "d4cfg"
#define NVS_KEY       "cfg"

static const char *const GAUGE_IDS[D4_GAUGE_COUNT] = {
    "susp_height", "coolant", "oil_temp", "trans_temp", "oil_level", "compressor_temp", "gallery_pressure",
    "rpm", "speed", "map", "intake_temp", "engine_load", "throttle", "ignition_angle", "est_gear", "terrain", "photo",
};
static const char *const TEMP_IDS[] = {"C", "F"};
static const char *const PRESSURE_IDS[] = {"bar", "psi", "kpa"};
static const char *const VOLUME_IDS[] = {"L", "qt"};

void d4_config_defaults(d4_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->gauge_count = D4_GAUGE_COUNT;
    for (int i = 0; i < D4_GAUGE_COUNT; i++) cfg->gauges[i] = (uint8_t)i;
    cfg->brightness = 80;
}

static int find_id(const char *const *tbl, int n, const char *s) {
    for (int i = 0; i < n; i++) {
        if (strcmp(tbl[i], s) == 0) return i;
    }
    return -1;
}

esp_err_t d4_config_from_json(const char *json, size_t len, d4_config_t *out) {
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) return ESP_ERR_INVALID_ARG;

    esp_err_t err = ESP_ERR_INVALID_ARG;
    const cJSON *v = cJSON_GetObjectItem(root, "v");
    const cJSON *gauges = cJSON_GetObjectItem(root, "gauges");
    if (!cJSON_IsNumber(v) || v->valueint != 1 || !cJSON_IsArray(gauges)) goto done;

    d4_config_t cfg;
    d4_config_defaults(&cfg);
    cfg.gauge_count = 0;
    bool seen[D4_GAUGE_COUNT] = {0};
    const cJSON *g;
    cJSON_ArrayForEach(g, gauges) {
        if (!cJSON_IsString(g)) continue;
        int id = find_id(GAUGE_IDS, D4_GAUGE_COUNT, g->valuestring);
        if (id < 0 || seen[id]) continue; // неизвестные (из новой версии приложения) и повторы пропускаем
        seen[id] = true;
        cfg.gauges[cfg.gauge_count++] = (uint8_t)id;
    }

    const cJSON *units = cJSON_GetObjectItem(root, "units");
    if (cJSON_IsObject(units)) {
        const cJSON *t = cJSON_GetObjectItem(units, "temp");
        const cJSON *p = cJSON_GetObjectItem(units, "pressure");
        const cJSON *vo = cJSON_GetObjectItem(units, "volume");
        int i;
        if (cJSON_IsString(t) && (i = find_id(TEMP_IDS, 2, t->valuestring)) >= 0) cfg.temp_unit = (uint8_t)i;
        if (cJSON_IsString(p) && (i = find_id(PRESSURE_IDS, 3, p->valuestring)) >= 0) cfg.pressure_unit = (uint8_t)i;
        if (cJSON_IsString(vo) && (i = find_id(VOLUME_IDS, 2, vo->valuestring)) >= 0) cfg.volume_unit = (uint8_t)i;
    }
    const cJSON *b = cJSON_GetObjectItem(root, "brightness");
    if (cJSON_IsNumber(b)) {
        int pct = b->valueint;
        cfg.brightness = (uint8_t)(pct < 5 ? 5 : pct > 100 ? 100 : pct);
    }
    *out = cfg;
    err = ESP_OK;
done:
    cJSON_Delete(root);
    return err;
}

size_t d4_config_to_json(const d4_config_t *cfg, char *buf, size_t buf_size) {
    size_t o = 0;
    o += snprintf(buf + o, buf_size - o, "{\"v\":1,\"gauges\":[");
    for (int i = 0; i < cfg->gauge_count && o < buf_size; i++) {
        o += snprintf(buf + o, buf_size - o, "%s\"%s\"", i ? "," : "", GAUGE_IDS[cfg->gauges[i]]);
    }
    if (o < buf_size) {
        o += snprintf(buf + o, buf_size - o, "],\"units\":{\"temp\":\"%s\",\"pressure\":\"%s\",\"volume\":\"%s\"},\"brightness\":%u}",
                      TEMP_IDS[cfg->temp_unit % 2], PRESSURE_IDS[cfg->pressure_unit % 3], VOLUME_IDS[cfg->volume_unit % 2],
                      (unsigned)cfg->brightness);
    }
    return o < buf_size ? o : buf_size - 1;
}

esp_err_t d4_config_load(d4_config_t *out) {
    d4_config_defaults(out);
    nvs_flash_init(); // идемпотентно; в режиме стоянки (без ESP-NOW) его ещё никто не вызывал
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return ESP_OK; // ещё не сохраняли
    d4_config_t tmp;
    size_t len = sizeof(tmp);
    if (nvs_get_blob(h, NVS_KEY, &tmp, &len) == ESP_OK && len == sizeof(tmp) && tmp.gauge_count <= D4_GAUGE_COUNT &&
        tmp.brightness >= 5 && tmp.brightness <= 100) {
        *out = tmp;
    }
    nvs_close(h);
    return ESP_OK;
}

esp_err_t d4_config_save(const d4_config_t *cfg) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, NVS_KEY, cfg, sizeof(*cfg));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
