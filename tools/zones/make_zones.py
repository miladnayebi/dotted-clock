#!/usr/bin/env python3
"""Generate components/app_zones/zones_data.c from the system tz database.

Every zone and alias in tzdata.zi gets its POSIX TZ rule (the footer of the
compiled TZif file), so an IANA name from the internet lookup can be applied
on the device. CITIES is the hand-picked picker list; each display name is
ASCII, at most NAME_MAX characters, and covered by the dot font.

    python3 tools/zones/make_zones.py components/app_zones/zones_data.c
"""
import os
import re
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from zoneinfo import ZoneInfo

ZONEINFO = Path("/usr/share/zoneinfo")
NAME_MAX = 12   # must match APP_ZONES_NAME_MAX and the picker label width
POSIX_MAX = 64  # must match APP_ZONES_POSIX_MAX (terminator included)
IANA_MAX = 64   # must match APP_TIME_ZONE_LEN (terminator included)

# (display name, IANA zone). Order does not matter: the table is sorted by
# standard UTC offset, then name.
CITIES = [
    ("UTC", "Etc/UTC"),
    ("Pago Pago", "Pacific/Pago_Pago"), ("Honolulu", "Pacific/Honolulu"),
    ("Marquesas", "Pacific/Marquesas"), ("Anchorage", "America/Anchorage"),
    ("Los Angeles", "America/Los_Angeles"), ("Vancouver", "America/Vancouver"),
    ("Tijuana", "America/Tijuana"), ("Denver", "America/Denver"),
    ("Phoenix", "America/Phoenix"), ("Calgary", "America/Edmonton"),
    ("Chicago", "America/Chicago"), ("Mexico City", "America/Mexico_City"),
    ("Winnipeg", "America/Winnipeg"), ("Guatemala", "America/Guatemala"),
    ("Costa Rica", "America/Costa_Rica"), ("New York", "America/New_York"),
    ("Toronto", "America/Toronto"), ("Miami", "America/New_York"),
    ("Havana", "America/Havana"), ("Panama", "America/Panama"),
    ("Bogota", "America/Bogota"), ("Lima", "America/Lima"),
    ("Quito", "America/Guayaquil"), ("Halifax", "America/Halifax"),
    ("Caracas", "America/Caracas"), ("Santiago", "America/Santiago"),
    ("La Paz", "America/La_Paz"), ("Manaus", "America/Manaus"),
    ("Puerto Rico", "America/Puerto_Rico"),
    ("St Johns", "America/St_Johns"), ("Sao Paulo", "America/Sao_Paulo"),
    ("Buenos Aires", "America/Argentina/Buenos_Aires"),
    ("Montevideo", "America/Montevideo"), ("Asuncion", "America/Asuncion"),
    ("Nuuk", "America/Nuuk"), ("Noronha", "America/Noronha"),
    ("Azores", "Atlantic/Azores"), ("Cape Verde", "Atlantic/Cape_Verde"),
    ("London", "Europe/London"), ("Dublin", "Europe/Dublin"),
    ("Lisbon", "Europe/Lisbon"), ("Reykjavik", "Atlantic/Reykjavik"),
    ("Accra", "Africa/Accra"), ("Dakar", "Africa/Dakar"),
    ("Casablanca", "Africa/Casablanca"), ("Canary", "Atlantic/Canary"),
    ("Berlin", "Europe/Berlin"), ("Paris", "Europe/Paris"),
    ("Madrid", "Europe/Madrid"), ("Rome", "Europe/Rome"),
    ("Amsterdam", "Europe/Amsterdam"), ("Brussels", "Europe/Brussels"),
    ("Vienna", "Europe/Vienna"), ("Zurich", "Europe/Zurich"),
    ("Stockholm", "Europe/Stockholm"), ("Oslo", "Europe/Oslo"),
    ("Copenhagen", "Europe/Copenhagen"), ("Warsaw", "Europe/Warsaw"),
    ("Prague", "Europe/Prague"), ("Budapest", "Europe/Budapest"),
    ("Belgrade", "Europe/Belgrade"), ("Zagreb", "Europe/Zagreb"),
    ("Lagos", "Africa/Lagos"), ("Algiers", "Africa/Algiers"),
    ("Tunis", "Africa/Tunis"), ("Kinshasa", "Africa/Kinshasa"),
    ("Athens", "Europe/Athens"), ("Helsinki", "Europe/Helsinki"),
    ("Kyiv", "Europe/Kyiv"), ("Bucharest", "Europe/Bucharest"),
    ("Sofia", "Europe/Sofia"), ("Riga", "Europe/Riga"),
    ("Vilnius", "Europe/Vilnius"), ("Tallinn", "Europe/Tallinn"),
    ("Chisinau", "Europe/Chisinau"), ("Cairo", "Africa/Cairo"),
    ("Johannesburg", "Africa/Johannesburg"), ("Jerusalem", "Asia/Jerusalem"),
    ("Beirut", "Asia/Beirut"), ("Nicosia", "Asia/Nicosia"),
    ("Kaliningrad", "Europe/Kaliningrad"), ("Maputo", "Africa/Maputo"),
    ("Istanbul", "Europe/Istanbul"), ("Moscow", "Europe/Moscow"),
    ("Minsk", "Europe/Minsk"), ("Riyadh", "Asia/Riyadh"),
    ("Baghdad", "Asia/Baghdad"), ("Kuwait", "Asia/Kuwait"),
    ("Doha", "Asia/Qatar"), ("Amman", "Asia/Amman"),
    ("Nairobi", "Africa/Nairobi"), ("Addis Ababa", "Africa/Addis_Ababa"),
    ("Tehran", "Asia/Tehran"), ("Dubai", "Asia/Dubai"),
    ("Baku", "Asia/Baku"), ("Tbilisi", "Asia/Tbilisi"),
    ("Yerevan", "Asia/Yerevan"), ("Mauritius", "Indian/Mauritius"),
    ("Kabul", "Asia/Kabul"), ("Karachi", "Asia/Karachi"),
    ("Tashkent", "Asia/Tashkent"), ("Maldives", "Indian/Maldives"),
    ("New Delhi", "Asia/Kolkata"), ("Mumbai", "Asia/Kolkata"),
    ("Colombo", "Asia/Colombo"), ("Kathmandu", "Asia/Kathmandu"),
    ("Dhaka", "Asia/Dhaka"), ("Almaty", "Asia/Almaty"),
    ("Bishkek", "Asia/Bishkek"), ("Yangon", "Asia/Yangon"),
    ("Bangkok", "Asia/Bangkok"), ("Jakarta", "Asia/Jakarta"),
    ("Ho Chi Minh", "Asia/Ho_Chi_Minh"), ("Novosibirsk", "Asia/Novosibirsk"),
    ("Beijing", "Asia/Shanghai"), ("Hong Kong", "Asia/Hong_Kong"),
    ("Taipei", "Asia/Taipei"), ("Singapore", "Asia/Singapore"),
    ("Kuala Lumpur", "Asia/Kuala_Lumpur"), ("Manila", "Asia/Manila"),
    ("Perth", "Australia/Perth"), ("Ulaanbaatar", "Asia/Ulaanbaatar"),
    ("Tokyo", "Asia/Tokyo"), ("Seoul", "Asia/Seoul"),
    ("Pyongyang", "Asia/Pyongyang"), ("Adelaide", "Australia/Adelaide"),
    ("Darwin", "Australia/Darwin"), ("Sydney", "Australia/Sydney"),
    ("Melbourne", "Australia/Melbourne"), ("Brisbane", "Australia/Brisbane"),
    ("Hobart", "Australia/Hobart"), ("Vladivostok", "Asia/Vladivostok"),
    ("Guam", "Pacific/Guam"), ("Lord Howe", "Australia/Lord_Howe"),
    ("Noumea", "Pacific/Noumea"), ("Magadan", "Asia/Magadan"),
    ("Auckland", "Pacific/Auckland"), ("Fiji", "Pacific/Fiji"),
    ("Kamchatka", "Asia/Kamchatka"), ("Chatham", "Pacific/Chatham"),
    ("Tonga", "Pacific/Tongatapu"), ("Apia", "Pacific/Apia"),
    ("Kiritimati", "Pacific/Kiritimati"),
]

# A TZif footer only applies after the file's last listed transition, so a zone
# with explicit future transitions can carry a footer that is wrong today.
# check_rules() catches that. A reviewed replacement must match the tz database
# exactly until its end date; regenerate from newer tzdata before then.
OVERRIDES = {
    # tzdata 2026: Cuba keeps daylight time (UTC-4) from 8 Mar 2026 until
    # 7 Nov 2027. One POSIX rule cannot skip a year's switch back.
    "America/Havana": ("<-04>4", "2027-11-07"),
}
CHECK_DAYS = 730            # every other rule must match the tz database this long
CHECK_STEP_S = 6 * 3600

OFFSET = re.compile(r"^(?:<[^>]+>|[A-Za-z]+)([+-]?)(\d{1,2})(?::(\d{2}))?")


def posix_rule(zone):
    data = (ZONEINFO / zone).read_bytes()
    footer = data.rstrip(b"\n").rsplit(b"\n", 1)[-1].decode("ascii")
    if not footer or not data.startswith(b"TZif"):
        raise ValueError(f"{zone}: no POSIX footer")
    return footer


def std_offset_minutes(rule):
    """POSIX offsets are west-positive; return east-positive minutes."""
    match = OFFSET.match(rule)
    if not match:
        raise ValueError(f"cannot parse POSIX rule {rule!r}")
    sign, hours, minutes = match.groups()
    value = int(hours) * 60 + int(minutes or 0)
    return value if sign == "-" else -value


def zones_and_links():
    zones, links, version = [], [], "unknown"
    for line in (ZONEINFO / "tzdata.zi").read_text().splitlines():
        if line.startswith("# version"):
            version = line.split()[-1]
        elif line.startswith("Z "):
            zones.append(line.split()[1])
        elif line.startswith("L "):
            _, target, alias = line.split()[:3]
            links.append((alias, target))
    return sorted(zones), sorted(links), version


def check_rules(rules, canonical):
    """Compare each POSIX rule with the full tz database from now on."""
    start = int(time.time())
    samples = range(start, start + CHECK_DAYS * 86400, CHECK_STEP_S)
    saved = os.environ.get("TZ")
    try:
        for zone, rule in sorted(rules.items()):
            if canonical[zone] != zone:
                continue                # aliases share their target's rule
            truth = ZoneInfo(zone)
            end = samples.stop
            if zone in OVERRIDES:
                end = int(datetime.fromisoformat(OVERRIDES[zone][1])
                          .replace(tzinfo=timezone.utc).timestamp())
                if end <= start:
                    raise SystemExit(f"{zone}: override expired; regenerate from newer tzdata")
            os.environ["TZ"] = rule
            time.tzset()
            for t in range(start, end, CHECK_STEP_S):
                expected = datetime.fromtimestamp(t, truth).utcoffset().total_seconds()
                if time.localtime(t).tm_gmtoff != expected:
                    when = datetime.fromtimestamp(t, timezone.utc).date()
                    raise SystemExit(f"{zone}: rule {rule!r} differs from tzdata on {when}; "
                                     "review it and add a dated entry to OVERRIDES")
    finally:
        if saved is None:
            os.environ.pop("TZ", None)
        else:
            os.environ["TZ"] = saved
        time.tzset()


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main(output):
    zones, links, version = zones_and_links()
    rules, canonical = {}, {}
    for zone in zones:
        if zone == "Factory":
            continue        # not a place
        rules[zone] = OVERRIDES[zone][0] if zone in OVERRIDES else posix_rule(zone)
        canonical[zone] = zone
    for alias, target in links:
        if target in rules and alias not in rules:
            rules[alias] = rules[target]
            canonical[alias] = target
    check_rules(rules, canonical)
    for zone, rule in rules.items():
        if len(rule) >= POSIX_MAX or len(zone) >= IANA_MAX:
            raise SystemExit(f"{zone}: name or rule too long for the device buffers")
    for name, zone in CITIES:
        if zone not in rules:
            raise SystemExit(f"unknown zone for {name}: {zone}")
        if len(name) > NAME_MAX or not re.fullmatch(r"[A-Za-z ]+", name):
            raise SystemExit(f"bad display name {name!r}")
    horizon = datetime.fromtimestamp(time.time() + CHECK_DAYS * 86400, timezone.utc).date()
    valid_until = min([horizon.isoformat()] + [end for _, end in OVERRIDES.values()])
    cities = sorted(CITIES, key=lambda c: (std_offset_minutes(rules[c[1]]), c[0]))
    names = sorted(rules)

    out = [
        "// SPDX-License-Identifier: Apache-2.0",
        f"// Generated by tools/zones/make_zones.py from tzdata {version}. Do not edit.",
        '#include "app_zones_data.h"', "",
        f'const char APP_ZONES_TZDATA_VERSION[] = "{version}";',
        f'/* Rules checked against tzdata until {valid_until}; regenerate before then. */',
        f'const char APP_ZONES_VALID_UNTIL[] = "{valid_until}";', "",
        "/* Every zone and alias, sorted by IANA name for binary search. */",
        "const app_zones_rule_t APP_ZONES_RULES[] = {",
    ]
    out += [f"    {{ {c_string(n)}, {c_string(canonical[n])}, {c_string(rules[n])}, "
            f"{std_offset_minutes(rules[n])} }}," for n in names]
    out += ["};", f"const size_t APP_ZONES_RULE_COUNT = {len(names)};", "",
            "/* Picker list, sorted by standard UTC offset, then name. */",
            "const app_zones_city_t APP_ZONES_CITIES[] = {"]
    out += [f"    {{ {c_string(name)}, {c_string(zone)} }}," for name, zone in cities]
    out += ["};", f"const size_t APP_ZONES_CITY_COUNT = {len(cities)};", ""]
    Path(output).write_text("\n".join(out))
    print(f"{len(names)} zones and aliases, {len(cities)} cities, tzdata {version}, "
          f"rules valid until {valid_until}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
