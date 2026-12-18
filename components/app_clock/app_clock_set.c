// SPDX-License-Identifier: Apache-2.0
/* The set screen: step 1 hours/minutes, step 2 day/month/year, then the
 * source's write callback. Runs only on the GSP UI loop. */

#include <stdio.h>

#include "app_clock_priv.h"
#include "bundle_gsp.h"

/* Field ids; must match FIELD_* in tools/dotfont/make_clock_scene.py. */
enum { FIELD_HOUR, FIELD_MINUTE, FIELD_DAY, FIELD_MONTH, FIELD_YEAR, FIELD_ZONE, FIELD_COUNT };

#define REPEAT_PERIOD_MS 120
#define MIN_YEAR 2025
#define MAX_YEAR 2099
#define DEFAULT_YEAR 2026           /* shown when no time is known yet */
#define DEFAULT_HOUR 12
#define FIELD_TEXT_LEN 12           /* fits any int, as the compiler checks */

static int days_in_month(int year, int month)
{
    static const int DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return DAYS[month] + (month == 1 && leap ? 1 : 0);
}

static int wrap(int value, int low, int high)
{
    const int span = high - low + 1;
    return low + ((value - low) % span + span) % span;
}

static void show_edit(struct app_clock *clock)
{
    const struct tm *e = &clock->setting.edit;
    char text[FIELD_TEXT_LEN];
    esp_gsp_handle_t ui = clock->ui;
    snprintf(text, sizeof(text), "%02d", e->tm_hour);
    clock_remember_error(clock, gsp_clock_set_hours_set_text(ui, text));
    snprintf(text, sizeof(text), "%02d", e->tm_min);
    clock_remember_error(clock, gsp_clock_set_minutes_set_text(ui, text));
    snprintf(text, sizeof(text), "%d", e->tm_mday);
    clock_remember_error(clock, gsp_clock_set_day_set_text(ui, text));
    clock_remember_error(clock, gsp_clock_set_month_set_text(ui, clock_month_name(e->tm_mon)));
    snprintf(text, sizeof(text), "%d", e->tm_year + TM_YEAR_BASE);
    clock_remember_error(clock, gsp_clock_set_year_set_text(ui, text));
}

static void show_step(struct app_clock *clock, bool date_step)
{
    clock->setting.date_step = date_step;
    clock_remember_error(clock, gsp_clock_time_edit_set_visible(clock->ui, !date_step));
    clock_remember_error(clock, gsp_clock_date_edit_set_visible(clock->ui, date_step));
}

static void close_set(struct app_clock *clock)
{
    clock_set_stop_repeat(clock);
    clock->setting.open = false;
    clock_remember_error(clock, gsp_clock_set_view_set_visible(clock->ui, false));
    clock_remember_error(clock, gsp_clock_clock_view_set_visible(clock->ui, true));
}

void clock_set_open(struct app_clock *clock)
{
    if (clock->setting.open) {
        return;
    }
    app_clock_reading_t now = { .state = APP_CLOCK_TIME_SYNCING };
    clock->source.read(clock->source.ctx, &now);
    struct tm *e = &clock->setting.edit;
    if (now.state == APP_CLOCK_TIME_LIVE || now.state == APP_CLOCK_TIME_INTERNAL) {
        *e = now.local;
    } else {
        *e = (struct tm) {
            .tm_year = DEFAULT_YEAR - TM_YEAR_BASE, .tm_mon = 0, .tm_mday = 1,
            .tm_hour = DEFAULT_HOUR,
        };
    }
    e->tm_sec = 0;
    e->tm_isdst = -1;
    e->tm_year = wrap(e->tm_year + TM_YEAR_BASE, MIN_YEAR, MAX_YEAR) - TM_YEAR_BASE;
    clock->setting.open = true;
    show_edit(clock);
    show_step(clock, false);
    clock_remember_error(clock, gsp_clock_clock_view_set_visible(clock->ui, false));
    clock_remember_error(clock, gsp_clock_set_view_set_visible(clock->ui, true));
}

void clock_set_adjust(struct app_clock *clock, uint32_t arg)
{
    const unsigned field = arg / 2;
    const int step = (arg % 2) ? 1 : -1;
    if (field == FIELD_ZONE) {
        clock_zone_step(clock, step);   /* same tap/hold handling as the set screen */
        return;
    }
    if (!clock->setting.open || field >= FIELD_COUNT) {
        return;
    }
    struct tm *e = &clock->setting.edit;
    const int year = e->tm_year + TM_YEAR_BASE;
    switch (field) {
    case FIELD_HOUR:
        e->tm_hour = wrap(e->tm_hour + step, 0, 23);
        break;
    case FIELD_MINUTE:
        e->tm_min = wrap(e->tm_min + step, 0, 59);
        break;
    case FIELD_DAY:
        e->tm_mday = wrap(e->tm_mday + step, 1, days_in_month(year, e->tm_mon));
        break;
    case FIELD_MONTH:
        e->tm_mon = wrap(e->tm_mon + step, 0, 11);
        break;
    default:
        e->tm_year = wrap(year + step, MIN_YEAR, MAX_YEAR) - TM_YEAR_BASE;
        break;
    }
    /* Month or year changes can leave 31 Apr or 29 Feb behind; clamp the day. */
    const int last_day = days_in_month(e->tm_year + TM_YEAR_BASE, e->tm_mon);
    if (e->tm_mday > last_day) {
        e->tm_mday = last_day;
    }
    show_edit(clock);
}

static void repeat_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_clock *clock = ctx;
    clock_set_adjust(clock, clock->setting.repeat_arg);
}

void clock_set_hold(struct app_clock *clock, uint32_t arg)
{
    /* "long" suppresses the click, so step once now, then keep stepping. */
    clock_set_stop_repeat(clock);
    clock_set_adjust(clock, arg);
    clock->setting.repeat_arg = arg;
    clock->setting.repeat_timer = esp_gsp_timer_create(clock->ui, REPEAT_PERIOD_MS,
                                                       repeat_tick, clock);
    if (!clock->setting.repeat_timer) {
        clock_remember_error(clock, ESP_GSP_ERR_NO_MEM);
    }
}

void clock_set_stop_repeat(struct app_clock *clock)
{
    if (!clock->setting.repeat_timer) {
        return;
    }
    const esp_gsp_err_t err = esp_gsp_timer_delete(clock->ui, clock->setting.repeat_timer);
    clock_remember_error(clock, err);
    if (err == ESP_GSP_OK) {
        clock->setting.repeat_timer = NULL;
    }
}

void clock_set_cancel(struct app_clock *clock)
{
    if (clock->setting.open) {
        close_set(clock);
    }
}

void clock_set_confirm(struct app_clock *clock)
{
    if (!clock->setting.open) {
        return;
    }
    if (!clock->setting.date_step) {
        clock_set_stop_repeat(clock);
        show_step(clock, true);
        return;
    }
    if (clock->source.write(clock->source.ctx, &clock->setting.edit)) {
        ++clock->manual_sets;
    } else {
        clock_remember_error(clock, ESP_GSP_ERR_INVALID_ARG);
    }
    close_set(clock);
    clock_refresh_now(clock);
}
