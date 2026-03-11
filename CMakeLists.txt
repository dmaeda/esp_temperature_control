idf_component_register(
    SRCS "esp_temperature_control.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash
)
