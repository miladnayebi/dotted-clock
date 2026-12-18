# app_zones

World time zones for the clock, as portable C with no ESP-IDF dependencies (the
simulator builds it too).

- **Rules:** every IANA zone and alias in the tz database, each with its POSIX TZ
  rule (for `setenv("TZ")`) and its standard UTC offset. Looked up by name with
  `app_zones_find()`; aliases such as `Asia/Calcutta` resolve to their canonical
  zone (`Asia/Kolkata`).
- **Cities:** the picker list of 144 cities covering every whole-hour offset from
  UTC-11 to UTC+14 plus the half- and quarter-hour ones, sorted by standard offset and then name. Names are ASCII and at
  most `APP_ZONES_NAME_MAX` (12) characters so they fit the dot font and screen.
- **Display:** `app_zones_display_name()` gives the city name for a zone, or the
  zone's last part (`America/Argentina/Buenos_Aires` → `Buenos Aires`);
  `app_zones_format_offset()` gives `UTC`, `UTC+1` or `UTC-3:30`.

```c
const app_zones_rule_t *rule = app_zones_find("Europe/Berlin");
setenv("TZ", rule->posix, 1);          /* "CET-1CEST,M3.5.0,M10.5.0/3" */
char text[APP_ZONES_TEXT_LEN];
app_zones_format_offset(rule->std_offset_min, text, sizeof(text));   /* "UTC+1" */
```

## Generated data

`zones_data.c` is generated; do not edit it. From the project directory:

```sh
python3 -I tools/zones/make_zones.py components/app_zones/zones_data.c
```

The script reads the system tz database (`/usr/share/zoneinfo`, recorded as
`app_zones_version()`). It takes each zone's POSIX rule from its TZif footer and
checks it against Python's `zoneinfo` every 6 hours for the next two years. A
footer can be wrong for a while when a country changes its rules with explicit
dates. Then the script stops, and a reviewed, dated entry goes in `OVERRIDES`:

- `America/Havana`: Cuba stays on daylight time (UTC-4) from 8 Mar 2026 to
  7 Nov 2027, so a fixed `<-04>4` rule is used until then.

`app_zones_valid_until()` is the earliest date the checks cover (currently
2027-11-07). **Regenerate from newer tzdata and release again before that date**,
or whenever a country changes its time zone rules.

## Contracts

- All data is constant and all functions are pure, so any task may call them.
- Lookups take a NUL-terminated name; for unknown names `app_zones_find()`
  returns NULL and `app_zones_city_index()` returns -1. Output buffers are always
  terminated when their length is non-zero.
