// SPDX-License-Identifier: Apache-2.0
/* The Settings drawer: an Auto-rotate switch. The drawer itself opens and
 * closes in the scene (pull from the bottom edge, ✓ closes); this file only
 * keeps the switch in step with the source's setting. Runs on the GSP UI loop. */

#include "app_clock_priv.h"
#include "bundle_gsp.h"

/* Show the on or off switch and caption; the scene starts with "on". */
static void show_switch(struct app_clock *clock, bool on)
{
    clock_remember_error(clock, gsp_clock_rotate_on_set_visible(clock->ui, on));
    clock_remember_error(clock, gsp_clock_rotate_on_caption_set_visible(clock->ui, on));
    clock_remember_error(clock, gsp_clock_rotate_off_set_visible(clock->ui, !on));
    clock_remember_error(clock, gsp_clock_rotate_off_caption_set_visible(clock->ui, !on));
    clock->auto_rotate = on;
}

void clock_settings_init(struct app_clock *clock)
{
    show_switch(clock, clock->source.rotate_get(clock->source.ctx));
}

void clock_settings_toggle(struct app_clock *clock)
{
    const bool wanted = !clock->auto_rotate;
    if (!clock->source.rotate_set(clock->source.ctx, wanted)) {
        clock_remember_error(clock, ESP_GSP_ERR_INVALID_ARG);
        return;     /* the switch keeps showing the setting still in force */
    }
    ++clock->rotate_changes;
    show_switch(clock, wanted);
}
