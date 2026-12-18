// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <time.h>
#include "app_config.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Where the current time comes from, as last observed. */
typedef enum {
    APP_TIME_LIVE = 0,      /**< Network sync within APP_TIME_LIVE_WINDOW_S. */
    APP_TIME_INTERNAL,      /**< Known from the internal clock: kept over a restart,
                                 set by hand, or the last sync is older than the window. */
    APP_TIME_SYNCING,       /**< Unknown; Wi-Fi configured, waiting for the first sync. */
    APP_TIME_NO_WIFI,       /**< Unknown and no usable Wi-Fi credentials. */
} app_time_state_t;

/** A sync this recent counts as live: 2 hours, two missed hourly resyncs. */
#define APP_TIME_LIVE_WINDOW_S (2 * 60 * 60)

/** How long a "sync now" request counts as receiving before giving up. */
#define APP_TIME_SYNC_TIMEOUT_S 30

/** Buffer size for an IANA zone name, terminator included. */
#define APP_TIME_ZONE_LEN 64

/** Time zone setting as last published. */
typedef struct {
    bool automatic;                 /**< Auto: zone found by the internet lookup */
    bool looking_up;                /**< a lookup is in progress */
    char iana[APP_TIME_ZONE_LEN];   /**< zone in use, "" = none known yet (UTC) */
    char detected[APP_TIME_ZONE_LEN]; /**< last zone the lookup found, "" = none */
} app_time_zone_t;

/** Apply the saved time zone (Auto until one is chosen), keep internal time that survived a restart and,
 * when wifi is non-NULL, join that network and start SNTP. Call once after
 * nvs_flash_init(). Credentials are copied; the caller still clears *wifi.
 * Returns ESP_OK or the first Wi-Fi/netif error (then no sync is attempted). */
esp_err_t app_time_start(const app_config_wifi_t *wifi);

/** Report the state and, when the time is known (LIVE or INTERNAL), the local
 * time in *out_local. Safe from any task; never blocks. out_local non-NULL. */
app_time_state_t app_time_now(struct tm *out_local);

/** Set the clock by hand from a local Berlin time (tm_isdst ignored). The
 * state becomes INTERNAL until the next network sync replaces it.
 * Returns ESP_ERR_INVALID_ARG for a NULL or out-of-range time. */
esp_err_t app_time_set_local(const struct tm *local);

/** Ask the time server now (tap on the tower). Thread-safe.
 * ESP_ERR_INVALID_STATE without Wi-Fi; otherwise the next answer replaces the
 * current time and makes it live. */
esp_err_t app_time_sync_now(void);

/** True from app_time_sync_now() until the answer arrives or
 * APP_TIME_SYNC_TIMEOUT_S passes. Thread-safe. */
bool app_time_receiving(void);

/** Copy the time zone setting. Thread-safe; zeroed Auto before start. */
void app_time_zone_get(app_time_zone_t *out);

/** Choose a zone by IANA name, or NULL for Auto (looks it up again at once
 * when online). Saved in NVS first; nothing changes if saving fails.
 * ESP_ERR_INVALID_ARG for an unknown name. Thread-safe; the clock applies the
 * new zone at its next app_time_now(). */
esp_err_t app_time_zone_set(const char *iana);

#ifdef __cplusplus
}
#endif
