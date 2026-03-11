idf_component_register(
    SRCS "esp_temperature_control.c"
    INCLUDE_DIRS "include"
    #REQUIRES esp_timer esp_netif esp_wifi lwip nvs_flash esp32_wifi_manager
)
