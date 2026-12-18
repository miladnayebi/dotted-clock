// SPDX-License-Identifier: Apache-2.0
/* Private to app_time: hooks between app_time.c (Wi-Fi, SNTP, clock) and
 * app_time_zone.c (time zone setting, internet lookup, applying TZ). */
#pragma once

#include "esp_err.h"

/* Load the saved zone and apply it to TZ. Startup task, before the UI runs. */
esp_err_t time_zone_init(void);

/* Network up/down, from the Wi-Fi event handler. Up starts the automatic
 * lookup once per boot when the setting is Auto. */
void time_zone_network_up(void);
void time_zone_network_down(void);

/* Apply a zone change published by another task. Call on the UI loop before
 * any localtime_r()/mktime(): only that loop touches TZ after startup. */
void time_zone_apply_pending(void);
