// SPDX-License-Identifier: Apache-2.0
/* Private to app_zones: layout of the generated tables in zones_data.c. */
#pragma once

#include <stddef.h>
#include "app_zones.h"

typedef struct {
    const char *name;           /* display name, ASCII, <= APP_ZONES_NAME_MAX */
    const char *iana;           /* key into APP_ZONES_RULES */
} app_zones_city_t;

extern const char APP_ZONES_TZDATA_VERSION[];
extern const char APP_ZONES_VALID_UNTIL[];
extern const app_zones_rule_t APP_ZONES_RULES[];   /* sorted by iana */
extern const size_t APP_ZONES_RULE_COUNT;
extern const app_zones_city_t APP_ZONES_CITIES[];  /* sorted by offset, name */
extern const size_t APP_ZONES_CITY_COUNT;
