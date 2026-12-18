idf_component_register(SRCS "app_orient.c" "orient_filter.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private"
    PRIV_REQUIRES esp-mosaico-bsp esp_timer freertos log nvs_flash)
