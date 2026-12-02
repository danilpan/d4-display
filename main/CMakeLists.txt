idf_component_register(
    SRCS "main.c" "i2c_bus.c" "rtc_pcf85063.c" "imu_qmi8658.c" "espnow_link.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_driver_gpio esp_timer
              esp_wifi esp_event esp_netif nvs_flash
)
