// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_gsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque clock controller; ownership and threading contracts: ../README.md. */
typedef struct app_clock *app_clock_handle_t;

/** Time source state, shown by the radio-tower indicator. */
typedef enum {
    APP_CLOCK_TIME_LIVE = 0,    /**< Recently synced from the network: orange tower. */
    APP_CLOCK_TIME_INTERNAL,    /**< Known, not live (restart, manual, stale): grey tower. */
    APP_CLOCK_TIME_SYNCING,     /**< Unknown, network configured: waves pulse. */
    APP_CLOCK_TIME_NO_NETWORK,  /**< Unknown, no Wi-Fi: grey tower with x. */
} app_clock_time_state_t;

/** One reading. `local` is meaningful only for LIVE and INTERNAL. */
typedef struct {
    app_clock_time_state_t state;
    struct tm local;            /**< Broken-down local time, tm_year since 1900. */
    bool receiving;             /**< A "sync now" is waiting for its answer. */
} app_clock_reading_t;

/** Buffer size for an IANA zone name, terminator included. */
#define APP_CLOCK_ZONE_LEN 64

/** Time zone setting as the source reports it. */
typedef struct {
    bool automatic;                     /**< Auto: use the detected zone */
    bool looking_up;                    /**< detection in progress */
    char detected[APP_CLOCK_ZONE_LEN];  /**< last detected IANA zone, "" if none */
    char chosen[APP_CLOCK_ZONE_LEN];    /**< chosen IANA zone when !automatic */
} app_clock_zone_t;

/** Time source and settings used by the clock; all callbacks run on the GSP
 * UI loop and must not block. write receives a complete local time with
 * tm_sec = 0 and returns true when the source accepted it. sync asks the
 * network for the time now (tap on the tower) and returns true when a request
 * is under way. zone_get reports the time zone setting; zone_set chooses an
 * IANA zone, or Auto for NULL, and returns true when the source accepted and
 * saved it. rotate_get reports the Auto-rotate setting; rotate_set changes it
 * and returns true when the source accepted and saved it. The clock never
 * rotates anything itself: turning the display is the source's business. */
typedef struct {
    void (*read)(void *ctx, app_clock_reading_t *out);
    bool (*write)(void *ctx, const struct tm *local);
    bool (*sync)(void *ctx);
    void (*zone_get)(void *ctx, app_clock_zone_t *out);
    bool (*zone_set)(void *ctx, const char *iana);
    bool (*rotate_get)(void *ctx);
    bool (*rotate_set)(void *ctx, bool enabled);
    void *ctx;
} app_clock_source_t;

/** Value copy for diagnostics; no pointers into private controller state. */
typedef struct {
    app_clock_time_state_t state;   /**< State shown on screen. */
    int8_t lit_seconds;             /**< Last lit ring dot, -1..59; -1 when none. */
    bool setting;                   /**< True while the set screen is open. */
    bool choosing_zone;             /**< True while the time-zone screen is open. */
    uint32_t ticks;                 /**< Refresh ticks since create. */
    uint32_t manual_sets;           /**< Times accepted from the set screen. */
    uint32_t sync_requests;         /**< Tower taps that started a sync. */
    uint32_t zone_changes;          /**< Zones accepted from the time-zone screen. */
    bool auto_rotate;               /**< Auto-rotate state the Settings switch shows. */
    uint32_t rotate_changes;        /**< Auto-rotate changes the source accepted. */
    esp_gsp_err_t last_error;       /**< Most recent setter/timer error, or ESP_GSP_OK. */
} app_clock_snapshot_t;

/** Create a clock drawing into ui and reading from *source (copied).
 * ui, out_handle and every source callback must be non-NULL; ui and
 * source->ctx must outlive the controller. Clears *out_handle on failure. */
esp_gsp_err_t app_clock_create(esp_gsp_handle_t ui, const app_clock_source_t *source,
                               app_clock_handle_t *out_handle);

/** Copy diagnostics to out_snapshot; both arguments must be non-NULL.
 * Call on the UI loop or after dispatch stops; this is not a cross-thread read. */
esp_gsp_err_t app_clock_read(app_clock_handle_t handle, app_clock_snapshot_t *out_snapshot);

/** Detach callbacks, stop timers, release the controller and clear *handle.
 * Quiesce dispatch first and keep the borrowed ui alive.
 * Returns ESP_GSP_OK or a GSP error; retains the handle if cleanup fails. */
esp_gsp_err_t app_clock_destroy(app_clock_handle_t *handle);

#ifdef __cplusplus
}
#endif
