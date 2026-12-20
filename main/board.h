#pragma once

// Распиновка Waveshare ESP32-S3-Touch-AMOLED-1.75.
//
// Источник: официальный репозиторий производителя,
// https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75/blob/main/HARDWARE_REFERENCE.md
// (автор репозитория пишет, что сверял распиновку со схемой). Базовая плата,
// -B (с корпусом) и -G (с GPS/LC76G) различаются только добавлением GNSS -
// распиновка ниже общая для всех трёх. Это НЕ проверено на реальной плате
// проекта - при появлении доступа к физической плате или её схеме сверить
// и зафиксировать в CLAUDE.md (см. "Распиновку... не менять самостоятельно").

// --- Общая шина I2C (RTC, IMU, тач, AXP2101, аудиокодеки, TCA9554) ---
#define BOARD_I2C_SCL_GPIO GPIO_NUM_14
#define BOARD_I2C_SDA_GPIO GPIO_NUM_15

#define BOARD_PCF85063_ADDR 0x51 // RTC
#define BOARD_QMI8658_ADDR  0x6B // IMU (адрес выбран схемой платы)
#define BOARD_TCA9554_ADDR  0x20 // I/O-экспандер (A2:A0 = 000)
#define BOARD_AXP2101_ADDR  0x34 // PMIC - пока не используется (см. main.c)

// --- Дисплей CO5300 (QSPI) и тач CST9217 - пока не используются (см. main.c) ---
#define BOARD_LCD_CS_GPIO    GPIO_NUM_12
#define BOARD_LCD_PCLK_GPIO  GPIO_NUM_38
#define BOARD_LCD_DATA0_GPIO GPIO_NUM_4
#define BOARD_LCD_DATA1_GPIO GPIO_NUM_5
#define BOARD_LCD_DATA2_GPIO GPIO_NUM_6
#define BOARD_LCD_DATA3_GPIO GPIO_NUM_7
#define BOARD_LCD_RST_GPIO   GPIO_NUM_39
#define BOARD_TOUCH_INT_GPIO GPIO_NUM_11
#define BOARD_TOUCH_RST_GPIO GPIO_NUM_40
// У AMOLED нет отдельной GPIO-подсветки - яркость регулируется командами CO5300.

// --- TCA9554: привязка прерываний/состояний к пинам экспандера ---
#define BOARD_EXIO_RTC_INT  3 // P3: прерывание PCF85063
#define BOARD_EXIO_SYS_OUT  4 // P4: состояние кнопки питания (1=нажата)
#define BOARD_EXIO_AXP_IRQ  5 // P5: прерывание AXP2101
#define BOARD_EXIO_QMI_INT1 6 // P6: прерывание QMI8658 (INT2 - отдельно, GPIO21)

// --- 8-пиновая гребёнка (header H2) - связь с OBD-узлом/подсветкой приборки ---
#define BOARD_HEADER_UART_TX_GPIO GPIO_NUM_43
#define BOARD_HEADER_UART_RX_GPIO GPIO_NUM_44
#define BOARD_HEADER_GPIO16       GPIO_NUM_16 // свободный, не используется -G
#define BOARD_HEADER_GPIO17       GPIO_NUM_17 // на -G может быть занят GNSS TX
#define BOARD_HEADER_GPIO18       GPIO_NUM_18 // на -G может быть занят GNSS RX
// Кандидат на вход от оптопары подсветки приборки (см. CLAUDE.md, "Модуль
// питания дисплея") - GPIO16, он единственный из трёх свободен даже на -G.
#define BOARD_BACKLIGHT_SENSE_GPIO BOARD_HEADER_GPIO16

// Вход от второй оптопары на сигнал зажигания (см. CLAUDE.md, "Режим стоянки
// дисплея") - ПРЕДВАРИТЕЛЬНО: GPIO17, т.к. он RTC GPIO (годится для
// esp_sleep_enable_ext1_wakeup_io из глубокого сна), но на версии -G может
// быть занят GNSS TX - сверить версию платы перед финализацией (открытый
// вопрос в CLAUDE.md). Логика: зажигание вкл. -> GPIO = 0.
#define BOARD_IGNITION_SENSE_GPIO BOARD_HEADER_GPIO17
