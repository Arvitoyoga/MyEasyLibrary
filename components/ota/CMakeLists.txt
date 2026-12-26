idf_component_register(
    SRCS "src/ota.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_https_ota esp_http_server app_update esp_netif
    PRIV_REQUIRES esp_http_client lwip log freertos
)
