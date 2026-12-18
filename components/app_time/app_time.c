// SPDX-License-Identifier: Apache-2.0

#include "app_time.h"
#include "app_time_priv.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mbedtls/platform_util.h"

#define SNTP_SERVER "pool.ntp.org"
#define RECONNECT_DELAY_US (5 * 1000 * 1000)
#define US_PER_S 1000000LL
/* The internal clock restarts at 1970 after power loss; any year from 2025 on
 * means real time survived a restart (or was set since). */
#define MIN_VALID_YEAR 2025
#define TM_YEAR_BASE 1900
#define MAX_MANUAL_YEAR 2099

static const char *TAG = "app_time";

/* Single instance. The atomics are written by the SNTP callback (lwIP task),
 * app_time_set_local() (caller task) and app_time_start(), and read anywhere
 * through app_time_now(). `reconnect` and `started` belong to the startup task. */
static struct {
    _Atomic bool wifi_configured;   /* SNTP can run */
    _Atomic bool time_known;        /* system time holds real local time */
    _Atomic int64_t last_sync_us;   /* esp_timer time of the last SNTP sync; 0 = never */
    _Atomic int64_t sync_asked_us;  /* esp_timer time of a pending "sync now"; 0 = none */
    esp_timer_handle_t reconnect;   /* owned; created once in app_time_start() */
    bool started;
} s_time;

static bool system_time_is_real(void)
{
    struct tm utc;
    const time_t now = time(NULL);
    return gmtime_r(&now, &utc) && utc.tm_year + TM_YEAR_BASE >= MIN_VALID_YEAR;
}

static void on_time_sync(struct timeval *tv)
{
    (void)tv;
    int64_t now = esp_timer_get_time();
    atomic_store(&s_time.last_sync_us, now > 0 ? now : 1);
    atomic_store(&s_time.time_known, true);
    atomic_store(&s_time.sync_asked_us, 0);
    ESP_LOGI(TAG, "Time synchronized");
}

static void reconnect(void *arg)
{
    (void)arg;
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Reconnect failed to start (%s)", esp_err_to_name(err));
    }
}

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        reconnect(NULL);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        /* Known time stays on screen; the internal clock keeps running. */
        time_zone_network_down();
        ESP_LOGI(TAG, "Wi-Fi disconnected; retrying in %d s", RECONNECT_DELAY_US / 1000000);
        if (!esp_timer_is_active(s_time.reconnect)) {
            esp_timer_start_once(s_time.reconnect, RECONNECT_DELAY_US);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi connected; waiting for SNTP");
        time_zone_network_up();
    }
}

static esp_err_t ignore_invalid_state(esp_err_t err)
{
    /* Another component may already own the default netif stack/event loop. */
    return err == ESP_ERR_INVALID_STATE ? ESP_OK : err;
}

static esp_err_t start_wifi(const app_config_wifi_t *wifi)
{
    esp_err_t err = ignore_invalid_state(esp_netif_init());
    if (err == ESP_OK) {
        err = ignore_invalid_state(esp_event_loop_create_default());
    }
    if (err != ESP_OK) {
        return err;
    }
    if (!esp_netif_create_default_wifi_sta()) {
        return ESP_FAIL;
    }
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) {
        return err;
    }

    const esp_timer_create_args_t timer_args = { .callback = reconnect, .name = "wifi_retry" };
    err = esp_timer_create(&timer_args, &s_time.reconnect);
    if (err == ESP_OK) {
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, NULL);
    }
    if (err != ESP_OK) {
        return err;
    }

    wifi_config_t config = { 0 };
    /* Lengths were validated by app_config; copies stay NUL-terminated. */
    memcpy(config.sta.ssid, wifi->ssid, strnlen(wifi->ssid, sizeof(config.sta.ssid)));
    memcpy(config.sta.password, wifi->password,
           strnlen(wifi->password, sizeof(config.sta.password)));
    config.sta.threshold.authmode = wifi->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.pmf_cfg.capable = true;

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &config);
    }
    mbedtls_platform_zeroize(&config, sizeof(config));
    if (err != ESP_OK) {
        return err;
    }

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(SNTP_SERVER);
    sntp.sync_cb = on_time_sync;
    err = esp_netif_sntp_init(&sntp);
    if (err != ESP_OK) {
        return err;
    }
    return esp_wifi_start();
}

esp_err_t app_time_start(const app_config_wifi_t *wifi)
{
    if (s_time.started) {
        return ESP_ERR_INVALID_STATE;
    }
    s_time.started = true;
    const esp_err_t zone_err = time_zone_init();
    if (zone_err != ESP_OK) {
        return zone_err;
    }
    if (system_time_is_real()) {
        atomic_store(&s_time.time_known, true);
        ESP_LOGI(TAG, "Internal clock kept its time over the restart");
    }
    if (!wifi) {
        ESP_LOGI(TAG, "No Wi-Fi configured; set it up in Vibe Mode");
        return ESP_OK;
    }
    atomic_store(&s_time.wifi_configured, true);
    const esp_err_t err = start_wifi(wifi);
    if (err != ESP_OK) {
        atomic_store(&s_time.wifi_configured, false);
        ESP_LOGE(TAG, "Wi-Fi/SNTP start failed (%s)", esp_err_to_name(err));
    }
    return err;
}

app_time_state_t app_time_now(struct tm *out_local)
{
    time_zone_apply_pending();
    if (!atomic_load(&s_time.time_known)) {
        return atomic_load(&s_time.wifi_configured) ? APP_TIME_SYNCING : APP_TIME_NO_WIFI;
    }
    const time_t now = time(NULL);
    localtime_r(&now, out_local);
    const int64_t last_sync = atomic_load(&s_time.last_sync_us);
    const bool live = last_sync != 0 &&
                      esp_timer_get_time() - last_sync < APP_TIME_LIVE_WINDOW_S * US_PER_S;
    return live ? APP_TIME_LIVE : APP_TIME_INTERNAL;
}

esp_err_t app_time_set_local(const struct tm *local)
{
    if (!local || local->tm_year + TM_YEAR_BASE < MIN_VALID_YEAR ||
            local->tm_year + TM_YEAR_BASE > MAX_MANUAL_YEAR) {
        return ESP_ERR_INVALID_ARG;
    }
    time_zone_apply_pending();
    struct tm wanted = *local;
    wanted.tm_isdst = -1;               /* let the zone's rule decide daylight saving */
    const time_t when = mktime(&wanted);
    if (when == (time_t)-1) {
        return ESP_ERR_INVALID_ARG;
    }
    const struct timeval tv = { .tv_sec = when, .tv_usec = 0 };
    if (settimeofday(&tv, NULL) != 0) {
        return ESP_FAIL;
    }
    /* Manual time is never live; the next SNTP sync replaces it. */
    atomic_store(&s_time.last_sync_us, 0);
    atomic_store(&s_time.time_known, true);
    ESP_LOGI(TAG, "Time set by hand");
    return ESP_OK;
}

esp_err_t app_time_sync_now(void)
{
    if (!atomic_load(&s_time.wifi_configured)) {
        return ESP_ERR_INVALID_STATE;
    }
    const int64_t now = esp_timer_get_time();
    atomic_store(&s_time.sync_asked_us, now > 0 ? now : 1);
    /* Runs on the lwIP task; restarts the client so it asks the server now. */
    const esp_err_t err = esp_netif_sntp_start();
    if (err != ESP_OK) {
        atomic_store(&s_time.sync_asked_us, 0);
        ESP_LOGW(TAG, "Sync now failed (%s)", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Sync requested");
    return ESP_OK;
}

bool app_time_receiving(void)
{
    const int64_t asked = atomic_load(&s_time.sync_asked_us);
    return asked != 0 &&
           esp_timer_get_time() - asked < (int64_t)APP_TIME_SYNC_TIMEOUT_S * US_PER_S;
}
