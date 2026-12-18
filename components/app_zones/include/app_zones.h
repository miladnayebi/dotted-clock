// SPDX-License-Identifier: Apache-2.0
#pragma once

/* World time zones: the IANA name -> POSIX TZ rule table and the picker's city
 * list, generated from the tz database. Portable C, no ESP-IDF dependency;
 * all data is constant, so every function is safe from any task. */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Longest display name, without the terminator. */
#define APP_ZONES_NAME_MAX 12
/** Buffer size for any POSIX rule in the table, terminator included. */
#define APP_ZONES_POSIX_MAX 64
/** Buffer size for app_zones_display_name() and app_zones_format_offset(). */
#define APP_ZONES_TEXT_LEN 16

/** One zone as applied to the C library. Strings are static. */
typedef struct {
    const char *iana;           /**< e.g. "Europe/Berlin" or an alias "Asia/Calcutta" */
    const char *canonical;      /**< the main zone: iana itself, or an alias's target */
    const char *posix;          /**< e.g. "CET-1CEST,M3.5.0,M10.5.0/3" */
    int std_offset_min;         /**< standard (winter) offset east of UTC */
} app_zones_rule_t;

/** Number of cities in the picker list, sorted by standard offset. */
size_t app_zones_city_count(void);

/** City i of the picker list: its display name and zone rule.
 * Returns false when i is out of range. */
bool app_zones_city(size_t i, const char **out_name, const app_zones_rule_t **out_rule);

/** Rule for an IANA name or alias, or NULL when unknown. */
const app_zones_rule_t *app_zones_find(const char *iana);

/** Index of the first picker city using this IANA zone, or -1. */
int app_zones_city_index(const char *iana);

/** A short ASCII city name for any IANA zone: the picker's name when it has
 * one, otherwise the last path segment with '_' as spaces, cut to
 * APP_ZONES_NAME_MAX. out must hold APP_ZONES_TEXT_LEN bytes. */
void app_zones_display_name(const char *iana, char *out, size_t out_len);

/** "UTC", "UTC+1", "UTC-3:30" for an offset east of UTC in minutes.
 * out must hold APP_ZONES_TEXT_LEN bytes. */
void app_zones_format_offset(int offset_min, char *out, size_t out_len);

/** tz database version the table was generated from, e.g. "2026f". */
const char *app_zones_version(void);

/** Last date (YYYY-MM-DD) the rules were checked against that database;
 * regenerate the table with newer tzdata before a release past it. */
const char *app_zones_valid_until(void);

#ifdef __cplusplus
}
#endif
