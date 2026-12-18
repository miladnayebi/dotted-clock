// SPDX-License-Identifier: Apache-2.0
/* Private to app_clock: shared by app_clock.c (clock face, tower, events),
 * app_clock_set.c (set screen), app_clock_zone.c (time-zone screen) and
 * app_clock_settings.c (Settings drawer). Never included outside this component. */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "app_clock.h"

#define TM_YEAR_BASE 1900

/* What the clock face currently shows; setters run only when a value changes. */
typedef struct {
    app_clock_time_state_t state;
    int hour, minute, second;
    int day, month, year;
    int8_t lit;                 /* highest lit ring dot, -1 when none */
} clock_shown_t;

/* Visibility of each tower part, cached like clock_shown_t. */
typedef enum {
    TOWER_MAST_LIVE, TOWER_MAST_IDLE, TOWER_WAVE1_LIT, TOWER_WAVE1_IDLE,
    TOWER_WAVE2_LIT, TOWER_WAVE2_IDLE, TOWER_CROSS, TOWER_PARTS,
} tower_part_t;

typedef struct {
    bool open;                  /* set screen visible */
    bool date_step;             /* false: hours/minutes, true: day/month/year */
    struct tm edit;             /* value being edited, tm_sec always 0 */
    void *repeat_timer;         /* hold-to-repeat timer, NULL when idle */
    uint32_t repeat_arg;        /* adjust arg the timer repeats */
} clock_setting_t;

/* Time-zone screen. selection -1 is Auto, otherwise an app_zones city index. */
#define CLOCK_ZONE_NAME_LEN 16      /* APP_ZONES_TEXT_LEN */
#define CLOCK_ZONE_DETAIL_LEN (2 * CLOCK_ZONE_NAME_LEN + 2)
typedef struct {
    bool open;
    int selection;
    char shown_name[CLOCK_ZONE_NAME_LEN];   /* label cache, to skip unchanged setters */
    char shown_detail[CLOCK_ZONE_DETAIL_LEN];
    bool shown_auto_style;
} clock_zone_t;

struct app_clock {
    esp_gsp_handle_t ui;
    app_clock_source_t source;
    void *refresh_timer;
    clock_shown_t shown;
    bool tower[TOWER_PARTS];
    clock_setting_t setting;
    clock_zone_t zone;
    uint32_t ticks;
    uint32_t manual_sets;
    uint32_t sync_requests;
    uint32_t zone_changes;
    bool auto_rotate;           /* state the Settings switch shows */
    uint32_t rotate_changes;
    esp_gsp_err_t last_error;
};

void clock_remember_error(struct app_clock *clock, esp_gsp_err_t err);
const char *clock_month_name(int month);

/* Redraw the clock face from the source now (also used after a manual set). */
void clock_refresh_now(struct app_clock *clock);

/* Set screen (app_clock_set.c). All run on the UI loop. */
void clock_set_open(struct app_clock *clock);
void clock_set_adjust(struct app_clock *clock, uint32_t arg);
void clock_set_hold(struct app_clock *clock, uint32_t arg);
void clock_set_stop_repeat(struct app_clock *clock);
void clock_set_cancel(struct app_clock *clock);
void clock_set_confirm(struct app_clock *clock);

/* Time-zone screen (app_clock_zone.c). All run on the UI loop. */
void clock_zone_open(struct app_clock *clock);
void clock_zone_step(struct app_clock *clock, int step);
void clock_zone_refresh(struct app_clock *clock);   /* lookup may finish while open */
void clock_zone_cancel(struct app_clock *clock);
void clock_zone_confirm(struct app_clock *clock);

/* Settings drawer (app_clock_settings.c). All run on the UI loop. */
void clock_settings_init(struct app_clock *clock);    /* show the source's setting */
void clock_settings_toggle(struct app_clock *clock);
