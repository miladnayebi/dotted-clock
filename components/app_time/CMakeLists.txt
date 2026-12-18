idf_component_register(SRCS "app_time.c" "app_time_zone.c"
    INCLUDE_DIRS "include"
    REQUIRES app_config
    PRIV_REQUIRES app_zones esp_http_client esp-tls esp_wifi esp_netif esp_event esp_timer
                  freertos log mbedtls nvs_flash)
