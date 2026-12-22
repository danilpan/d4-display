#include "power_mode.h"
#include "board.h"
#include "imu_qmi8658.h"
#include "rtc_pcf85063.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_lcd_co5300.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

// Часы на минимальной яркости после пробуждения движением - середина
// диапазона 30-60с из CLAUDE.md. TODO: подобрать на столе вместе с реальным
// током (см. CLAUDE.md "Открытые вопросы").
#define PREVIEW_DURATION_MS 45000

// Период пробуждения по таймеру для проверки IMU на движение. Это временная
// замена честному прерыванию: CLAUDE.md отдельно фиксирует, что INT-пин
// QMI8658 пока не подтверждён на RTC GPIO ("Куда заведён INT датчика
// QMI8658" - открытый вопрос), а без этого разбудить ESP32 из глубокого сна
// по касанию прерывания нельзя. Пока сверяемся с датчиком по таймеру - дороже
// по току, чем честный wake-on-motion, но работает уже сейчас без доработки
// железа (ровно "запасной вариант" из CLAUDE.md). TODO: заменить на
// ext1-пробуждение по INT, когда появится ответ на открытый вопрос, и
// подобрать период по месту реального тока.
#define MOTION_CHECK_INTERVAL_US ((uint64_t)60 * 1000 * 1000)

// Порог срабатывания детектора движения - изменение крена/тангажа
// относительно наклона на момент засыпания. TODO: подобрать на столе (цель -
// ловить "дверь открыли"/"сели в машину", не ловить вибрацию от ветра).
#define MOTION_TILT_THRESHOLD_DEG 4.0f

#define DEFAULT_PARK_PROTECT_HOURS 72

#define MIN_BRIGHTNESS_PERCENT    10  // TODO: минимально читаемая на AMOLED, подобрать на столе
#define NIGHT_BRIGHTNESS_PERCENT  30  // TODO: подобрать на столе вместе с порогом оптопары подсветки

#define NVS_NAMESPACE      "power_mode"
#define NVS_KEY_PARK_EPOCH "park_epoch"
#define NVS_KEY_PROTECT_H  "protect_h"

// Переживают esp_deep_sleep_start() (RTC-память питается всё время, пока
// держится 12В на модуле питания дисплея - см. CLAUDE.md "Модуль питания
// дисплея"), но не переживают полную потерю питания/сброс - в этом случае
// просто проигрываем один лишний цикл "принять за точку отсчёта текущий
// наклон" при следующей проверке движения, не критично.
static RTC_DATA_ATTR bool s_baseline_valid = false;
static RTC_DATA_ATTR float s_baseline_roll_deg;
static RTC_DATA_ATTR float s_baseline_pitch_deg;

// Живёт только в пределах одного пробуждения (не нужен через сон - PREVIEW
// либо завершается продвижением в FULL, либо сам уходит спать).
static TickType_t s_preview_deadline;

static bool s_nvs_ready;

static void ensure_nvs(void) {
    if (s_nvs_ready) {
        return;
    }
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    s_nvs_ready = (err == ESP_OK);
    if (!s_nvs_ready) {
        printf("# power: nvs init failed (%s) - park-protect timer disabled\n", esp_err_to_name(err));
    }
}

void power_mode_gpio_init(void) {
    rtc_gpio_init(BOARD_IGNITION_SENSE_GPIO);
    rtc_gpio_set_direction(BOARD_IGNITION_SENSE_GPIO, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis(BOARD_IGNITION_SENSE_GPIO);
    rtc_gpio_pullup_en(BOARD_IGNITION_SENSE_GPIO);

    gpio_config_t backlight_cfg = {
        .pin_bit_mask = 1ULL << BOARD_BACKLIGHT_SENSE_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&backlight_cfg);
}

// 1 = режим стоянки отключён: зажигание считается включённым всегда, дисплей
// никогда не уходит в глубокий сон (отладка на столе, перемычка не нужна).
// Для боевой прошивки поставить 0 (или -DD4_PARKING_DISABLED=0).
#ifndef D4_PARKING_DISABLED
#define D4_PARKING_DISABLED 1
#endif

bool power_mode_ignition_on(void) {
#if D4_PARKING_DISABLED
    return true;
#endif
    return rtc_gpio_get_level(BOARD_IGNITION_SENSE_GPIO) == 0;
}

static bool backlight_on(void) {
    return gpio_get_level(BOARD_BACKLIGHT_SENSE_GPIO) == 0;
}

uint32_t power_mode_get_park_protect_hours(void) {
    ensure_nvs();
    uint32_t hours = DEFAULT_PARK_PROTECT_HOURS;
    if (!s_nvs_ready) {
        return hours;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, NVS_KEY_PROTECT_H, &hours);
        nvs_close(h);
    }
    return hours;
}

esp_err_t power_mode_set_park_protect_hours(uint32_t hours) {
    ensure_nvs();
    if (!s_nvs_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u32(h, NVS_KEY_PROTECT_H, hours);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

// RTC-чип (PCF85063) тикает сам по себе на собственном питании независимо
// от того, устанавливали мы в него время телефона/CAN или нет (см. CLAUDE.md
// - установка времени пока не реализована, "нет источника достоверного
// времени"). Для длительности стоянки абсолютное время не нужно - только
// то, что это одни и те же непрерывно идущие часы на обоих концах измерения,
// поэтому неоткалиброванный RTC годится.
static bool rtc_epoch_now(time_t *out) {
    rtc_time_t t;
    if (rtc_pcf85063_get_time(&t) != ESP_OK) {
        return false;
    }
    struct tm tm = {0};
    tm.tm_year = t.year - 1900;
    tm.tm_mon = t.month - 1;
    tm.tm_mday = t.day;
    tm.tm_hour = t.hour;
    tm.tm_min = t.minute;
    tm.tm_sec = t.second;
    time_t epoch = mktime(&tm);
    if (epoch == (time_t)-1) {
        return false;
    }
    *out = epoch;
    return true;
}

static void record_park_start(void) {
    ensure_nvs();
    time_t now;
    if (!s_nvs_ready || !rtc_epoch_now(&now)) {
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    nvs_set_u64(h, NVS_KEY_PARK_EPOCH, (uint64_t)now);
    nvs_commit(h);
    nvs_close(h);
}

// true, если стоянка длится дольше порога защиты АКБ - в этом случае
// пробуждение от движения не взводится (см. enter_deep_sleep()). "Нет
// записанной точки отсчёта" (первый запуск, NVS недоступна, RTC недоступен)
// трактуется как "защита ещё не нужна" - безопасный дефолт в сторону "ещё
// работает", а не в сторону "перестало реагировать на движение без видимой
// причины".
static bool park_protect_active(void) {
    ensure_nvs();
    if (!s_nvs_ready) {
        return false;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint64_t park_epoch = 0;
    esp_err_t err = nvs_get_u64(h, NVS_KEY_PARK_EPOCH, &park_epoch);
    nvs_close(h);
    if (err != ESP_OK) {
        return false;
    }

    time_t now;
    if (!rtc_epoch_now(&now)) {
        return false;
    }

    double elapsed_h = ((double)now - (double)park_epoch) / 3600.0;
    return elapsed_h > (double)power_mode_get_park_protect_hours();
}

// Готовит периферию к глубокому сну и уходит в esp_deep_sleep_start() - не
// возвращается. mark_new_parking_event=true только на настоящем переходе
// "зажигание было включено -> выключили" (см. power_mode_loop_step) - все
// остальные случаи (периодическая проверка без движения, конец окна
// PREVIEW, холодный старт/дребезг с уже выключенным зажиганием) не должны
// переписывать точку отсчёта стоянки, иначе защита АКБ никогда не
// сработает.
static void enter_deep_sleep(esp_lcd_panel_handle_t panel, bool mark_new_parking_event) {
    if (panel != NULL) {
        esp_lcd_panel_disp_sleep(panel, true);
    }

    if (mark_new_parking_event) {
        record_park_start();
    }

    esp_sleep_enable_ext1_wakeup_io(1ULL << BOARD_IGNITION_SENSE_GPIO, ESP_EXT1_WAKEUP_ANY_LOW);

    bool protect = park_protect_active();
    if (protect) {
        printf("# power: park-protect active (>%u h) - motion wake disabled, ignition-only\n",
               (unsigned)power_mode_get_park_protect_hours());
    } else {
        esp_sleep_enable_timer_wakeup(MOTION_CHECK_INTERVAL_US);
    }

    printf("# power: entering deep sleep (%s)\n", protect ? "ignition-only" : "ignition+motion-timer");
    esp_deep_sleep_start();
}

// true, если акселерометр показывает заметное изменение наклона относительно
// точки отсчёта (наклон на момент предыдущего засыпания) - грубый детектор
// "дверь открыли"/"сели в машину", см. комментарий у MOTION_CHECK_INTERVAL_US
// про то, почему не честное прерывание. Сама обновляет точку отсчёта на
// текущий наклон при первом вызове после сброса s_baseline_valid.
static bool motion_detected(void) {
    float roll, pitch;
    if (imu_qmi8658_read_tilt(&roll, &pitch) != ESP_OK) {
        return false;
    }
    if (!s_baseline_valid) {
        s_baseline_roll_deg = roll;
        s_baseline_pitch_deg = pitch;
        s_baseline_valid = true;
        return false;
    }
    bool moved = fabsf(roll - s_baseline_roll_deg) > MOTION_TILT_THRESHOLD_DEG ||
                 fabsf(pitch - s_baseline_pitch_deg) > MOTION_TILT_THRESHOLD_DEG;
    if (moved) {
        // Новая точка отсчёта - иначе машина, которую качнули один раз,
        // будет считаться "в движении" всегда дальше.
        s_baseline_roll_deg = roll;
        s_baseline_pitch_deg = pitch;
    }
    return moved;
}

power_mode_t power_mode_decide_boot(void) {
    uint32_t causes = esp_sleep_get_wakeup_causes();
    bool ignition_on = power_mode_ignition_on();

    if (ignition_on) {
        printf("# power: boot -> FULL (ignition on, wake causes=0x%x)\n", (unsigned)causes);
        return POWER_MODE_FULL;
    }

    if (causes & (1u << ESP_SLEEP_WAKEUP_TIMER)) {
        if (!motion_detected()) {
            printf("# power: motion-check - no motion, back to sleep\n");
            enter_deep_sleep(NULL, false); // не возвращается
        }
        printf("# power: motion-check - motion detected -> PREVIEW\n");
        s_preview_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(PREVIEW_DURATION_MS);
        return POWER_MODE_PREVIEW;
    }

    // Зажигание выключено и это не периодическая проверка движения - либо
    // холодный старт с выключенным зажиганием (прошивку/модуль подключили на
    // стоящей машине), либо ext1 сработал, но зажигание уже снова выключено
    // (дребезг/короткий импульс на add-a-fuse). В обоих случаях показывать
    // нечего - сразу готовимся спать и ждать зажигание/следующую проверку
    // движения, не трогая точку отсчёта стоянки (см. enter_deep_sleep()).
    printf("# power: boot -> ignition off (causes=0x%x), nothing to show, sleeping\n", (unsigned)causes);
    enter_deep_sleep(NULL, false); // не возвращается
    return POWER_MODE_FULL;        // недостижимо
}

void power_mode_apply_preview_brightness(esp_lcd_panel_handle_t panel) {
    if (panel != NULL) {
        esp_lcd_panel_co5300_set_brightness(panel, MIN_BRIGHTNESS_PERCENT);
    }
}

// Яркость, выбранная в приложении (дневная). Ночью (подсветка приборки
// включена) - 30% от неё, но не ниже минимума.
static volatile uint8_t s_user_brightness = 100;

void power_mode_set_user_brightness(uint8_t percent) {
    s_user_brightness = percent < 5 ? 5 : percent > 100 ? 100 : percent;
}

static void apply_backlight_policy(esp_lcd_panel_handle_t panel) {
    if (panel == NULL) {
        return;
    }
    uint8_t day = s_user_brightness;
    uint8_t night = (uint8_t)(day * NIGHT_BRIGHTNESS_PERCENT / 100);
    if (night < MIN_BRIGHTNESS_PERCENT) night = MIN_BRIGHTNESS_PERCENT;
    uint8_t percent = backlight_on() ? night : day;
    // Только при изменении: цикл зовёт это ~100 раз/с, а каждый вызов - команда по QSPI + строка лога
    static uint8_t s_applied = 0;
    if (percent == s_applied) {
        return;
    }
    s_applied = percent;
    esp_lcd_panel_co5300_set_brightness(panel, percent);
}

power_mode_step_t power_mode_loop_step(power_mode_t *mode, esp_lcd_panel_handle_t panel) {
    bool ignition_on = power_mode_ignition_on();

    if (*mode == POWER_MODE_FULL) {
        if (!ignition_on) {
            printf("# power: ignition off -> parking, entering deep sleep\n");
            enter_deep_sleep(panel, true); // не возвращается
        }
        apply_backlight_policy(panel);
        return POWER_MODE_STEP_NONE;
    }

    // POWER_MODE_PREVIEW
    if (ignition_on) {
        printf("# power: ignition on during preview -> promoting to FULL\n");
        *mode = POWER_MODE_FULL;
        return POWER_MODE_STEP_PROMOTE_TO_FULL;
    }
    if ((int32_t)(xTaskGetTickCount() - s_preview_deadline) >= 0) {
        printf("# power: preview window over, back to sleep\n");
        enter_deep_sleep(panel, false); // не возвращается
    }
    return POWER_MODE_STEP_NONE;
}
