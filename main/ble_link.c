#include "ble_link.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "store/config/ble_store_config.h"
#include "esp_random.h"
#include "photo_store.h"
#include "esp_timer.h"

#define DEVICE_NAME  "D4 Display"
#define WRITE_MAX    512
#define EVT_QUEUE_LEN 4

// UUID - черновик из ble_protocol.md; байты в little-endian (в обратном
// порядке относительно записи d4d00001-5a3b-4c1e-9f00-0d4d15b1a001).
#define D4_UUID128(n) BLE_UUID128_INIT(0x01, 0xa0, 0xb1, 0x15, 0x4d, 0x0d, 0x00, 0x9f, 0x1e, 0x4c, 0x3b, 0x5a, (n), 0x00, 0xd0, 0xd4)
static const ble_uuid128_t SVC_UUID = D4_UUID128(0x01);
static const ble_uuid128_t CFG_UUID = D4_UUID128(0x02);
static const ble_uuid128_t CMD_UUID = D4_UUID128(0x03);
static const ble_uuid128_t PHOTO_UUID = D4_UUID128(0x04);
static const ble_uuid128_t STATUS_UUID = D4_UUID128(0x05);
static void (*s_status_fn)(ble_link_status_t *out);
void ble_link_set_status_provider(void (*fn)(ble_link_status_t *out)) { s_status_fn = fn; }

static QueueHandle_t s_queue;
static d4_config_t s_current;
static portMUX_TYPE s_current_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_own_addr_type;
static bool s_up;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static volatile int64_t s_pairing_deadline_us; // 0 - окно закрыто
#define AUTO_PAIRING_WINDOW_S 300 // первые минуты после включения, если привязок нет

bool ble_link_is_up(void) { return s_up; }

bool ble_link_pairing_open(void) {
    int64_t d = s_pairing_deadline_us;
    return d != 0 && esp_timer_get_time() < d;
}

void ble_link_open_pairing(uint32_t seconds) {
    if (!s_up) return;
    s_pairing_deadline_us = esp_timer_get_time() + (int64_t)seconds * 1000000;
    printf("# ble: pairing window open for %us\n", (unsigned)seconds);
}

int ble_link_bond_count(void) {
    int n = 0;
    if (!s_up || ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC, &n) != 0) return 0;
    return n;
}

void ble_link_forget_all(void) {
    if (!s_up) return;
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
    ble_store_clear();
    s_pairing_deadline_us = 0;
    printf("# ble: all bonds erased\n");
}

void ble_store_config_init(void); // реализация в NimBLE (NVS-хранилище привязок), заголовка нет

static void advertise(void);

static void push_event(const ble_link_evt_t *e) {
    if (xQueueSend(s_queue, e, 0) != pdTRUE) {
        printf("# ble: event queue full, dropped\n");
    }
}

// Читает всё записанное значение (с учётом длинной записи) в плоский буфер.
static int read_write_payload(struct os_mbuf *om, char *buf, size_t buf_size, uint16_t *out_len) {
    uint16_t len = OS_MBUF_PKTLEN(om);
    if (len == 0 || len >= buf_size) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (ble_hs_mbuf_to_flat(om, buf, buf_size - 1, out_len) != 0) return BLE_ATT_ERR_UNLIKELY;
    buf[*out_len] = '\0';
    return 0;
}

static int cfg_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn; (void)attr; (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        char json[D4_CONFIG_JSON_MAX];
        d4_config_t cfg;
        portENTER_CRITICAL(&s_current_lock);
        cfg = s_current;
        portEXIT_CRITICAL(&s_current_lock);
        size_t n = d4_config_to_json(&cfg, json, sizeof(json));
        return os_mbuf_append(ctxt->om, json, n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        char buf[WRITE_MAX];
        uint16_t len;
        int rc = read_write_payload(ctxt->om, buf, sizeof(buf), &len);
        if (rc != 0) return rc;
        ble_link_evt_t e = {.type = BLE_LINK_EVT_CONFIG};
        if (d4_config_from_json(buf, len, &e.config) != ESP_OK) {
            printf("# ble: config rejected (bad json)\n");
            return BLE_ATT_ERR_UNLIKELY;
        }
        if (d4_config_save(&e.config) != ESP_OK) {
            printf("# ble: config save to NVS failed (applied anyway)\n");
        }
        ble_link_set_current(&e.config);
        printf("# ble: config received: %u gauges, brightness=%u\n", e.config.gauge_count, e.config.brightness);
        push_event(&e);
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static int cmd_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn; (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    char buf[WRITE_MAX];
    uint16_t len;
    int rc = read_write_payload(ctxt->om, buf, sizeof(buf), &len);
    if (rc != 0) return rc;

    cJSON *root = cJSON_ParseWithLength(buf, len);
    if (root == NULL) return BLE_ATT_ERR_UNLIKELY;
    int result = BLE_ATT_ERR_UNLIKELY;
    const cJSON *cmd = cJSON_GetObjectItem(root, "cmd");
    if (cJSON_IsString(cmd) && strcmp(cmd->valuestring, "set_time") == 0) {
        const cJSON *epoch = cJSON_GetObjectItem(root, "epoch");
        const cJSON *tz = cJSON_GetObjectItem(root, "tz_offset_min");
        // Дата до 2024-01 или после 2099 - явный мусор, RTC такое не берёт.
        if (cJSON_IsNumber(epoch) && cJSON_IsNumber(tz) && epoch->valuedouble > 1704067200.0 &&
            epoch->valuedouble < 4070908800.0 && tz->valueint >= -14 * 60 && tz->valueint <= 14 * 60) {
            ble_link_evt_t e = {.type = BLE_LINK_EVT_SET_TIME, .epoch = (int64_t)epoch->valuedouble, .tz_offset_min = tz->valueint};
            printf("# ble: set_time epoch=%lld tz=%ld\n", (long long)e.epoch, (long)e.tz_offset_min);
            push_event(&e);
            result = 0;
        }
    }
    else if (cJSON_IsString(cmd) && strcmp(cmd->valuestring, "photo_begin") == 0) {
        const cJSON *size = cJSON_GetObjectItem(root, "size");
        const cJSON *crc = cJSON_GetObjectItem(root, "crc32");
        if (cJSON_IsNumber(size) && cJSON_IsNumber(crc) && crc->valuedouble >= 0 && crc->valuedouble <= 4294967295.0 &&
            photo_store_begin((uint32_t)size->valuedouble, (uint32_t)crc->valuedouble) == ESP_OK) {
            printf("# ble: photo transfer started\n");
            result = 0;
        }
    } else if (cJSON_IsString(cmd) && strcmp(cmd->valuestring, "photo_end") == 0) {
        // Ошибка CRC/размера возвращается приложению как ошибка записи.
        esp_err_t pe = photo_store_end();
        printf("# ble: photo end: %s\n", esp_err_to_name(pe));
        if (pe == ESP_OK) {
            ble_link_evt_t e = {.type = BLE_LINK_EVT_PHOTO};
            push_event(&e);
            result = 0;
        }
    }
    cJSON_Delete(root);
    return result;
}

// Статус цепочки: {"v":1,"node":{"linked":true,"age_s":2,"vbat":13.8,"dtc":false},"phones":1}
static int status_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn; (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_UNLIKELY;
    ble_link_status_t st = {0};
    st.node_age_ms = UINT32_MAX;
    if (s_status_fn) s_status_fn(&st);
    char buf[160];
    int n = snprintf(buf, sizeof buf, "{\"v\":1,\"node\":{\"linked\":%s,\"age_s\":%ld", st.node_linked ? "true" : "false",
                     st.node_age_ms == UINT32_MAX ? -1L : (long)(st.node_age_ms / 1000));
    if (st.vbat_valid) n += snprintf(buf + n, sizeof buf - n, ",\"vbat\":%.1f", st.vbat_v);
    n += snprintf(buf + n, sizeof buf - n, ",\"dtc\":%s},\"phones\":%d}", st.dtc_present ? "true" : "false",
                  ble_link_bond_count());
    return os_mbuf_append(ctxt->om, buf, (uint16_t)n) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

// Куски фото: [смещение u32 LE][данные]. Смещения строго подряд (см. photo_store.h).
static int photo_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn; (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    uint8_t buf[WRITE_MAX];
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len <= 4 || len > sizeof(buf)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0) return BLE_ATT_ERR_UNLIKELY;
    uint32_t off = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
    if (photo_store_write(off, buf + 4, len - 4) != ESP_OK) {
        printf("# ble: photo chunk rejected (offset %lu)\n", (unsigned long)off);
        return BLE_ATT_ERR_UNLIKELY;
    }
    return 0;
}

static const struct ble_gatt_svc_def GATT_SVCS[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {.uuid = &CFG_UUID.u, .access_cb = cfg_access,
             .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_AUTHEN | BLE_GATT_CHR_F_READ_ENC |
                      BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_AUTHEN | BLE_GATT_CHR_F_WRITE_ENC},
            {.uuid = &CMD_UUID.u, .access_cb = cmd_access,
             .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_AUTHEN | BLE_GATT_CHR_F_WRITE_ENC},
            {.uuid = &STATUS_UUID.u, .access_cb = status_access,
             .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_AUTHEN | BLE_GATT_CHR_F_READ_ENC},
            {.uuid = &PHOTO_UUID.u, .access_cb = photo_access,
             .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_AUTHEN |
                      BLE_GATT_CHR_F_WRITE_ENC},
            {0},
        },
    },
    {0},
};

static int gap_event(struct ble_gap_event *event, void *arg) {
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        printf("# ble: %s (status=%d)\n", event->connect.status == 0 ? "connected" : "connect failed", event->connect.status);
        s_conn = event->connect.status == 0 ? event->connect.conn_handle : BLE_HS_CONN_HANDLE_NONE;
        if (event->connect.status != 0) advertise();
        break;
    case BLE_GAP_EVENT_DISCONNECT: {
        printf("# ble: disconnected (reason=%d)\n", event->disconnect.reason);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        ble_link_evt_t e = {.type = BLE_LINK_EVT_PAIR_DONE};
        push_event(&e);
        advertise();
        break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        // Сюда попадает только НОВОЕ сопряжение: уже привязанные телефоны
        // шифруют канал сохранённым ключом без пароля.
        if (event->passkey.params.action != BLE_SM_IOACT_DISP) {
            ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        if (!ble_link_pairing_open()) {
            printf("# ble: new pairing refused - window closed\n");
            ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        struct ble_sm_io pk = {.action = BLE_SM_IOACT_DISP, .passkey = esp_random() % 1000000};
        if (ble_sm_inject_io(event->passkey.conn_handle, &pk) == 0) {
            ble_link_evt_t e = {.type = BLE_LINK_EVT_PASSKEY, .passkey = pk.passkey};
            push_event(&e);
        }
        break;
    }
    case BLE_GAP_EVENT_ENC_CHANGE: {
        printf("# ble: encryption %s (status=%d)\n", event->enc_change.status == 0 ? "ok" : "FAILED", event->enc_change.status);
        ble_link_evt_t e = {.type = BLE_LINK_EVT_PAIR_DONE};
        push_event(&e);
        if (event->enc_change.status == 0) s_pairing_deadline_us = 0; // окно закрывается после успешного сопряжения
        break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // Телефон забыл привязку, а у нас она осталась: старую не затираем молча -
        // отказываем (вторая попытка пройдёт, только если окно сопряжения открыто).
        struct ble_gap_conn_desc d;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &d) == 0 && ble_link_pairing_open()) {
            ble_store_util_delete_peer(&d.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    default:
        break;
    }
    return 0;
}

static void advertise(void) {
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = (ble_uuid128_t *)&SVC_UUID;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) return;

    struct ble_hs_adv_fields rsp = {0};
    rsp.name = (uint8_t *)DEVICE_NAME;
    rsp.name_len = strlen(DEVICE_NAME);
    rsp.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params params = {.conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN};
    int rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) printf("# ble: adv start failed rc=%d\n", rc);
}

static void on_sync(void) {
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    printf("# ble: advertising as \"%s\"\n", DEVICE_NAME);
    advertise();
    s_up = true;
    if (ble_link_bond_count() == 0) ble_link_open_pairing(AUTO_PAIRING_WINDOW_S); // первое сопряжение без ручных действий
}

static void host_task(void *param) {
    (void)param;
    nimble_port_run(); // не возвращается до nimble_port_stop()
    nimble_port_freertos_deinit();
}

esp_err_t ble_link_init(const d4_config_t *current) {
    s_current = *current;
    s_queue = xQueueCreate(EVT_QUEUE_LEN, sizeof(ble_link_evt_t));
    if (s_queue == NULL) return ESP_ERR_NO_MEM;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) return err;

    ble_hs_cfg.sync_cb = on_sync;
    // LE Secure Connections + MITM: дисплей показывает passkey (DisplayOnly),
    // привязка сохраняется в NVS.
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(GATT_SVCS) != 0 || ble_gatts_add_svcs(GATT_SVCS) != 0) return ESP_FAIL;
    ble_svc_gap_device_name_set(DEVICE_NAME);
    ble_att_set_preferred_mtu(517);

    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

bool ble_link_poll(ble_link_evt_t *out) {
    return s_queue != NULL && xQueueReceive(s_queue, out, 0) == pdTRUE;
}

void ble_link_set_current(const d4_config_t *cfg) {
    portENTER_CRITICAL(&s_current_lock);
    s_current = *cfg;
    portEXIT_CRITICAL(&s_current_lock);
}
