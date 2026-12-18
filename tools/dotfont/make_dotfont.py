#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate MosaicoDots.ttf, a dot-matrix font in the style of the boot splash.

The boot splash (mosaico-tools/bootloader_components/main/mosaico_boot_splash.c)
draws 5x6 glyphs from round dots: 4 px dots on a 6 px pitch. This font keeps
that geometry so it scales with GSP's font_size:

* one grid cell is 1/10 of the em, so the dot pitch in pixels is font_size / 10;
* a dot is 2/3 of a cell wide (4 of 6 px, as on the splash);
* glyphs are 6 rows tall and sit on the baseline; half a cell of spacing on
  each side keeps labels optically centred.

Requires fontTools (pip install fonttools). Usage:
    python3 make_dotfont.py ../../components/app_clock/ui/fonts/MosaicoDots.ttf
"""

import math
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

UNITS_PER_EM = 1000
CELL = 100                       # one grid cell = em / 10
DOT = CELL * 2 // 3              # splash ratio 4 px dot / 6 px pitch
ROWS = 6
ASCENT = 800
DESCENT = 200
CIRCLE_SEGMENTS = 8

# Rows top to bottom; bit 4 is the leftmost column of a 5-column glyph.
# Letters marked "splash" are copied unchanged from the boot splash font.
GLYPHS = {
    "0": [0x0E, 0x11, 0x13, 0x19, 0x11, 0x0E],
    "1": [0x04, 0x0C, 0x04, 0x04, 0x04, 0x0E],
    "2": [0x0E, 0x11, 0x02, 0x04, 0x08, 0x1F],
    "3": [0x1E, 0x01, 0x0E, 0x01, 0x01, 0x1E],
    "4": [0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02],
    "5": [0x1F, 0x10, 0x1E, 0x01, 0x11, 0x0E],
    "6": [0x0E, 0x10, 0x1E, 0x11, 0x11, 0x0E],
    "7": [0x1F, 0x01, 0x02, 0x04, 0x08, 0x08],
    "8": [0x0E, 0x11, 0x0E, 0x11, 0x11, 0x0E],
    "9": [0x0E, 0x11, 0x11, 0x0F, 0x01, 0x0E],
    "-": [0x00, 0x00, 0x0E, 0x00, 0x00, 0x00],
    "?": [0x0E, 0x11, 0x02, 0x04, 0x00, 0x04],  # fallback glyph GSP requires
    "A": [0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11],
    "D": [0x1E, 0x11, 0x11, 0x11, 0x11, 0x1E],
    "F": [0x1F, 0x10, 0x1E, 0x10, 0x10, 0x10],
    "J": [0x07, 0x02, 0x02, 0x02, 0x12, 0x0C],
    "M": [0x11, 0x1B, 0x15, 0x15, 0x11, 0x11],  # splash
    "N": [0x11, 0x19, 0x15, 0x13, 0x11, 0x11],
    "O": [0x0E, 0x11, 0x11, 0x11, 0x11, 0x0E],
    "S": [0x0F, 0x10, 0x0E, 0x01, 0x01, 0x1E],
    "W": [0x11, 0x11, 0x11, 0x15, 0x15, 0x0A],
    "a": [0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0D],  # splash
    "b": [0x10, 0x16, 0x19, 0x11, 0x11, 0x1E],  # splash
    "c": [0x00, 0x0E, 0x10, 0x10, 0x10, 0x0E],
    "d": [0x01, 0x0F, 0x11, 0x11, 0x13, 0x0D],  # splash
    "e": [0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0F],  # splash
    "g": [0x00, 0x0F, 0x11, 0x0F, 0x01, 0x0E],
    "i": [0x04, 0x00, 0x1C, 0x04, 0x04, 0x1F],  # splash
    "l": [0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E],
    "m": [0x00, 0x1A, 0x15, 0x15, 0x15, 0x11],
    "n": [0x00, 0x16, 0x19, 0x11, 0x11, 0x11],  # splash
    "o": [0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E],  # splash
    "p": [0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10],
    "r": [0x00, 0x16, 0x19, 0x10, 0x10, 0x10],
    "t": [0x08, 0x1C, 0x08, 0x08, 0x09, 0x06],
    "u": [0x00, 0x11, 0x11, 0x11, 0x13, 0x0D],
    "v": [0x00, 0x11, 0x11, 0x11, 0x0A, 0x04],
    "y": [0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E],
    # Full alphabet for time-zone city names, drawn in the splash's 5x6 style.
    "B": [0x1E, 0x11, 0x1E, 0x11, 0x11, 0x1E],
    "C": [0x0E, 0x11, 0x10, 0x10, 0x11, 0x0E],
    "E": [0x1F, 0x10, 0x1E, 0x10, 0x10, 0x1F],
    "G": [0x0E, 0x10, 0x10, 0x13, 0x11, 0x0F],
    "H": [0x11, 0x11, 0x1F, 0x11, 0x11, 0x11],
    "I": [0x0E, 0x04, 0x04, 0x04, 0x04, 0x0E],
    "K": [0x11, 0x12, 0x18, 0x14, 0x12, 0x11],
    "L": [0x10, 0x10, 0x10, 0x10, 0x10, 0x1F],
    "P": [0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10],
    "Q": [0x0E, 0x11, 0x11, 0x15, 0x12, 0x0D],
    "R": [0x1E, 0x11, 0x11, 0x1E, 0x12, 0x11],
    "T": [0x1F, 0x04, 0x04, 0x04, 0x04, 0x04],
    "U": [0x11, 0x11, 0x11, 0x11, 0x11, 0x0E],
    "V": [0x11, 0x11, 0x11, 0x11, 0x0A, 0x04],
    "X": [0x11, 0x0A, 0x04, 0x04, 0x0A, 0x11],
    "Y": [0x11, 0x11, 0x0A, 0x04, 0x04, 0x04],
    "Z": [0x1F, 0x02, 0x04, 0x08, 0x10, 0x1F],
    "f": [0x06, 0x08, 0x1E, 0x08, 0x08, 0x08],
    "h": [0x10, 0x10, 0x1E, 0x11, 0x11, 0x11],
    "j": [0x01, 0x00, 0x03, 0x01, 0x11, 0x0E],
    "k": [0x10, 0x12, 0x14, 0x18, 0x14, 0x12],
    "q": [0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01],
    "s": [0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E],
    "w": [0x00, 0x11, 0x11, 0x15, 0x15, 0x0A],
    "x": [0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11],
    "z": [0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F],
    "+": [0x00, 0x04, 0x0E, 0x04, 0x00, 0x00],
}
# One-column colon: dots on rows 1 and 4, as in the confirmed mockup.
NARROW_ROWS = {":": [1, 4]}
SPACE_COLUMNS = 2


def glyph_name(char):
    names = {":": "colon", "-": "hyphen", "?": "question", " ": "space"}
    if char in names:
        return names[char]
    if char.isdigit():
        return "digit" + char
    return char if char.isupper() else char + ".lc"


def add_dot(pen, cx, cy, radius=DOT / 2):
    """Closed quadratic circle; TrueType outlines are quadratic-only."""
    step = 2 * math.pi / CIRCLE_SEGMENTS
    control = radius / math.cos(step / 2)
    pen.moveTo((round(cx + radius), round(cy)))
    for i in range(CIRCLE_SEGMENTS):
        mid = step * (i + 0.5)
        end = step * (i + 1)
        pen.qCurveTo(
            (round(cx + control * math.cos(mid)), round(cy + control * math.sin(mid))),
            (round(cx + radius * math.cos(end)), round(cy + radius * math.sin(end))),
        )
    pen.closePath()


def dot_centre(column, row):
    # Half a cell of side bearing, rows counted down from the cap line.
    x = CELL // 2 + column * CELL + DOT / 2
    y = (ROWS - 1 - row) * CELL + DOT / 2
    return x, y


def build_glyph(rows, columns, row_index=None):
    pen = TTGlyphPen(None)
    for i, bits in enumerate(rows):
        row = row_index[i] if row_index else i
        for column in range(columns):
            if bits & (1 << (columns - 1 - column)):
                add_dot(pen, *dot_centre(column, row))
    return pen.glyph(), (columns + 1) * CELL


# Icons at private-use codepoints, designed in pixels at font_size 100
# (1 px = 10 font units), x from the glyph origin, y up from the baseline.
# They share one frame, so tower parts placed at the same spot line up.
ICON_ADVANCE_PX = 100
TOWER_X, TOWER_TIP_Y, TOWER_PITCH, ICON_DOT_R = 50, 53, 8, 2.6
WAVE_ANGLES = (-40, -20, 0, 20, 40)
WAVE_INNER_R, WAVE_OUTER_R = 20, 34
BUTTON_CENTRE_Y, BUTTON_RING_R, BUTTON_RING_DOTS = 40, 30, 28


def tower_mast():
    dots = [(TOWER_X, TOWER_TIP_Y - k * TOWER_PITCH) for k in range(8)]
    for k in (1, 2):
        y = TOWER_TIP_Y - (5 + k) * TOWER_PITCH
        dots += [(TOWER_X - k * TOWER_PITCH * 0.8, y), (TOWER_X + k * TOWER_PITCH * 0.8, y)]
    return [(x, y, ICON_DOT_R) for x, y in dots]


def tower_waves(radius):
    dots = []
    for degrees in WAVE_ANGLES:
        a = math.radians(degrees)
        dx, dy = radius * math.cos(a), radius * math.sin(a)
        dots += [(TOWER_X + dx, TOWER_TIP_Y + dy, ICON_DOT_R),
                 (TOWER_X - dx, TOWER_TIP_Y + dy, ICON_DOT_R)]
    return dots


def tower_cross():
    p = TOWER_PITCH
    return [(TOWER_X + 38 + k * p, TOWER_TIP_Y + s * k * p, ICON_DOT_R)
            for k in (-1, 0, 1) for s in (1, -1)]


def chevron(up):
    p, rows = 7, ([1, 3, 5] if up else [5, 3, 1])
    centre_y = 40
    return [(50 + (k - (n - 1) / 2) * p, centre_y + (1 - i) * p, ICON_DOT_R)
            for i, n in enumerate(rows) for k in range(n)]


def button_ring():
    return [(50 + BUTTON_RING_R * math.cos(2 * math.pi * i / BUTTON_RING_DOTS),
             BUTTON_CENTRE_Y + BUTTON_RING_R * math.sin(2 * math.pi * i / BUTTON_RING_DOTS), 1.6)
            for i in range(BUTTON_RING_DOTS)]


def button_cancel():
    p = 6
    return button_ring() + [(50 + k * p, BUTTON_CENTRE_Y + s * k * p, 2.4)
                            for k in (-2, -1, 0, 1, 2) for s in (1, -1) if k or s == 1]


def button_ok():
    p, y = 6, BUTTON_CENTRE_Y
    short = [(50 + k * p, y - (k + 1) * p + 2 * p, 2.4) for k in (-3, -2, -1)]
    long_ = [(50 + k * p, y - 1 * p + k * p + p, 2.4) for k in (0, 1, 2, 3)]
    return button_ring() + short + long_


SWITCH_W, SWITCH_H, SWITCH_PITCH = 90, 42, 6.2
SWITCH_KNOB_R = 13


def switch(on):
    """Dotted stadium switch: outline ring, filled knob right (on) or left (off)."""
    rad = SWITCH_H / 2
    straight = SWITCH_W - SWITCH_H
    left, right = 50 - straight / 2, 50 + straight / 2
    perimeter = 2 * straight + 2 * math.pi * rad
    count = round(perimeter / SWITCH_PITCH)
    dots = []
    for i in range(count):
        p = i * perimeter / count
        if p < straight:
            x, y = left + p, BUTTON_CENTRE_Y + rad
        elif p < straight + math.pi * rad:
            a = math.pi / 2 - (p - straight) / rad
            x, y = right + rad * math.cos(a), BUTTON_CENTRE_Y + rad * math.sin(a)
        elif p < 2 * straight + math.pi * rad:
            x, y = right - (p - straight - math.pi * rad), BUTTON_CENTRE_Y - rad
        else:
            a = -math.pi / 2 - (p - 2 * straight - math.pi * rad) / rad
            x, y = left + rad * math.cos(a), BUTTON_CENTRE_Y + rad * math.sin(a)
        dots.append((x, y, 1.6))
    knob_x = right if on else left
    step = 6
    for row in range(-2, 3):
        for column in range(-2, 3):
            if row * row + column * column <= 5:
                dots.append((knob_x + column * step, BUTTON_CENTRE_Y + row * step, 2.4))
    return dots


ICONS = {
    0xE000: ("tower.mast", tower_mast),
    0xE001: ("tower.wave1", lambda: tower_waves(WAVE_INNER_R)),
    0xE002: ("tower.wave2", lambda: tower_waves(WAVE_OUTER_R)),
    0xE003: ("tower.cross", tower_cross),
    0xE004: ("chevron.up", lambda: chevron(True)),
    0xE005: ("chevron.down", lambda: chevron(False)),
    0xE006: ("button.cancel", button_cancel),
    0xE007: ("button.ok", button_ok),
    0xE008: ("switch.on", lambda: switch(True)),
    0xE009: ("switch.off", lambda: switch(False)),
}


def build_icon(dots):
    pen = TTGlyphPen(None)
    scale = UNITS_PER_EM / 100          # units per px at font_size 100
    for x, y, r in dots:
        add_dot(pen, x * scale, y * scale, r * scale)
    return pen.glyph(), round(ICON_ADVANCE_PX * scale)


def main(output):
    order = [".notdef", "space"]
    glyphs = {".notdef": TTGlyphPen(None).glyph(), "space": TTGlyphPen(None).glyph()}
    metrics = {".notdef": (CELL * 6, 0), "space": (CELL * (SPACE_COLUMNS + 1), 0)}
    cmap = {ord(" "): "space"}

    for char, rows in list(GLYPHS.items()) + [(c, None) for c in NARROW_ROWS]:
        name = glyph_name(char)
        if char in NARROW_ROWS:
            glyph, advance = build_glyph([1] * len(NARROW_ROWS[char]), 1, NARROW_ROWS[char])
        else:
            glyph, advance = build_glyph(rows, 5)
        glyph.recalcBounds(None)
        order.append(name)
        glyphs[name] = glyph
        metrics[name] = (advance, getattr(glyph, "xMin", 0))
        cmap[ord(char)] = name

    for codepoint, (name, make) in ICONS.items():
        glyph, advance = build_icon(make())
        glyph.recalcBounds(None)
        order.append(name)
        glyphs[name] = glyph
        metrics[name] = (advance, getattr(glyph, "xMin", 0))
        cmap[codepoint] = name

    fb = FontBuilder(UNITS_PER_EM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=ASCENT, descent=-DESCENT)
    fb.setupNameTable({"familyName": "Mosaico Dots", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=ASCENT, sTypoDescender=-DESCENT, sTypoLineGap=0,
                usWinAscent=ASCENT, usWinDescent=DESCENT)
    fb.setupPost()
    fb.save(output)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
