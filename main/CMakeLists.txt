idf_component_register(
    SRCS "main.c" "i2c_bus.c" "rtc_pcf85063.c" "imu_qmi8658.c" "espnow_link.c" "link_crypto.c" "lcd_co5300.c" "touch_cst9217.c" "lv_port.c" "ui.c" "clock_face.c" "suspension_view.c" "susp_topo.c" "topo_bg.c" "susp_font_50.c" "susp_font_30.c" "susp_font_17.c" "terrain_view.c" "terrain_assets.c" "photo_store.c" "photo_view.c" "attitude.c" "gauge_view.c" "gauge_icons.c" "gauge_font_92.c" "gauge_font_26.c" "gauge_font_22.c" "gauge_font_16.c" "gauge_font_14.c" "terrain_font_30.c" "clock_font_eurostile_68.c" "power_mode.c" "health.c" "d4_config.c" "ble_link.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_driver_gpio esp_timer
              esp_wifi esp_event esp_netif nvs_flash
              esp_driver_spi esp_lcd esp_lcd_co5300
              esp_lcd_touch esp_lcd_touch_cst9217
              esp_hw_support esp_partition
              lvgl bt mbedtls
)

# Картинки Terrain Response прошиваются в раздел terrain вместе с `idf.py flash`
# (генерируются tools/gen_terrain_images.py; нет файла - раздел остаётся пустым,
# экран покажет текстовый вариант).
set(TERRAIN_BIN ${CMAKE_CURRENT_SOURCE_DIR}/../assets/terrain_images.bin)
if(EXISTS ${TERRAIN_BIN})
    esptool_py_flash_to_partition(flash terrain ${TERRAIN_BIN})
else()
    message(WARNING "Нет assets/terrain_images.bin - запусти tools/gen_terrain_images.py")
endif()
