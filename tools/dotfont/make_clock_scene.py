#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate components/app_clock/ui/main.json, the dotted clock scene.

Layout follows docs/design/clock-mockup-final.png, live-indicator-mockup.png
manual-set-mockup.png and settings-rotate-mockup.png. MosaicoDots places one dot cell at font_size / 10 px
with half a cell of side bearing and puts the 6-row glyph block on the baseline
(ascent = 0.8 em). Its icons (U+E000..U+E009) are drawn in pixels at font_size
100 and share one frame, so overlapping icon labels line up.

Scene structure (paint order):
  clock_view   ring_00..59, tower parts, hours : minutes seconds, date, hold area
  set_view     time_edit (title, digits, 4 arrows), date_edit (title, 3 fields,
               6 arrows), cancel and ok buttons
  zone_view    title, zone name and detail, 2 arrows, cancel and ok buttons
  settings     bottom-edge drawer inside clock_view, painted last: title,
               Auto-rotate switch (on/off icons and captions), ok closes it

Callbacks (action "call", event arg):
  open_set        long-press on the time
  adjust          click on an arrow; arg = field * 2 + (1 if up else 0)
  adjust_hold     long-press on an arrow (same arg): start repeating
  adjust_stop     release/cancel on an arrow: stop repeating
  set_cancel, set_ok
  sync_now        tap on the radio tower
  open_zone       long-press on the date
  zone_cancel, zone_ok
  rotate_toggle   tap on the Auto-rotate switch

Usage: python3 make_clock_scene.py ../../components/app_clock/ui/main.json
"""

import json
import math
import sys

SCREEN = 480
FONT = "fonts/MosaicoDots.ttf"
WHITE = "#FFFFFF"
ORANGE = "#FF4C00"          # brand orange, RGB (255, 76, 0)
GREY = "#969696"
WAVE_IDLE = "#373737"
RING_IDLE = "#282828"

TIME_SIZE = 120             # 12 px dot pitch, 8 px dots
SECONDS_SIZE = 60           # 6 px pitch, 4 px dots: the boot splash geometry
DATE_SIZE = 50              # 5 px pitch
TITLE_SIZE = 50
EDIT_DATE_SIZE = 60
ICON_SIZE = 100             # icons are designed at this size

TIME_INK_TOP = 180
DATE_INK_TOP = 288
TIME_SECONDS_GAP = 10
TOWER_TIP_Y = 86            # screen y of the antenna tip
ICON_TIP_PX = 53            # tip height above the baseline inside the icon
ICON_CENTRE_PX = 40         # arrow/button centre height above the baseline
ICON_ORIGIN_X = 50          # icon centre x inside its glyph

SWIPE_HINT_CENTRE_Y = 408   # grey chevron under the date: swipe up for Settings
SETTINGS_LABEL_SIZE = 50
SETTINGS_LABEL_INK_TOP = 160
SWITCH_SIZE = 140           # switch icon scale: about 126 x 59 px
SWITCH_CENTRE_Y = 258
SETTINGS_CAPTION_SIZE = 36
SETTINGS_CAPTION_INK_TOP = 318
CAPTION_CHARS = " Fdeiopprstuxy"   # "Top stays on top", "Fixed upright"

RING_RADIUS = 205
RING_DOT = 8
RING_DOT_MAJOR = 11         # every fifth second

# Field ids shared with app_clock.c (adjust arg = field * 2 + up).
FIELD_HOUR, FIELD_MINUTE, FIELD_DAY, FIELD_MONTH, FIELD_YEAR, FIELD_ZONE = range(6)

ZONE_NAME_SIZE = 56         # 12 characters (71 dot columns) fit in 400 px
ZONE_DETAIL_SIZE = 36       # "Johannesburg  UTC+2" fits
ZONE_NAME_MAX = 12          # must match APP_ZONES_NAME_MAX
LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
ZONE_CHARS = " 0123456789+-:" + LETTERS

DIGITS = "0123456789-"
MONTH_CHARS = "ADFJMNOSabceglnoprtuvy"
GLYPH = {
    "mast": "", "wave1": "", "wave2": "", "cross": "",
    "up": "", "down": "", "cancel": "", "ok": "",
    "switch_on": "", "switch_off": "",
}


def cell(size):
    return size / 10


def ascent(size):
    return round(size * 0.8)


def ink_width(columns, size):
    """Width of the drawn dots for `columns` grid columns."""
    return round((columns - 1) * cell(size) + cell(size) * 2 / 3)


def glyph_height(size):
    return round(5 * cell(size) + cell(size) * 2 / 3)


class Scene:
    def __init__(self):
        self.objects = []

    def add(self, obj, parent=None, hidden=False, visible_bind=False):
        obj.setdefault("parent", -1)
        if parent:
            obj["parent_name"] = parent
            obj.pop("parent")
        if hidden:
            obj["hidden"] = True
        if visible_bind:
            obj["bind"] = obj["name"]
            obj["bind_target"] = "visible"
        self.objects.append(obj)
        return obj


def label(name, x, y, w, size, color, text, charset, align="left", h=None):
    obj = {
        "type": "label", "x": round(x), "y": round(y), "w": round(w),
        "h": round(h if h is not None else size),
        "text": text, "font": FONT, "font_size": size, "fg_color": color,
        "text_align": align, "overflow": "clip", "font_charset": charset,
    }
    if name:
        obj["name"] = name
        obj["bind"] = name
    return obj


def icon(name, glyph, centre_x, top, color, h=ICON_SIZE, size=ICON_SIZE):
    """An icon label whose glyph centre lands on centre_x."""
    scale = size / ICON_SIZE
    obj = label(None, centre_x - ICON_ORIGIN_X * scale, top, size, size, color,
                GLYPH[glyph], GLYPH[glyph], h=h * scale)
    if name:
        obj["name"] = name
    return obj


def touch(obj, events):
    """Invisible button over obj's box: labels are not input targets in GSP."""
    return {"type": "button", "x": obj["x"], "y": obj["y"], "w": obj["w"], "h": obj["h"],
            "bg_color": "#00000000", "press_feedback": False, "events": events}


def calls(*pairs):
    return [{"event": event, "action": "call", "target_name": target, **extra}
            for event, target, extra in pairs]


def arrow(centre_x, centre_y, up, field, parent, scene):
    top = centre_y - (ascent(ICON_SIZE) - ICON_CENTRE_PX)
    obj = icon(None, "up" if up else "down", centre_x, top, ORANGE, h=80)
    arg = {"arg": field * 2 + (1 if up else 0)}
    scene.add(obj, parent)
    scene.add(touch(obj, calls(("click", "adjust", arg), ("long", "adjust_hold", arg),
                               ("release", "adjust_stop", {}), ("cancel", "adjust_stop", {}))),
              parent)


def time_row(scene, parent, prefix, editable):
    """Big HH:MM plus (on the clock view) small seconds. Returns digit centres."""
    pitch = cell(TIME_SIZE)
    half = round(pitch / 2)
    time_columns = 4 * 5 + 1 + 4
    seconds_columns = 2 * 5 + 1
    time_ink = ink_width(time_columns, TIME_SIZE)
    seconds_ink = ink_width(seconds_columns, SECONDS_SIZE)
    group = time_ink + (0 if editable else TIME_SECONDS_GAP + seconds_ink)
    left = (SCREEN - group) // 2
    baseline = TIME_INK_TOP + glyph_height(TIME_SIZE)
    top = baseline - ascent(TIME_SIZE)
    pair_width = round(12 * pitch)          # advance of 2 digits (5 + 1 columns each)

    scene.add(label(f"{prefix}hours", left - half, top, pair_width, TIME_SIZE,
                    WHITE, "--", DIGITS), parent)
    colon = label(None, round(left + 12 * pitch) - half, top, round(2 * pitch),
                  TIME_SIZE, ORANGE, ":", ":")
    scene.add(colon, parent)
    scene.add(label(f"{prefix}minutes", round(left + 14 * pitch) - half, top, pair_width,
                    TIME_SIZE, WHITE, "--", DIGITS), parent)
    if not editable:
        seconds_left = left + time_ink + TIME_SECONDS_GAP
        scene.add(label("seconds", seconds_left - round(cell(SECONDS_SIZE) / 2),
                        baseline - ascent(SECONDS_SIZE),
                        round((seconds_columns + 1) * cell(SECONDS_SIZE)), SECONDS_SIZE,
                        ORANGE, "--", DIGITS), parent)
    hours_centre = left + ink_width(11, TIME_SIZE) / 2
    minutes_centre = left + 14 * pitch + ink_width(11, TIME_SIZE) / 2
    return hours_centre, minutes_centre, TIME_INK_TOP, baseline


def clock_view(scene):
    scene.add({"type": "container", "name": "clock_view", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, visible_bind=True)
    for second in range(60):
        angle = math.radians(second * 6 - 90)
        size = RING_DOT_MAJOR if second % 5 == 0 else RING_DOT
        cx = SCREEN / 2 + RING_RADIUS * math.cos(angle)
        cy = SCREEN / 2 + RING_RADIUS * math.sin(angle)
        scene.add({
            "type": "container", "name": f"ring_{second:02d}",
            "bind": f"ring_{second:02d}", "bind_target": "color",
            "x": round(cx - size / 2), "y": round(cy - size / 2), "w": size, "h": size,
            "radius": size // 2, "bg_color": RING_IDLE,
        }, "clock_view")

    # Radio tower: one label per part and colour; app_clock toggles visibility.
    tower_top = TOWER_TIP_Y - (ascent(ICON_SIZE) - ICON_TIP_PX)
    centre = SCREEN // 2
    for name, glyph, color in (
            ("mast_live", "mast", ORANGE), ("mast_idle", "mast", GREY),
            ("wave1_lit", "wave1", ORANGE), ("wave1_idle", "wave1", WAVE_IDLE),
            ("wave2_lit", "wave2", ORANGE), ("wave2_idle", "wave2", WAVE_IDLE),
            ("tower_cross", "cross", GREY)):
        scene.add(icon(name, glyph, centre, tower_top, color), "clock_view",
                  hidden=name != "mast_idle", visible_bind=True)

    # Tap the tower to ask the time server now. Kept above the digits' hold zone.
    tower = next(o for o in scene.objects if o.get("name") == "mast_idle")
    scene.add(touch({**tower, "h": 90}, calls(("click", "sync_now", {}))), "clock_view")

    time_row(scene, "clock_view", "", editable=False)
    scene.add(label("date", 40, DATE_INK_TOP + glyph_height(DATE_SIZE) - ascent(DATE_SIZE),
                    SCREEN - 80, DATE_SIZE, GREY, "Syncing time",
                    " 0123456789-ADFJMNOSWabceginlmoprtuvy", align="center"), "clock_view")
    # Hold the time digits to open the set screen; one zone covers HH:MM and SS.
    digits = [o for o in scene.objects if o.get("name") in ("hours", "minutes", "seconds")]
    left = min(o["x"] for o in digits)
    top = min(o["y"] for o in digits)
    area = {"x": left, "y": top,
            "w": max(o["x"] + o["w"] for o in digits) - left,
            "h": max(o["y"] + o["h"] for o in digits) - top}
    scene.add(touch(area, calls(("long", "open_set", {}))), "clock_view")
    # Hold the date to choose the time zone.
    date = next(o for o in scene.objects if o.get("name") == "date")
    scene.add(touch(date, calls(("long", "open_zone", {}))), "clock_view")
    # Hint for the Settings drawer, which opens with a pull from the bottom edge.
    hint_top = SWIPE_HINT_CENTRE_Y - (ascent(ICON_SIZE) - ICON_CENTRE_PX)
    scene.add(icon(None, "up", SCREEN / 2, hint_top, GREY, h=80), "clock_view")


def set_view(scene):
    scene.add({"type": "container", "name": "set_view", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, hidden=True, visible_bind=True)
    title_top = 62 + glyph_height(TITLE_SIZE) - ascent(TITLE_SIZE)

    # Step 1: hours and minutes.
    scene.add({"type": "container", "name": "time_edit", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, "set_view", visible_bind=True)
    scene.add(label(None, 40, title_top, SCREEN - 80, TITLE_SIZE, GREY, "Set time",
                    "Set time", align="center"), "time_edit")
    hours_x, minutes_x, ink_top, baseline = time_row(scene, "time_edit", "set_", True)
    for field, centre_x in ((FIELD_HOUR, hours_x), (FIELD_MINUTE, minutes_x)):
        arrow(centre_x, ink_top - 45, True, field, "time_edit", scene)
        arrow(centre_x, baseline + 45, False, field, "time_edit", scene)

    # Step 2: day, month, year as three centred fields.
    scene.add({"type": "container", "name": "date_edit", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, "set_view", hidden=True, visible_bind=True)
    scene.add(label(None, 40, title_top, SCREEN - 80, TITLE_SIZE, GREY, "Set date",
                    "Set date", align="center"), "date_edit")
    pitch = cell(EDIT_DATE_SIZE)
    # Columns of "17 Dec 2026": 2 digits, space (2 cols), 3 letters, space, 4 digits,
    # with one blank column between neighbours.
    widths = [2 * 6 - 1, 3 * 6 - 1, 4 * 6 - 1]
    gap = 1 + 2 + 1
    total = sum(widths) + 2 * gap
    left = (SCREEN - ink_width(total, EDIT_DATE_SIZE)) / 2
    ink_top = 210
    top = ink_top + glyph_height(EDIT_DATE_SIZE) - ascent(EDIT_DATE_SIZE)
    column = 0
    for field, name, width, sample, charset in (
            (FIELD_DAY, "set_day", widths[0], "17", DIGITS),
            (FIELD_MONTH, "set_month", widths[1], "Dec", MONTH_CHARS),
            (FIELD_YEAR, "set_year", widths[2], "2026", DIGITS)):
        centre_x = left + (column + (width - 1) / 2) * pitch + pitch / 3
        box = (width + 3) * pitch
        scene.add(label(name, centre_x - box / 2, top, box, EDIT_DATE_SIZE, WHITE, sample,
                        charset, align="center"), "date_edit")
        arrow(centre_x, ink_top - 40, True, field, "date_edit", scene)
        arrow(centre_x, ink_top + glyph_height(EDIT_DATE_SIZE) + 40, False, field,
              "date_edit", scene)
        column += width + gap

    for glyph, centre_x, color, callback in (("cancel", 190, GREY, "set_cancel"),
                                             ("ok", 290, ORANGE, "set_ok")):
        button_top = 400 - (ascent(ICON_SIZE) - ICON_CENTRE_PX)
        obj = icon(None, glyph, centre_x, button_top, color)
        scene.add(obj, "set_view")
        scene.add(touch(obj, calls(("click", callback, {}))), "set_view")


def zone_view(scene):
    scene.add({"type": "container", "name": "zone_view", "x": 0, "y": 0,
               "w": SCREEN, "h": SCREEN}, hidden=True, visible_bind=True)
    title_top = 62 + glyph_height(TITLE_SIZE) - ascent(TITLE_SIZE)
    scene.add(label(None, 40, title_top, SCREEN - 80, TITLE_SIZE, GREY, "Time zone",
                    "Time zone", align="center"), "zone_view")
    name_ink_top = 190
    name_top = name_ink_top + glyph_height(ZONE_NAME_SIZE) - ascent(ZONE_NAME_SIZE)
    scene.add(label("zone_name", 30, name_top, SCREEN - 60, ZONE_NAME_SIZE, WHITE, "Auto",
                    ZONE_CHARS, align="center"), "zone_view")
    detail_ink_top = name_ink_top + glyph_height(ZONE_NAME_SIZE) + 22
    detail_top = detail_ink_top + glyph_height(ZONE_DETAIL_SIZE) - ascent(ZONE_DETAIL_SIZE)
    # Orange while Auto shows the detected zone, grey for a chosen city.
    # A label binds one property, so each line sits in a container that carries
    # the visibility bind while the label carries the text bind.
    for name, color, hidden in (("zone_detail_auto", ORANGE, False),
                                ("zone_detail", GREY, True)):
        box = f"{name}_box"
        scene.add({"type": "container", "name": box, "x": 0, "y": 0, "w": SCREEN,
                   "h": SCREEN}, "zone_view", hidden=hidden, visible_bind=True)
        scene.add(label(name, 30, detail_top, SCREEN - 60, ZONE_DETAIL_SIZE, color,
                        "Looking up", ZONE_CHARS, align="center"), box)
    arrow(SCREEN / 2, name_ink_top - 45, True, FIELD_ZONE, "zone_view", scene)
    arrow(SCREEN / 2, detail_ink_top + glyph_height(ZONE_DETAIL_SIZE) + 40, False,
          FIELD_ZONE, "zone_view", scene)
    for glyph, centre_x, color, callback in (("cancel", 190, GREY, "zone_cancel"),
                                             ("ok", 290, ORANGE, "zone_ok")):
        button_top = 400 - (ascent(ICON_SIZE) - ICON_CENTRE_PX)
        obj = icon(None, glyph, centre_x, button_top, color)
        scene.add(obj, "zone_view")
        scene.add(touch(obj, calls(("click", callback, {}))), "zone_view")


def settings_drawer(scene):
    """Full-screen drawer pulled up from the bottom edge of the clock face.

    It is a child of clock_view, so it disappears with the set and zone screens,
    and it comes last in the objects array so it paints over the whole face."""
    scene.add({"type": "drawer", "name": "settings", "x": 0, "y": 0, "w": SCREEN,
               "h": SCREEN, "edge": "bottom", "open": False, "bg_color": "#000000"},
              "clock_view")
    title_top = 62 + glyph_height(TITLE_SIZE) - ascent(TITLE_SIZE)
    scene.add(label(None, 40, title_top, SCREEN - 80, TITLE_SIZE, GREY, "Settings",
                    "Settings", align="center"), "settings")
    label_top = (SETTINGS_LABEL_INK_TOP + glyph_height(SETTINGS_LABEL_SIZE)
                 - ascent(SETTINGS_LABEL_SIZE))
    scene.add(label(None, 30, label_top, SCREEN - 60, SETTINGS_LABEL_SIZE, WHITE,
                    "Auto-rotate", "Auto-rotate", align="center"), "settings")

    # One icon and one caption per state; app_clock shows the matching pair.
    scale = SWITCH_SIZE / ICON_SIZE
    switch_top = SWITCH_CENTRE_Y - (ascent(ICON_SIZE) - ICON_CENTRE_PX) * scale
    caption_top = (SETTINGS_CAPTION_INK_TOP + glyph_height(SETTINGS_CAPTION_SIZE)
                   - ascent(SETTINGS_CAPTION_SIZE))
    for state, color, text, hidden in (("on", ORANGE, "Top stays on top", False),
                                       ("off", GREY, "Fixed upright", True)):
        scene.add(icon(f"rotate_{state}", f"switch_{state}", SCREEN / 2, switch_top, color,
                       size=SWITCH_SIZE), "settings", hidden=hidden, visible_bind=True)
        caption = label(None, 30, caption_top, SCREEN - 60, SETTINGS_CAPTION_SIZE, color,
                        text, CAPTION_CHARS, align="center")
        caption["name"] = f"rotate_{state}_caption"
        scene.add(caption, "settings", hidden=hidden, visible_bind=True)
    switch_area = {"x": round(SCREEN / 2 - 90), "y": round(SWITCH_CENTRE_Y - 50),
                   "w": 180, "h": 100}
    scene.add(touch(switch_area, calls(("click", "rotate_toggle", {}))), "settings")

    button_top = 400 - (ascent(ICON_SIZE) - ICON_CENTRE_PX)
    done = icon(None, "ok", SCREEN / 2, button_top, ORANGE)
    scene.add(done, "settings")
    scene.add(touch(done, [{"event": "click", "action": "drawer_close",
                            "target_name": "settings", "animated": True}]), "settings")


def main(output):
    scene = Scene()
    scene.add({"type": "container", "x": 0, "y": 0, "w": SCREEN, "h": SCREEN,
               "bg_color": "#000000"})
    clock_view(scene)
    set_view(scene)
    zone_view(scene)
    settings_drawer(scene)
    document = {
        "screen": "clock", "w": SCREEN, "h": SCREEN, "screen_bg": "#000000",
        "font": FONT, "default_font_size": DATE_SIZE, "swipe": False,
        "objects": scene.objects,
    }
    with open(output, "w", encoding="utf-8") as fh:
        json.dump(document, fh, indent=1)
        fh.write("\n")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
