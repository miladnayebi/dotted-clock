// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#include "app_clock.h"
#include "app_config.h"
#include "app_display.h"
#include "app_orient.h"
#include "app_time.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ui_bundle.h"

static const char *TAG = "dotted_clock";

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
    app_clock_handle_t clock;
} application;

/* Adapters from the device time source to the portable clock; run on the UI loop. */
static void read_device_time(void *ctx, app_clock_reading_t *out)
{
    (void)ctx;
    switch (app_time_now(&out->local)) {
    case APP_TIME_LIVE:
        out->state = APP_CLOCK_TIME_LIVE;
        break;
    case APP_TIME_INTERNAL:
        out->state = APP_CLOCK_TIME_INTERNAL;
        break;
    case APP_TIME_SYNCING:
        out->state = APP_CLOCK_TIME_SYNCING;
        break;
    default:
        out->state = APP_CLOCK_TIME_NO_NETWORK;
        break;
    }
    out->receiving = app_time_receiving();
}

static bool write_device_time(void *ctx, const struct tm *local)
{
    (void)ctx;
    const esp_err_t err = app_time_set_local(local);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Manual time rejected (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static bool sync_device_time(void *ctx)
{
    (void)ctx;
    return app_time_sync_now() == ESP_OK;
}

static void get_device_zone(void *ctx, app_clock_zone_t *out)
{
    (void)ctx;
    app_time_zone_t zone;
    app_time_zone_get(&zone);
    *out = (app_clock_zone_t) { .automatic = zone.automatic, .looking_up = zone.looking_up };
    snprintf(out->detected, sizeof(out->detected), "%s", zone.detected);
    if (!zone.automatic) {
        snprintf(out->chosen, sizeof(out->chosen), "%s", zone.iana);
    }
}

static bool set_device_zone(void *ctx, const char *iana)
{
    (void)ctx;
    const esp_err_t err = app_time_zone_set(iana);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Time zone not changed (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static bool get_auto_rotate(void *ctx)
{
    (void)ctx;
    return app_orient_auto_get();
}

static bool set_auto_rotate(void *ctx, bool enabled)
{
    (void)ctx;
    const esp_err_t err = app_orient_auto_set(enabled);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Auto-rotate not changed (%s)", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

/* Runs on the orientation task: the only caller of app_display_set_turn(). */
static esp_err_t turn_display(void *ctx, app_orient_turn_t turn)
{
    (void)ctx;
    return app_display_set_turn(application.ui, (uint16_t)turn);
}

static void start_time_source(void)
{
    /* Wi-Fi is provisioned in Vibe Mode; app_time copies what it needs. */
    app_config_wifi_t wifi;
    const esp_err_t wifi_err = app_config_load_wifi(&wifi);
    if (wifi_err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "Wi-Fi unconfigured; set it up in Vibe Mode");
    } else if (wifi_err != ESP_OK) {
        ESP_LOGW(TAG, "Shared Wi-Fi configuration unavailable (%s); check Vibe Mode settings",
                 esp_err_to_name(wifi_err));
    }
    /* A failure leaves the clock showing "No Wi-Fi"; the app keeps running. */
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_time_start(wifi_err == ESP_OK ? &wifi : NULL));
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));
}

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    /* Recovery must remain reachable even when the UI bundle cannot be loaded. */
    iris_ota_support_start();
    start_time_source();

    esp_gsp_config_t config;
    const esp_err_t err = ui_bundle_open(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GSP UI unavailable (0x%x); Recovery RPC remains active", err);
        return;
    }
    esp_gsp_esp_lcd_config_t display;
    const esp_err_t display_err = app_display_init(&display);
    if (display_err != ESP_OK) {
        ESP_LOGE(TAG, "Display unavailable (0x%x); Recovery RPC remains active", display_err);
        return;
    }
    ESP_ERROR_CHECK(iris_screen_mirror_init());
    ESP_ERROR_CHECK(esp_gsp_esp_lcd_start(&config, &display, &application.ui));
    ESP_ERROR_CHECK(iris_screen_mirror_attach(application.ui));
    /* Without the orientation task the clock simply stays upright. */
    const app_orient_config_t orient = { .apply = turn_display };
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_orient_start(&orient));
    const app_clock_source_t source = {
        .read = read_device_time, .write = write_device_time, .sync = sync_device_time,
        .zone_get = get_device_zone, .zone_set = set_device_zone,
        .rotate_get = get_auto_rotate, .rotate_set = set_auto_rotate,
    };
    ESP_ERROR_CHECK(app_clock_create(application.ui, &source, &application.clock));
    /* GSP retains the timer context. Device UI/clock live until reboot;
     * teardown requires quiescing GSP before app_clock_destroy(), then closing UI. */
    ESP_LOGI(TAG, "Dotted clock ready");
}
