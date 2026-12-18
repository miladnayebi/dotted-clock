// SPDX-License-Identifier: Apache-2.0
/* Desktop time source for the GSP simulator.
 *
 * Environment variables let simulator runs cover every clock state:
 *   DOTTED_CLOCK_SIM_STATE  "live" (default), "internal", "syncing" or "no_wifi"
 *   DOTTED_CLOCK_SIM_START  start time as "YYYY-MM-DD HH:MM:SS" in the zone shown;
 *                        the clock then advances in real time from there.
 *   DOTTED_CLOCK_SIM_ZONE   chosen IANA zone; unset or "auto" means Auto
 *   DOTTED_CLOCK_SIM_DETECTED  zone the pretend lookup finds (default Europe/Berlin,
 *                        "none" = lookup fails). It answers after SIM_LOOKUP_DELAY_S.
 *   DOTTED_CLOCK_SIM_ROTATE  "off" starts with Auto-rotate off (default on). The
 *                        desktop has no motion sensor, so the switch only
 *                        changes the setting; nothing turns.
 * Without DOTTED_CLOCK_SIM_START the computer's clock is shown in that zone.
 * Setting the time on the set screen behaves like the device: the shown time
 * jumps to the entered value and the state becomes "internal". Tapping the
 * tower pretends the time server answers after SIM_SYNC_DELAY_S with the
 * computer's real clock, unless the state is "no_wifi". */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_clock.h"
#include "app_zones.h"
#include "gsp_sim_bridge.h"

#define SIM_SYNC_DELAY_S 3
#define SIM_LOOKUP_DELAY_S 2
#define SIM_DEFAULT_DETECTED "Europe/Berlin"

/* The bridge ABI has no caller context. Keep only owned state here. */
static struct {
    app_clock_handle_t controller;
    app_clock_time_state_t state;
    time_t offset;              /* added to the real clock */
    time_t answer_at;           /* pending simulated sync answer; 0 = none */
    app_clock_zone_t zone;
    char lookup_result[APP_CLOCK_ZONE_LEN];   /* "" = the pretend lookup fails */
    time_t lookup_at;           /* pending pretend lookup answer; 0 = none */
    bool auto_rotate;
} backend;

/* Like the device, TZ only changes on the UI loop (inside read_time). */
static void apply_zone(void)
{
    const char *iana = backend.zone.automatic ? backend.zone.detected : backend.zone.chosen;
    const app_zones_rule_t *rule = app_zones_find(iana);
    setenv("TZ", rule ? rule->posix : "UTC0", 1);
    tzset();
}

static void start_lookup(void)
{
    backend.zone.looking_up = true;
    backend.lookup_at = time(NULL) + SIM_LOOKUP_DELAY_S;
}

static void zone_get(void *ctx, app_clock_zone_t *out)
{
    (void)ctx;
    *out = backend.zone;
}

static bool zone_set(void *ctx, const char *iana)
{
    (void)ctx;
    if (iana && (strlen(iana) >= sizeof(backend.zone.chosen) || !app_zones_find(iana))) {
        return false;
    }
    /* Keep the shown wall-clock time continuous like the device: the offset
     * shifts real time, so it stays as is and only the zone changes. */
    backend.zone.automatic = iana == NULL;
    snprintf(backend.zone.chosen, sizeof(backend.zone.chosen), "%s", iana ? iana : "");
    if (backend.zone.automatic && backend.state != APP_CLOCK_TIME_NO_NETWORK) {
        start_lookup();
    }
    apply_zone();
    fprintf(stderr, "clock_backend: zone set to %s\n", iana ? iana : "Auto");
    return true;
}

static bool rotate_get(void *ctx)
{
    (void)ctx;
    return backend.auto_rotate;
}

static bool rotate_set(void *ctx, bool enabled)
{
    (void)ctx;
    backend.auto_rotate = enabled;
    fprintf(stderr, "clock_backend: auto-rotate %s\n", enabled ? "on" : "off");
    return true;
}

static void read_time(void *ctx, app_clock_reading_t *out)
{
    (void)ctx;
    if (backend.lookup_at && time(NULL) >= backend.lookup_at) {
        backend.lookup_at = 0;
        backend.zone.looking_up = false;
        if (backend.lookup_result[0]) {
            snprintf(backend.zone.detected, sizeof(backend.zone.detected), "%s",
                     backend.lookup_result);
            fprintf(stderr, "clock_backend: zone detected %s\n", backend.zone.detected);
        } else {
            fprintf(stderr, "clock_backend: zone lookup failed\n");
        }
        apply_zone();
    }
    if (backend.answer_at && time(NULL) >= backend.answer_at) {
        backend.answer_at = 0;
        backend.offset = 0;
        backend.state = APP_CLOCK_TIME_LIVE;
        fprintf(stderr, "clock_backend: simulated time server answered\n");
    }
    out->receiving = backend.answer_at != 0;
    out->state = backend.state;
    if (out->state == APP_CLOCK_TIME_LIVE || out->state == APP_CLOCK_TIME_INTERNAL) {
        const time_t now = time(NULL) + backend.offset;
        localtime_r(&now, &out->local);
    }
}

static bool write_time(void *ctx, const struct tm *local)
{
    (void)ctx;
    struct tm wanted = *local;
    wanted.tm_isdst = -1;
    const time_t when = mktime(&wanted);
    if (when == (time_t)-1) {
        return false;
    }
    backend.offset = when - time(NULL);
    backend.state = APP_CLOCK_TIME_INTERNAL;
    fprintf(stderr, "clock_backend: time set by hand to %04d-%02d-%02d %02d:%02d\n",
            local->tm_year + 1900, local->tm_mon + 1, local->tm_mday,
            local->tm_hour, local->tm_min);
    return true;
}

static bool sync_time(void *ctx)
{
    (void)ctx;
    if (backend.state == APP_CLOCK_TIME_NO_NETWORK) {
        return false;
    }
    backend.answer_at = time(NULL) + SIM_SYNC_DELAY_S;
    fprintf(stderr, "clock_backend: sync requested\n");
    return true;
}

static void configure_from_environment(void)
{
    static const struct {
        const char *name;
        app_clock_time_state_t state;
    } STATES[] = {
        { "live", APP_CLOCK_TIME_LIVE }, { "internal", APP_CLOCK_TIME_INTERNAL },
        { "syncing", APP_CLOCK_TIME_SYNCING }, { "no_wifi", APP_CLOCK_TIME_NO_NETWORK },
    };
    backend.state = APP_CLOCK_TIME_LIVE;
    const char *state = getenv("DOTTED_CLOCK_SIM_STATE");
    for (size_t i = 0; state && i < sizeof(STATES) / sizeof(STATES[0]); ++i) {
        if (strcmp(state, STATES[i].name) == 0) {
            backend.state = STATES[i].state;
        }
    }

    const char *rotate = getenv("DOTTED_CLOCK_SIM_ROTATE");
    backend.auto_rotate = !(rotate && strcmp(rotate, "off") == 0);

    backend.zone.automatic = true;
    const char *chosen = getenv("DOTTED_CLOCK_SIM_ZONE");
    if (chosen && strcmp(chosen, "auto") != 0) {
        if (app_zones_find(chosen) && strlen(chosen) < sizeof(backend.zone.chosen)) {
            backend.zone.automatic = false;
            snprintf(backend.zone.chosen, sizeof(backend.zone.chosen), "%s", chosen);
        } else {
            fprintf(stderr, "clock_backend: ignoring DOTTED_CLOCK_SIM_ZONE=%s\n", chosen);
        }
    }
    const char *detected = getenv("DOTTED_CLOCK_SIM_DETECTED");
    if (!detected) {
        detected = SIM_DEFAULT_DETECTED;
    }
    if (app_zones_find(detected) && strlen(detected) < sizeof(backend.lookup_result)) {
        snprintf(backend.lookup_result, sizeof(backend.lookup_result), "%s", detected);
        /* Like the device after a restart: the last detected zone is known. */
        snprintf(backend.zone.detected, sizeof(backend.zone.detected), "%s", detected);
    }
    apply_zone();

    const char *start = getenv("DOTTED_CLOCK_SIM_START");
    struct tm wanted = {0};
    if (start && strptime(start, "%Y-%m-%d %H:%M:%S", &wanted)) {
        wanted.tm_isdst = -1;
        backend.offset = mktime(&wanted) - time(NULL);
    } else if (start) {
        fprintf(stderr, "clock_backend: ignoring DOTTED_CLOCK_SIM_START=%s\n", start);
    }
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    configure_from_environment();
    const app_clock_source_t source = {
        .read = read_time, .write = write_time, .sync = sync_time,
        .zone_get = zone_get, .zone_set = zone_set,
        .rotate_get = rotate_get, .rotate_set = rotate_set,
    };
    return app_clock_create(ui, &source, &backend.controller);
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)ui;
    app_clock_snapshot_t snapshot;
    if (app_clock_read(backend.controller, &snapshot) == ESP_GSP_OK) {
        fprintf(stderr, "clock_backend: state=%d lit=%d setting=%d ticks=%u manual_sets=%u "
                "sync_requests=%u zone_changes=%u zone=%s auto_rotate=%d rotate_changes=%u "
                "last_error=%d\n", (int)snapshot.state,
                (int)snapshot.lit_seconds, (int)snapshot.setting, (unsigned)snapshot.ticks,
                (unsigned)snapshot.manual_sets, (unsigned)snapshot.sync_requests,
                (unsigned)snapshot.zone_changes,
                backend.zone.automatic ? "auto" : backend.zone.chosen, (int)snapshot.auto_rotate,
                (unsigned)snapshot.rotate_changes, (int)snapshot.last_error);
    }
    /* The bridge calls deinit after poll exits; no callbacks can use the state. */
    const esp_gsp_err_t err = app_clock_destroy(&backend.controller);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "clock_backend: cleanup failed (%d)\n", err);
    }
}
