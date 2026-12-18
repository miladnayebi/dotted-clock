// SPDX-License-Identifier: Apache-2.0
/* The time-zone screen: "Auto" followed by the app_zones city list, stepped
 * with the arrows; ✓ hands the choice to the source's zone_set callback.
 * Runs only on the GSP UI loop. */

#include <stdio.h>
#include <string.h>

#include "app_clock_priv.h"
#include "app_zones.h"
#include "bundle_gsp.h"

#define ZONE_AUTO (-1)
_Static_assert(CLOCK_ZONE_NAME_LEN == APP_ZONES_TEXT_LEN, "label cache must fit a zone text");
/* "<city>  <offset>": two APP_ZONES_TEXT_LEN parts and two spaces. */
#define DETAIL_LEN CLOCK_ZONE_DETAIL_LEN

/* Entries are Auto plus every city; selection runs -1 .. count-1 and wraps. */
static int entry_count(void)
{
    return (int)app_zones_city_count() + 1;
}

static void set_label(struct app_clock *clock, char *cache, size_t cache_len, const char *text,
                      esp_gsp_err_t (*setter)(esp_gsp_handle_t, const char *))
{
    if (strncmp(cache, text, cache_len) == 0) {
        return;
    }
    const esp_gsp_err_t err = setter(clock->ui, text);
    clock_remember_error(clock, err);
    if (err == ESP_GSP_OK) {
        snprintf(cache, cache_len, "%s", text);
    }
}

static void set_auto_style(struct app_clock *clock, bool auto_style, bool force)
{
    if (!force && clock->zone.shown_auto_style == auto_style) {
        return;
    }
    clock_remember_error(clock, gsp_clock_zone_detail_auto_box_set_visible(clock->ui, auto_style));
    clock_remember_error(clock, gsp_clock_zone_detail_box_set_visible(clock->ui, !auto_style));
    clock->zone.shown_auto_style = auto_style;
}

static void show_selection(struct app_clock *clock, bool force)
{
    char name[APP_ZONES_TEXT_LEN];
    char detail[DETAIL_LEN];
    const bool automatic = clock->zone.selection == ZONE_AUTO;
    if (automatic) {
        app_clock_zone_t zone = { 0 };
        clock->source.zone_get(clock->source.ctx, &zone);
        snprintf(name, sizeof(name), "Auto");
        const app_zones_rule_t *rule = app_zones_find(zone.detected);
        if (zone.looking_up) {
            snprintf(detail, sizeof(detail), "Looking up");
        } else if (rule) {
            char city[APP_ZONES_TEXT_LEN];
            char offset[APP_ZONES_TEXT_LEN];
            app_zones_display_name(zone.detected, city, sizeof(city));
            app_zones_format_offset(rule->std_offset_min, offset, sizeof(offset));
            snprintf(detail, sizeof(detail), "%s  %s", city, offset);
        } else {
            snprintf(detail, sizeof(detail), "Not found yet");
        }
    } else {
        const char *city = NULL;
        const app_zones_rule_t *rule = NULL;
        app_zones_city((size_t)clock->zone.selection, &city, &rule);
        snprintf(name, sizeof(name), "%s", city ? city : "?");
        app_zones_format_offset(rule ? rule->std_offset_min : 0, detail, sizeof(detail));
    }
    if (force) {
        clock->zone.shown_name[0] = clock->zone.shown_detail[0] = '\0';
    }
    set_label(clock, clock->zone.shown_name, sizeof(clock->zone.shown_name), name,
              gsp_clock_zone_name_set_text);
    set_auto_style(clock, automatic, force);
    /* Both detail labels get the same text; only the visible one matters. */
    if (strncmp(clock->zone.shown_detail, detail, sizeof(clock->zone.shown_detail)) != 0) {
        clock_remember_error(clock, gsp_clock_zone_detail_auto_set_text(clock->ui, detail));
        clock_remember_error(clock, gsp_clock_zone_detail_set_text(clock->ui, detail));
        snprintf(clock->zone.shown_detail, sizeof(clock->zone.shown_detail), "%s", detail);
    }
}

static void close_zone(struct app_clock *clock)
{
    clock_set_stop_repeat(clock);
    clock->zone.open = false;
    clock_remember_error(clock, gsp_clock_zone_view_set_visible(clock->ui, false));
    clock_remember_error(clock, gsp_clock_clock_view_set_visible(clock->ui, true));
}

void clock_zone_open(struct app_clock *clock)
{
    if (clock->zone.open || clock->setting.open) {
        return;
    }
    app_clock_zone_t zone = { 0 };
    clock->source.zone_get(clock->source.ctx, &zone);
    clock->zone.selection = zone.automatic ? ZONE_AUTO : app_zones_city_index(zone.chosen);
    clock->zone.open = true;
    show_selection(clock, true);
    clock_remember_error(clock, gsp_clock_clock_view_set_visible(clock->ui, false));
    clock_remember_error(clock, gsp_clock_zone_view_set_visible(clock->ui, true));
}

void clock_zone_step(struct app_clock *clock, int step)
{
    if (!clock->zone.open) {
        return;
    }
    const int count = entry_count();
    /* The list reads top to bottom (Auto, then UTC-11 .. UTC+14): ▲ (+1)
     * moves up the list. Shift to 0..count-1, wrap, shift back so Auto is -1. */
    const int index = ((clock->zone.selection + 1 - step) % count + count) % count;
    clock->zone.selection = index - 1;
    show_selection(clock, false);
}

void clock_zone_refresh(struct app_clock *clock)
{
    if (clock->zone.open && clock->zone.selection == ZONE_AUTO) {
        show_selection(clock, false);   /* "Looking up" turns into the result */
    }
}

void clock_zone_cancel(struct app_clock *clock)
{
    if (clock->zone.open) {
        close_zone(clock);
    }
}

void clock_zone_confirm(struct app_clock *clock)
{
    if (!clock->zone.open) {
        return;
    }
    const app_zones_rule_t *rule = NULL;
    if (clock->zone.selection != ZONE_AUTO) {
        app_zones_city((size_t)clock->zone.selection, NULL, &rule);
    }
    if (clock->source.zone_set(clock->source.ctx, rule ? rule->iana : NULL)) {
        ++clock->zone_changes;
    } else {
        clock_remember_error(clock, ESP_GSP_ERR_INVALID_ARG);
    }
    close_zone(clock);
    clock_refresh_now(clock);
}
