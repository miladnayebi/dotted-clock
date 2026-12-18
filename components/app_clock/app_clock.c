// SPDX-License-Identifier: Apache-2.0

#include "app_clock.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_clock_priv.h"
#include "bundle_gsp.h"

/* Shorter than one second so the seconds change at most ~250 ms late. */
#define REFRESH_PERIOD_MS 250
#define RING_DOTS 60
#define NO_DOT_LIT (-1)
#define TEXT_PAIR_LEN 3                 /* "HH" + NUL */
#define DATE_TEXT_LEN 24                /* "31 Dec 2099" + NUL; sized for any int year */
#define COLOR_RING_LIT 0xFF4C00u        /* brand orange, RGB (255, 76, 0) */
#define COLOR_RING_IDLE 0x282828u
#define PULSE_TICKS 2                   /* receiving waves alternate every 500 ms */

static const char *const MONTHS[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
};

typedef esp_gsp_err_t (*ring_set_fn)(esp_gsp_handle_t, uint32_t);

/* Generated per-dot setters, indexed by second. */
static const ring_set_fn RING_SET[RING_DOTS] = {
    gsp_clock_ring_00_set_color_rgb888, gsp_clock_ring_01_set_color_rgb888,
    gsp_clock_ring_02_set_color_rgb888, gsp_clock_ring_03_set_color_rgb888,
    gsp_clock_ring_04_set_color_rgb888, gsp_clock_ring_05_set_color_rgb888,
    gsp_clock_ring_06_set_color_rgb888, gsp_clock_ring_07_set_color_rgb888,
    gsp_clock_ring_08_set_color_rgb888, gsp_clock_ring_09_set_color_rgb888,
    gsp_clock_ring_10_set_color_rgb888, gsp_clock_ring_11_set_color_rgb888,
    gsp_clock_ring_12_set_color_rgb888, gsp_clock_ring_13_set_color_rgb888,
    gsp_clock_ring_14_set_color_rgb888, gsp_clock_ring_15_set_color_rgb888,
    gsp_clock_ring_16_set_color_rgb888, gsp_clock_ring_17_set_color_rgb888,
    gsp_clock_ring_18_set_color_rgb888, gsp_clock_ring_19_set_color_rgb888,
    gsp_clock_ring_20_set_color_rgb888, gsp_clock_ring_21_set_color_rgb888,
    gsp_clock_ring_22_set_color_rgb888, gsp_clock_ring_23_set_color_rgb888,
    gsp_clock_ring_24_set_color_rgb888, gsp_clock_ring_25_set_color_rgb888,
    gsp_clock_ring_26_set_color_rgb888, gsp_clock_ring_27_set_color_rgb888,
    gsp_clock_ring_28_set_color_rgb888, gsp_clock_ring_29_set_color_rgb888,
    gsp_clock_ring_30_set_color_rgb888, gsp_clock_ring_31_set_color_rgb888,
    gsp_clock_ring_32_set_color_rgb888, gsp_clock_ring_33_set_color_rgb888,
    gsp_clock_ring_34_set_color_rgb888, gsp_clock_ring_35_set_color_rgb888,
    gsp_clock_ring_36_set_color_rgb888, gsp_clock_ring_37_set_color_rgb888,
    gsp_clock_ring_38_set_color_rgb888, gsp_clock_ring_39_set_color_rgb888,
    gsp_clock_ring_40_set_color_rgb888, gsp_clock_ring_41_set_color_rgb888,
    gsp_clock_ring_42_set_color_rgb888, gsp_clock_ring_43_set_color_rgb888,
    gsp_clock_ring_44_set_color_rgb888, gsp_clock_ring_45_set_color_rgb888,
    gsp_clock_ring_46_set_color_rgb888, gsp_clock_ring_47_set_color_rgb888,
    gsp_clock_ring_48_set_color_rgb888, gsp_clock_ring_49_set_color_rgb888,
    gsp_clock_ring_50_set_color_rgb888, gsp_clock_ring_51_set_color_rgb888,
    gsp_clock_ring_52_set_color_rgb888, gsp_clock_ring_53_set_color_rgb888,
    gsp_clock_ring_54_set_color_rgb888, gsp_clock_ring_55_set_color_rgb888,
    gsp_clock_ring_56_set_color_rgb888, gsp_clock_ring_57_set_color_rgb888,
    gsp_clock_ring_58_set_color_rgb888, gsp_clock_ring_59_set_color_rgb888,
};

typedef esp_gsp_err_t (*visible_fn)(esp_gsp_handle_t, bool);

static const visible_fn TOWER_SET[TOWER_PARTS] = {
    [TOWER_MAST_LIVE] = gsp_clock_mast_live_set_visible,
    [TOWER_MAST_IDLE] = gsp_clock_mast_idle_set_visible,
    [TOWER_WAVE1_LIT] = gsp_clock_wave1_lit_set_visible,
    [TOWER_WAVE1_IDLE] = gsp_clock_wave1_idle_set_visible,
    [TOWER_WAVE2_LIT] = gsp_clock_wave2_lit_set_visible,
    [TOWER_WAVE2_IDLE] = gsp_clock_wave2_idle_set_visible,
    [TOWER_CROSS] = gsp_clock_tower_cross_set_visible,
};

/* Scene defaults: only the grey mast is visible. */
static const bool TOWER_INITIAL[TOWER_PARTS] = { [TOWER_MAST_IDLE] = true };

void clock_remember_error(struct app_clock *clock, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        clock->last_error = err;
    }
}

const char *clock_month_name(int month)
{
    return MONTHS[(month >= 0 && month < 12) ? month : 0];
}

static void set_pair(struct app_clock *clock,
                     esp_gsp_err_t (*setter)(esp_gsp_handle_t, const char *), int value)
{
    char text[TEXT_PAIR_LEN];
    if (value < 0) {
        memcpy(text, "--", sizeof("--"));
    } else {
        snprintf(text, sizeof(text), "%02d", value % 100);
    }
    clock_remember_error(clock, setter(clock->ui, text));
}

/* Light dots 0..second and darken the rest, touching only dots that change. */
static void show_ring(struct app_clock *clock, int8_t second)
{
    const int8_t lit = clock->shown.lit;
    if (second == lit) {
        return;
    }
    if (second > lit) {
        for (int8_t i = (int8_t)(lit + 1); i <= second; ++i) {
            clock_remember_error(clock, RING_SET[i](clock->ui, COLOR_RING_LIT));
        }
    } else {
        /* A minute wrap from 59 to 0 keeps dot 0 lit and darkens 1..59. */
        for (int8_t i = (int8_t)(second + 1); i <= lit; ++i) {
            clock_remember_error(clock, RING_SET[i](clock->ui, COLOR_RING_IDLE));
        }
    }
    clock->shown.lit = second;
}

/* Radio tower like a DCF77 clock: orange when live, waves pulsing while
 * receiving, grey on the internal clock, grey with x without Wi-Fi. */
static void show_tower(struct app_clock *clock, app_clock_time_state_t state, bool receiving)
{
    bool want[TOWER_PARTS] = { false };
    const bool pulse_outer = (clock->ticks / PULSE_TICKS) % 2;
    if (receiving && state != APP_CLOCK_TIME_NO_NETWORK) {
        state = APP_CLOCK_TIME_SYNCING;     /* pulse while the answer is pending */
    }
    switch (state) {
    case APP_CLOCK_TIME_LIVE:
        want[TOWER_MAST_LIVE] = want[TOWER_WAVE1_LIT] = want[TOWER_WAVE2_LIT] = true;
        break;
    case APP_CLOCK_TIME_SYNCING:
        want[TOWER_MAST_IDLE] = true;
        want[pulse_outer ? TOWER_WAVE1_IDLE : TOWER_WAVE1_LIT] = true;
        want[pulse_outer ? TOWER_WAVE2_LIT : TOWER_WAVE2_IDLE] = true;
        break;
    case APP_CLOCK_TIME_INTERNAL:
        want[TOWER_MAST_IDLE] = want[TOWER_WAVE1_IDLE] = want[TOWER_WAVE2_IDLE] = true;
        break;
    default:
        want[TOWER_MAST_IDLE] = want[TOWER_CROSS] = true;
        break;
    }
    for (unsigned i = 0; i < TOWER_PARTS; ++i) {
        if (want[i] != clock->tower[i]) {
            const esp_gsp_err_t err = TOWER_SET[i](clock->ui, want[i]);
            clock_remember_error(clock, err);
            if (err == ESP_GSP_OK) {
                clock->tower[i] = want[i];
            }
        }
    }
}

static void show_unknown(struct app_clock *clock, app_clock_time_state_t state)
{
    if (clock->shown.state == state) {
        return;
    }
    set_pair(clock, gsp_clock_hours_set_text, -1);
    set_pair(clock, gsp_clock_minutes_set_text, -1);
    set_pair(clock, gsp_clock_seconds_set_text, -1);
    clock_remember_error(clock, gsp_clock_date_set_text(
        clock->ui, state == APP_CLOCK_TIME_NO_NETWORK ? "No Wi-Fi" : "Syncing time"));
    show_ring(clock, NO_DOT_LIT);
    clock->shown = (clock_shown_t) {
        .state = state, .hour = -1, .minute = -1, .second = -1,
        .day = -1, .month = -1, .year = -1, .lit = NO_DOT_LIT,
    };
}

static void show_time(struct app_clock *clock, app_clock_time_state_t state,
                      const struct tm *now)
{
    clock_shown_t *shown = &clock->shown;
    const int second = now->tm_sec > 59 ? 59 : now->tm_sec;   /* leap second */
    if (now->tm_hour != shown->hour) {
        set_pair(clock, gsp_clock_hours_set_text, now->tm_hour);
        shown->hour = now->tm_hour;
    }
    if (now->tm_min != shown->minute) {
        set_pair(clock, gsp_clock_minutes_set_text, now->tm_min);
        shown->minute = now->tm_min;
    }
    if (second != shown->second) {
        set_pair(clock, gsp_clock_seconds_set_text, second);
        shown->second = second;
    }
    show_ring(clock, (int8_t)second);
    if (now->tm_mday != shown->day || now->tm_mon != shown->month ||
            now->tm_year != shown->year) {
        char date[DATE_TEXT_LEN];
        snprintf(date, sizeof(date), "%d %s %d", now->tm_mday,
                 clock_month_name(now->tm_mon), now->tm_year + TM_YEAR_BASE);
        clock_remember_error(clock, gsp_clock_date_set_text(clock->ui, date));
        shown->day = now->tm_mday;
        shown->month = now->tm_mon;
        shown->year = now->tm_year;
    }
    shown->state = state;
}

void clock_refresh_now(struct app_clock *clock)
{
    app_clock_reading_t reading = { .state = APP_CLOCK_TIME_SYNCING };
    clock->source.read(clock->source.ctx, &reading);
    if (reading.state == APP_CLOCK_TIME_LIVE || reading.state == APP_CLOCK_TIME_INTERNAL) {
        show_time(clock, reading.state, &reading.local);
    } else {
        show_unknown(clock, reading.state);
    }
    show_tower(clock, reading.state, reading.receiving);
}

static void refresh(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_clock *clock = ctx;
    ++clock->ticks;
    clock_refresh_now(clock);
    clock_zone_refresh(clock);
}

static void on_event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *ctx)
{
    (void)ui;
    struct app_clock *clock = ctx;
    if (gsp_clock_event_is_open_set(event)) {
        clock_set_open(clock);
    } else if (gsp_clock_event_is_adjust(event)) {
        clock_set_adjust(clock, event->arg);
    } else if (gsp_clock_event_is_adjust_hold(event)) {
        clock_set_hold(clock, event->arg);
    } else if (gsp_clock_event_is_adjust_stop(event)) {
        clock_set_stop_repeat(clock);
    } else if (gsp_clock_event_is_set_cancel(event)) {
        clock_set_cancel(clock);
    } else if (gsp_clock_event_is_set_ok(event)) {
        clock_set_confirm(clock);
    } else if (gsp_clock_event_is_open_zone(event)) {
        clock_zone_open(clock);
    } else if (gsp_clock_event_is_zone_cancel(event)) {
        clock_zone_cancel(clock);
    } else if (gsp_clock_event_is_zone_ok(event)) {
        clock_zone_confirm(clock);
    } else if (gsp_clock_event_is_rotate_toggle(event)) {
        clock_settings_toggle(clock);
    } else if (gsp_clock_event_is_sync_now(event)) {
        if (clock->source.sync(clock->source.ctx)) {
            ++clock->sync_requests;
            clock_refresh_now(clock);       /* start the pulse without waiting */
        }
    }
}

esp_gsp_err_t app_clock_create(esp_gsp_handle_t ui, const app_clock_source_t *source,
                               app_clock_handle_t *out_handle)
{
    if (!out_handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_handle = NULL;
    if (!ui || !source || !source->read || !source->write || !source->sync ||
            !source->zone_get || !source->zone_set || !source->rotate_get ||
            !source->rotate_set) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_clock *clock = calloc(1, sizeof(*clock));
    if (!clock) {
        return ESP_GSP_ERR_NO_MEM;
    }
    clock->ui = ui;
    clock->source = *source;
    memcpy(clock->tower, TOWER_INITIAL, sizeof(clock->tower));
    /* The scene starts with every dot idle and "--" text. Mark the state unknown
     * so the first refresh writes the real status or time. */
    clock->shown = (clock_shown_t) {
        .state = (app_clock_time_state_t)-1, .hour = -1, .minute = -1, .second = -1,
        .day = -1, .month = -1, .year = -1, .lit = NO_DOT_LIT,
    };
    clock_refresh_now(clock);
    clock_settings_init(clock);
    clock->refresh_timer = esp_gsp_timer_create(ui, REFRESH_PERIOD_MS, refresh, clock);
    if (!clock->refresh_timer) {
        free(clock);
        return ESP_GSP_ERR_NO_MEM;
    }
    /* Publish only a fully initialized context; dispatch may start now. */
    const esp_gsp_err_t err = esp_gsp_on_event(ui, on_event, clock);
    if (err != ESP_GSP_OK) {
        esp_gsp_timer_delete(ui, clock->refresh_timer);
        free(clock);
        return err;
    }
    *out_handle = clock;
    return ESP_GSP_OK;
}

esp_gsp_err_t app_clock_read(app_clock_handle_t handle, app_clock_snapshot_t *out_snapshot)
{
    if (!handle || !out_snapshot) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_snapshot = (app_clock_snapshot_t) {
        .state = handle->shown.state,
        .lit_seconds = handle->shown.lit,
        .setting = handle->setting.open,
        .choosing_zone = handle->zone.open,
        .ticks = handle->ticks,
        .manual_sets = handle->manual_sets,
        .sync_requests = handle->sync_requests,
        .zone_changes = handle->zone_changes,
        .auto_rotate = handle->auto_rotate,
        .rotate_changes = handle->rotate_changes,
        .last_error = handle->last_error,
    };
    return ESP_GSP_OK;
}

esp_gsp_err_t app_clock_destroy(app_clock_handle_t *handle)
{
    if (!handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_clock *clock = *handle;
    if (!clock) {
        return ESP_GSP_OK;
    }
    esp_gsp_err_t err = esp_gsp_on_event(clock->ui, NULL, NULL);
    if (err != ESP_GSP_OK) {
        return err;
    }
    clock_set_stop_repeat(clock);
    if (clock->setting.repeat_timer) {
        return clock->last_error;
    }
    if (clock->refresh_timer) {
        err = esp_gsp_timer_delete(clock->ui, clock->refresh_timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        clock->refresh_timer = NULL;
    }
    free(clock);
    *handle = NULL;
    return ESP_GSP_OK;
}
