// SPDX-License-Identifier: Apache-2.0

#include "app_zones.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_zones_data.h"

static int compare_rule(const void *key, const void *element)
{
    return strcmp(key, ((const app_zones_rule_t *)element)->iana);
}

size_t app_zones_city_count(void)
{
    return APP_ZONES_CITY_COUNT;
}

const app_zones_rule_t *app_zones_find(const char *iana)
{
    if (!iana || !iana[0]) {
        return NULL;
    }
    return bsearch(iana, APP_ZONES_RULES, APP_ZONES_RULE_COUNT,
                   sizeof(APP_ZONES_RULES[0]), compare_rule);
}

bool app_zones_city(size_t i, const char **out_name, const app_zones_rule_t **out_rule)
{
    if (i >= APP_ZONES_CITY_COUNT) {
        return false;
    }
    if (out_name) {
        *out_name = APP_ZONES_CITIES[i].name;
    }
    if (out_rule) {
        *out_rule = app_zones_find(APP_ZONES_CITIES[i].iana);  /* generator checked it exists */
    }
    return true;
}

int app_zones_city_index(const char *iana)
{
    const app_zones_rule_t *rule = app_zones_find(iana);
    if (!rule) {
        return -1;
    }
    for (size_t i = 0; i < APP_ZONES_CITY_COUNT; ++i) {
        /* Compare main zones, so an alias such as Asia/Calcutta finds New Delhi. */
        if (strcmp(APP_ZONES_CITIES[i].iana, rule->canonical) == 0) {
            return (int)i;
        }
    }
    return -1;
}

void app_zones_display_name(const char *iana, char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!iana) {
        return;
    }
    const int city = app_zones_city_index(iana);
    if (city >= 0) {
        snprintf(out, out_len, "%s", APP_ZONES_CITIES[city].name);
        return;
    }
    const app_zones_rule_t *rule = app_zones_find(iana);
    if (rule) {
        iana = rule->canonical;     /* "Asia/Rangoon" shows as "Yangon" */
    }
    const char *last = strrchr(iana, '/');
    last = last ? last + 1 : iana;
    size_t n = 0;
    for (; *last && n + 1 < out_len && n < APP_ZONES_NAME_MAX; ++last) {
        const char c = *last == '_' ? ' ' : *last;
        /* The dot font covers ASCII letters, digits, space, '+' and '-'. */
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '+') {
            out[n++] = c;
        }
    }
    out[n] = '\0';
}

void app_zones_format_offset(int offset_min, char *out, size_t out_len)
{
    if (!out || out_len == 0) {
        return;
    }
    if (offset_min == 0) {
        snprintf(out, out_len, "UTC");
        return;
    }
    const char sign = offset_min < 0 ? '-' : '+';
    const int magnitude = abs(offset_min);
    if (magnitude % 60) {
        snprintf(out, out_len, "UTC%c%d:%02d", sign, magnitude / 60, magnitude % 60);
    } else {
        snprintf(out, out_len, "UTC%c%d", sign, magnitude / 60);
    }
}

const char *app_zones_version(void)
{
    return APP_ZONES_TZDATA_VERSION;
}

const char *app_zones_valid_until(void)
{
    return APP_ZONES_VALID_UNTIL;
}
