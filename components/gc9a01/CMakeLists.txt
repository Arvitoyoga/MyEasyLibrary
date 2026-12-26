idf_component_register(
    SRCS "src/gc9a01.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_spi esp_driver_gpio esp_driver_ledc
    PRIV_REQUIRES heap log freertos
)
