#!/usr/bin/env python3
"""Draw GasPipe's Akai MIDImix overlay and manual (needs pycairo).

Usage: scripts/generate-gaspipe-manual.py [--output-dir DIR]

Writes gaspipe-overlay.pdf (A4 landscape, 1:1, to print, cut out and lay on the desk) and gaspipe-manual.pdf.
Control names, ranges, defaults, button captions and patch names are read from the plugin's source, so rerun this
after changing any of them.
"""
import argparse
import math
import re
from pathlib import Path

import cairo

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugins" / "gaspipe"

# ── The desk, in millimetres ─────────────────────────────────────────────────────────────────────────────────
# WIDTH and HEIGHT are a retailer's figures. EVERYTHING ELSE HERE IS AN ESTIMATE that nobody has checked against a
# real MIDImix. To correct it, measure the six marked distances with a ruler, edit, and rerun.
VERIFIED = False                 # set True once the numbers below come from a ruler
WIDTH, HEIGHT = 239.0, 201.0
FIRST_COLUMN = 19.0              # A  left edge to the centre of the first knob column
COLUMN_PITCH = 25.0              # B  centre to centre of neighbouring columns
FIRST_KNOB_ROW = 21.0            # C  top edge to the centre of the first knob row
KNOB_PITCH = 23.0                # D  centre to centre of neighbouring knob rows
FADER_TOP, FADER_LENGTH = 121.0, 66.0   # E  top edge to the top of the fader slot, and the slot's length
MASTER_FROM_RIGHT = 20.0         # F  right edge to the centre of the master fader
KNOB_HOLE, BUTTON_W, BUTTON_H, FADER_HOLE = 14.0, 12.0, 6.5, 7.0
MUTE_Y, REC_Y = 87.0, 103.0
BANK_LEFT_Y, BANK_RIGHT_Y, SOLO_Y = 44.0, 64.0, 87.0

# ── Names from the source ────────────────────────────────────────────────────────────────────────────────────
params = (PLUGIN / "include/gaspipe_params.hpp").read_text()
words = (PLUGIN / "src/gaspipe_text.cpp").read_text()
patch_source = (PLUGIN / "src/gaspipe_patches.cpp").read_text()


def number(s):
    s = s.strip().rstrip("f")
    return 29.0 if "kDestCount" in s else float(s)


def specs(name):
    block = params[params.index(name):]
    block = block[:block.index("}};")]
    found = re.findall(r'\{"([^"]*)", "([^"]*)", "([^"]*)", "([^"]*)", ([^,]+), ([^,]+), ([^,]+), Curve::(\w+)\}', block)
    return [dict(label=a, name=b, symbol=c, unit=d, low=number(e), high=number(f), default=number(g), curve=h)
            for a, b, c, d, e, f, g, h in found]


def strings(text, name):
    block = text[text.index(name):]
    block = block[block.index("{{") + 2:]
    return re.findall(r'"([^"]*)"', block[:block.index("}}")])


PIPE, LFO, GLOBAL = specs("kPipeSpecs {{"), specs("kLfoSpecs {{"), specs("kGlobalSpecs {{")
assert len(PIPE) == 27 and len(LFO) == 8 and len(GLOBAL) == 46, "gaspipe_params.hpp has changed shape"
PIPE_COLUMNS, SPACE_COLUMNS = strings(params, "kPipeColumnNames"), strings(params, "kSpaceColumnNames")
MOUTHS, SHAPES, VOICES = strings(params, "kMouthNames"), strings(params, "kTopologyNames"), strings(params, "kVoiceModeNames")
MUTE, MUTE_SOLO, FADERS = strings(words, "8> plain"), strings(words, "8> held"), strings(words, "9> names")
PATCHES = re.findall(r'\{"([^"]+)", "([^"]+)"\}', patch_source[patch_source.index("kInfo"):patch_source.index("class Editor")])
assert len(PATCHES) == 16 and len(FADERS) == 9 and len(MUTE) == 8
REC_PIPE = [f"Edit {i}" for i in range(1, 5)] + MOUTHS
REC_MOTION = [f"Sync {i}" for i in range(1, 5)] + [f"Retrig {i}" for i in range(1, 5)]
REC_SPACE = SHAPES + VOICES + ["Legato"]
REC_SOLO = [f"Scene {i}" for i in range(1, 5)] + [f"Store {i}" for i in range(1, 5)]


def knob(page, column, row):
    if page == "PIPE":
        return PIPE[column * 3 + row]["label"]
    if page == "SPACE":
        return GLOBAL[column * 3 + row]["label"]
    return LFO[(0 if column < 4 else 3) + row]["label"]


def column_name(page, column):
    if page == "PIPE":
        return PIPE_COLUMNS[column]
    if page == "SPACE":
        return SPACE_COLUMNS[column]
    return f"LFO {column % 4 + 1}" + ("" if column < 4 else " TO")


# ── Drawing ──────────────────────────────────────────────────────────────────────────────────────────────────
MM = 72 / 25.4
INK, GREY, PALE = "#1b242c", "#5a6670", "#eef1f3"
PAGES = {"PIPE": "#b0560c", "MOTION": "#6b4fa0", "SPACE": "#1c6a94"}
RED = "#b83227"
c = None


def colour(h):
    c.set_source_rgb(*(int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)))


def font(size, bold=False):
    c.select_font_face("Liberation Sans", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD if bold else cairo.FONT_WEIGHT_NORMAL)
    c.set_font_size(size)


def text(x, y, s, size=9.0, col=INK, bold=False, align="l", fit=None):
    font(size, bold)
    w = c.text_extents(s).x_advance
    if fit and w > fit:
        size *= fit / w
        font(size, bold)
        w = fit
    colour(col)
    c.move_to(x - {"l": 0, "c": w / 2, "r": w}[align], y)
    c.show_text(s)


def para(x, y, width, s, size=9.5, col=INK, lead=1.34):
    """Wrapped text; **word** is bold. Returns the next baseline."""
    colour(col)
    cx, space = x, False
    for i, part in enumerate(s.split("**")):
        for j, w in enumerate(part.split(" ")):
            space = space or j > 0
            if not w:   # a space next to a bold marker belongs to the next word
                continue
            font(size, i % 2 == 1)
            gap = size * 0.278 if space and cx > x else 0
            adv = c.text_extents(w).x_advance
            if space and cx + gap + adv > x + width:
                cx, gap = x, 0
                y += size * lead
            c.move_to(cx + gap, y)
            c.show_text(w)
            cx += gap + adv
            space = False
    return y + size * lead


def line(x1, y1, x2, y2, col=INK, w=0.5, dash=()):
    colour(col)
    c.set_line_width(w)
    c.set_dash(dash)
    c.move_to(x1, y1)
    c.line_to(x2, y2)
    c.stroke()
    c.set_dash([])


def box(x, y, w, h, col=INK, line_w=0.6, r=2.0, fill=None, dash=()):
    c.new_path()
    for a, (px, py) in enumerate([(x + w - r, y + r), (x + w - r, y + h - r), (x + r, y + h - r), (x + r, y + r)]):
        c.arc(px, py, r, (a - 1) * math.pi / 2, a * math.pi / 2)
    c.close_path()
    if fill:
        colour(fill)
        c.fill_preserve()
    colour(col)
    c.set_line_width(line_w)
    c.set_dash(dash)
    c.stroke()
    c.set_dash([])


def ring(x, y, r, col=INK, w=0.6):
    c.new_path()
    c.arc(x, y, r, 0, 2 * math.pi)
    colour(col)
    c.set_line_width(w)
    c.stroke()


# ── Overlay ──────────────────────────────────────────────────────────────────────────────────────────────────
def desk(x0, y0, scale, pages, sizes=1.0):
    """The MIDImix face with its labels. x0, y0 in points; scale is points per millimetre."""
    mm = lambda v: v * scale
    X = lambda v: x0 + v * scale
    Y = lambda v: y0 + v * scale
    pt = lambda v: v * scale / MM * sizes
    combined = len(pages) > 1
    cell = mm(COLUMN_PITCH - 1.5)
    box(x0, y0, mm(WIDTH), mm(HEIGHT), INK, 0.8, mm(3))

    for col in range(8):
        cx = FIRST_COLUMN + COLUMN_PITCH * col
        if col:
            line(X(cx - COLUMN_PITCH / 2), Y(4), X(cx - COLUMN_PITCH / 2), Y(HEIGHT - 4), "#b9c2c8", 0.4)
        top = FIRST_KNOB_ROW - KNOB_HOLE / 2
        if combined:
            for i, p in enumerate(pages):
                text(X(cx), Y(top - 7.6 + 2.3 * i), column_name(p, col), pt(5.4), PAGES[p], True, "c", cell)
        else:
            text(X(cx), Y(top - 5.2), column_name(pages[0], col), pt(8), PAGES[pages[0]], True, "c", cell)
        for row in range(3):
            ky = FIRST_KNOB_ROW + KNOB_PITCH * row
            ring(X(cx), Y(ky), mm(KNOB_HOLE / 2))
            under = ky + KNOB_HOLE / 2
            if combined:
                for i, p in enumerate(pages):
                    text(X(cx), Y(under + 2.6 + 2.45 * i), knob(p, col, row), pt(6.2), PAGES[p], True, "c", cell)
            else:
                text(X(cx), Y(under + 4.6), knob(pages[0], col, row), pt(8.6), INK, True, "c", cell)
        for y in (MUTE_Y, REC_Y):
            box(X(cx - BUTTON_W / 2), Y(y - BUTTON_H / 2), mm(BUTTON_W), mm(BUTTON_H), r=mm(1))
        under = MUTE_Y + BUTTON_H / 2
        text(X(cx), Y(under + 3.2), MUTE[col], pt(7.4), INK, True, "c", cell)
        text(X(cx), Y(under + 6.2), MUTE_SOLO[col], pt(6.4), RED, False, "c", cell)
        under = REC_Y + BUTTON_H / 2
        rows = [({"PIPE": REC_PIPE, "MOTION": REC_MOTION, "SPACE": REC_SPACE}[p][col], PAGES[p] if combined else INK) for p in pages]
        for i, (s, colr) in enumerate(rows + [(REC_SOLO[col], RED)]):
            size, step = (6.0, 2.45) if combined else (7.2, 3.1)
            text(X(cx), Y(under + 2.7 + step * i), s, pt(size), colr, colr != RED, "c", cell)
        slot(X(cx), Y, mm, FADERS[col], pt)

    mx = WIDTH - MASTER_FROM_RIGHT
    line(X(mx - COLUMN_PITCH / 2), Y(4), X(mx - COLUMN_PITCH / 2), Y(HEIGHT - 4), "#b9c2c8", 0.4)
    text(X(mx), Y(9), "GASPIPE", pt(10), INK, True, "c", cell)
    text(X(mx), Y(13), " / ".join(pages) if not combined else "all pages", pt(6), GREY, False, "c", cell)
    ring(X(mx), Y(FIRST_KNOB_ROW + 4), mm(3.5))
    text(X(mx), Y(FIRST_KNOB_ROW + 11.2), "SEND ALL", pt(6.4), INK, True, "c", cell)
    for y, name, what in ((BANK_LEFT_Y, "MOTION page", "MOTION"), (BANK_RIGHT_Y, "SPACE page", "SPACE")):
        box(X(mx - BUTTON_W / 2), Y(y - BUTTON_H / 2), mm(BUTTON_W), mm(BUTTON_H), r=mm(1))
        text(X(mx), Y(y + BUTTON_H / 2 + 3.2), name, pt(6.8), PAGES[what], True, "c", cell)
    box(X(mx - BUTTON_W / 2), Y(SOLO_Y - BUTTON_H / 2), mm(BUTTON_W), mm(BUTTON_H), r=mm(1))
    text(X(mx), Y(SOLO_Y + BUTTON_H / 2 + 3.2), "HOLD for", pt(6.4), INK, True, "c", cell)
    text(X(mx), Y(SOLO_Y + BUTTON_H / 2 + 6.0), "red names", pt(6.4), RED, True, "c", cell)
    text(X(mx), Y(SOLO_Y + BUTTON_H / 2 + 8.8), "and no pickup", pt(5.6), GREY, False, "c", cell)
    slot(X(mx), Y, mm, FADERS[8], pt)


def slot(x, Y, mm, name, pt):
    box(x - mm(FADER_HOLE / 2), Y(FADER_TOP), mm(FADER_HOLE), mm(FADER_LENGTH), r=mm(1.5))
    text(x, Y(FADER_TOP + FADER_LENGTH + 6), name, pt(8.4), INK, True, "c", mm(COLUMN_PITCH - 1.5))


def overlay(path):
    global c
    w, h = 297 * MM, 210 * MM
    surface = cairo.PDFSurface(str(path), w, h)
    surface.set_metadata(cairo.PDFMetadata.TITLE, "GasPipe overlay for the Akai MIDImix")
    c = cairo.Context(surface)
    x0, y0 = 6 * MM, 4.5 * MM
    sheets = [("All pages", ["PIPE", "MOTION", "SPACE"]), ("PIPE page", ["PIPE"]), ("MOTION page", ["MOTION"]), ("SPACE page", ["SPACE"])]
    for number_, (title, pages) in enumerate(sheets, 1):
        desk(x0, y0, MM, pages)
        side(number_, len(sheets) + 1, title)
        c.show_page()
    fit_sheet(x0, y0, len(sheets) + 1)
    surface.finish()


def side(number_, total, title):
    x = 251 * MM
    width = 40 * MM
    text(x, 12 * MM, "GasPipe overlay", 11, INK, True)
    text(x, 17 * MM, f"{title}  ({number_}/{total})", 9, GREY)
    y = para(x, 25 * MM, width, "Print on A4 landscape at **100 %** (\"actual size\", not \"fit\"). Cut along the outline, then cut out the circles, buttons and slots.", 8)
    y = para(x, y + 4, width, "Pull the knob and fader caps off, or cut a slit to each hole, to lay it on the desk.", 8)
    if not VERIFIED:
        y = para(x, y + 6, width, "**Control positions are estimates.** They have not been checked against a real MIDImix. Try the plain paper sheet 5 before you cut anything good.", 8, RED)
    if title == "All pages":
        y += 8
        for p in PAGES:
            box(x, y - 6, 7, 7, PAGES[p], 0.5, 1, PAGES[p])
            text(x + 11, y, f"{p} page", 8, PAGES[p], True)
            y += 12
        box(x, y - 6, 7, 7, RED, 0.5, 1, RED)
        text(x + 11, y, "with SOLO held", 8, RED, True)
    check_bar(x + 4 * MM, 96 * MM)


def check_bar(x, y):
    line(x, y, x, y + 100 * MM, INK, 1)
    for i in range(11):
        half = 3 if i % 5 == 0 else 1.6
        line(x - half * MM, y + i * 10 * MM, x + half * MM, y + i * 10 * MM, INK, 0.8)
    text(x + 5 * MM, y + 48 * MM, "This bar must measure", 8, INK, True)
    text(x + 5 * MM, y + 52 * MM, "exactly 100 mm.", 8, INK, True)


def dimension(x1, y1, x2, y2, name, value, at=None):
    line(x1, y1, x2, y2, RED, 0.9)
    horizontal = abs(y1 - y2) < 0.1
    for x, y in ((x1, y1), (x2, y2)):
        line(x - (0 if horizontal else 4), y - (4 if horizontal else 0), x + (0 if horizontal else 4), y + (4 if horizontal else 0), RED, 0.9)
    label = f"{name}  {value:g} mm"
    if horizontal:
        text((x1 + x2) / 2, y1 - 3.5, label, 8, RED, True, "c")
    else:
        text(x1 + 5, (y1 + y2) / 2 + 3 if at is None else at, label, 8, RED, True)


def fit_sheet(x0, y0, total):
    X = lambda v: x0 + v * MM
    Y = lambda v: y0 + v * MM
    box(x0, y0, WIDTH * MM, HEIGHT * MM, INK, 0.8, 3 * MM)
    columns = [FIRST_COLUMN + COLUMN_PITCH * i for i in range(8)]
    master = WIDTH - MASTER_FROM_RIGHT
    for cx in columns:
        for row in range(3):
            y = FIRST_KNOB_ROW + KNOB_PITCH * row
            ring(X(cx), Y(y), KNOB_HOLE / 2 * MM, GREY, 0.4)
            line(X(cx - 2), Y(y), X(cx + 2), Y(y), GREY, 0.4)
            line(X(cx), Y(y - 2), X(cx), Y(y + 2), GREY, 0.4)
        for y in (MUTE_Y, REC_Y):
            box(X(cx - BUTTON_W / 2), Y(y - BUTTON_H / 2), BUTTON_W * MM, BUTTON_H * MM, GREY, 0.4)
    for cx in columns + [master]:
        box(X(cx - FADER_HOLE / 2), Y(FADER_TOP), FADER_HOLE * MM, FADER_LENGTH * MM, GREY, 0.4)
        line(X(cx), Y(FADER_TOP), X(cx), Y(FADER_TOP + FADER_LENGTH), GREY, 0.3, (2, 2))
    for y in (BANK_LEFT_Y, BANK_RIGHT_Y, SOLO_Y):
        box(X(master - BUTTON_W / 2), Y(y - BUTTON_H / 2), BUTTON_W * MM, BUTTON_H * MM, GREY, 0.4)
    dimension(X(0), Y(33), X(FIRST_COLUMN), Y(33), "A", FIRST_COLUMN)
    dimension(X(columns[1]), Y(33), X(columns[2]), Y(33), "B", COLUMN_PITCH)
    dimension(X(columns[3] + 9), Y(0), X(columns[3] + 9), Y(FIRST_KNOB_ROW), "C", FIRST_KNOB_ROW)
    dimension(X(columns[5] + 9), Y(FIRST_KNOB_ROW), X(columns[5] + 9), Y(FIRST_KNOB_ROW + KNOB_PITCH), "D", KNOB_PITCH)
    dimension(X(columns[0] + 9), Y(0), X(columns[0] + 9), Y(FADER_TOP), "E", FADER_TOP, Y(FADER_TOP - 5))
    dimension(X(columns[0] + 9), Y(FADER_TOP), X(columns[0] + 9), Y(FADER_TOP + FADER_LENGTH), "slot", FADER_LENGTH, Y(FADER_TOP + FADER_LENGTH + 4))
    dimension(X(master), Y(196), X(WIDTH), Y(196), "F", MASTER_FROM_RIGHT)
    x, width = 251 * MM, 40 * MM
    text(x, 12 * MM, "Fit test", 11, INK, True)
    text(x, 17 * MM, f"({total}/{total})", 9, GREY)
    y = para(x, 25 * MM, width, "Print this one first, on plain paper, at 100 %. Hold it against the MIDImix, or measure the red distances A to F and the fader slot with a ruler.", 8)
    y = para(x, y + 4, width, "Put your numbers at the top of the manual's script, **generate- gaspipe-manual.py**, and run it again. All five sheets follow.", 8)
    if not VERIFIED:
        para(x, y + 4, width, "Only the outline, 239 x 201 mm, comes from a published figure. The rest is estimated.", 8, RED)
    check_bar(x + 4 * MM, 96 * MM)
    c.show_page()


# ── Manual ───────────────────────────────────────────────────────────────────────────────────────────────────
W, H, M = 595.276, 841.89, 40
R = W - M
pages_drawn = 0


def heading(y, s, col=INK, x=M, w=None):
    text(x, y, s, 13, col, True)
    line(x, y + 5, x + (w or R - M), y + 5, col, 1)
    return y + 21


def footer():
    global pages_drawn
    pages_drawn += 1
    text(M, H - 24, "GasPipe manual", 8, GREY)
    text(R, H - 24, str(pages_drawn), 8, GREY, align="r")
    c.show_page()


def bullets(y, items, x=M, width=None, size=9.5):
    width = width or R - M
    for item in items:
        colour(INK)
        c.new_path()
        c.arc(x + 3, y - 3, 1.5, 0, 2 * math.pi)
        c.fill()
        y = para(x + 11, y, width - 11, item, size) + 2.5
    return y


def shown(s, value):
    unit = s["unit"]
    if s["curve"] == "Integer" and not unit:
        return f"{value:g}"
    if unit == "ms" and value >= 1000:
        return f"{value / 1000:g} s"
    if unit == "Hz" and value >= 1000:
        return f"{value / 1000:g} kHz"
    if unit:
        return f"{value:g} {unit}"
    return f"{round(value * 100)} %"


def control_table(y, rows, col):
    """rows: (spec, what it does)"""
    text(M, y, "Control", 8, GREY, True)
    text(M + 78, y, "Range (new instance)", 8, GREY, True)
    text(M + 205, y, "What it does", 8, GREY, True)
    y += 13
    for s, what in rows:
        text(M, y, s["label"], 9, col, True, fit=74)
        text(M + 78, y, {"Dest": "Off, or 29 choices  (Off)", "Target": "All, or pipe 1 to 4  (All)", "Shape": "sine to random  (sine)"}.get(s["label"]) or f"{shown(s, s['low'])} to {shown(s, s['high'])}  ({shown(s, s['default'])})", 8.3, INK, fit=122)
        y = para(M + 205, y, R - M - 205, what, 8.8, lead=1.22) + 2.6
        line(M, y - 9.6, R, y - 9.6, "#dde3e7", 0.4)
        y += 1.6
    return y


PIPE_TEXT = [
    "Steam's make-up: a steady push of air on the left, hiss on the right.",
    "Low-pass on the steam. Lower is rounder and slower to speak.",
    "Resonance of that low-pass. High settings whistle.",
    "How long the steam takes to build. Low notes speak slowly anyway, as real pipes do.",
    "Fall from the peak to Sustain.",
    "Steam level while the key is held. At 0 the pipe is plucked or struck, then rings.",
    "How long the steam takes to stop.",
    "How far the envelope moves Cutoff, either way.",
    "How far Cutoff follows the keyboard.",
    "How hard the pipe is blown.",
    "How much the pipe's own wave pushes back on the steam. Low is a resonator, high sings by itself.",
    "The lips. Flue: jet angle. Reed: its rest opening. Lip: lip tension. Steam: leans to odd or even harmonics.",
    "Semitones from the played note.",
    "Cents.",
    "Stretches the partials, from pipe towards bar and bell.",
    "Where the pipe is divided. Only matters with Split up.",
    "Divides the pipe into two that trade energy. The partials leave the harmonic series: bells, blocks, clangs.",
    "Open pipe at 0, stopped pipe at 100 %: even harmonics fade, as in a clarinet.",
    "The shape of the limit inside the loop, smooth to hard-edged.",
    "Centre is even-handed. Right leans the curve, adding even harmonics. Left lets the wave bend its own pitch.",
    "Ring time (-60 dB) with the key down, and of struck pipes.",
    "Loop high-pass, in octaves from the note. Raising it makes the pipe jump to a higher partial.",
    "Loop low-pass, in octaves above the note. Lower is darker.",
    "Ring time after the key is let go.",
]
SPACE_TEXT = [
    "How far apart the pipes stand. Sound takes time to cross, so this changes how they pull on each other.",
    "Turns the coupling's phase. 90 degrees pushes pitch most, 0 and 180 lock best.",
    "Spreads the four pipes' tuning, and Unison's voices.",
    "Slide between notes.",
    "Slow random wandering of each pipe's pitch.",
    "How much key velocity matters.",
    "Places voices across the stereo field by note.",
    "Places the four pipes across it.",
    "Width of the reverb.",
    "Swaps the steam for the plugin's audio input: its loudness is the air, its sound is the hiss.",
    "How long the input's loudness lingers.",
    "Lets only the start of the input through after each note.",
    "From a cupboard to a canyon.",
    "Reverb time.",
    "Gap before the reverb.",
    "How long the lows last in the reverb.",
    "How long the highs last.",
    "Slow movement inside the reverb.",
    "How fully the tuning corrects for Highpass. Turn down for pipes that sharpen as they brighten.",
    "The same for Lowpass.",
    "Shortens envelopes up the keyboard.",
    "How long a recalled scene takes to arrive.",
    "How far Vary moves the knobs.",
    "Strike: a soft mallet to a hard one.",
]
LFO_TEXT = ["Speed. With Sync on, 8 bars to a 1/32 note.",
            "Runs through sine, triangle, square, ramp and random, and everything between.",
            "How far it moves its destination.",
            "What it moves: any PIPE knob, or Level, Breath, Overblow, Couple or Space.",
            "All pipes, or one. Ignored for Breath, Overblow, Couple and Space.",
            "How long it takes to come in after a note."]
assert len(PIPE_TEXT) == 24 and len(SPACE_TEXT) == 24


def flow(y):
    names = ["STEAM", "MOUTH", "PIPE", "SATURATOR", "FILTERS"]
    notes = ["air + noise, envelope", "Steam Flue Reed Lip", "Tune Split Bore Harmonics", "Soft/Hard Symmetry", "Highpass Lowpass"]
    w, gap = 87, 20
    for i, (n, s) in enumerate(zip(names, notes)):
        x = M + i * (w + gap)
        box(x, y, w, 34, PAGES["PIPE"], 1.1, 3)
        text(x + w / 2, y + 15, n, 9.5, PAGES["PIPE"], True, "c")
        text(x + w / 2, y + 27, s, 7.2, GREY, False, "c", w - 6)
        if i < 4:
            head(x + w, y + 17, x + w + gap, y + 17)
    left, right = M + (w + gap) + w / 2, M + 4 * (w + gap) + w / 2
    line(right, y + 34, right, y + 50)
    line(right, y + 50, left, y + 50)
    head(left, y + 50, left, y + 35)
    text((left + right) / 2, y + 47, "the wave comes back round: this loop is the note", 8, GREY, False, "c")
    return y + 68


def head(x1, y1, x2, y2):
    line(x1, y1, x2, y2, INK, 0.9)
    a = math.atan2(y2 - y1, x2 - x1)
    colour(INK)
    c.move_to(x2, y2)
    for d in (2.6, -2.6):
        c.line_to(x2 + 6 * math.cos(a + d), y2 + 6 * math.sin(a + d))
    c.close_path()
    c.fill()


def button_table(y, rows, widths, header):
    x = M
    for h, w in zip(header, widths):
        text(x + 4, y, h, 8, GREY, True)
        x += w
    y += 6
    for row in rows:
        x = M
        line(M, y, M + sum(widths), y, "#dde3e7", 0.5)
        ends = []
        for i, (cell, w) in enumerate(zip(row, widths)):
            ends.append(para(x + 4, y + 12, w - 8, f"**{cell}**" if i == 0 and "**" not in cell else cell, 9, lead=1.25))
            x += w
        y = max(ends) - 5
    line(M, y, M + sum(widths), y, "#dde3e7", 0.5)
    return y + 16


def manual(path):
    global c
    surface = cairo.PDFSurface(str(path), W, H)
    surface.set_metadata(cairo.PDFMetadata.TITLE, "GasPipe manual")
    c = cairo.Context(surface)

    # 1: what it is, first sound
    text(M, 66, "GasPipe", 30, INK, True)
    text(M, 86, "Four physically modelled pipes per note, played from an Akai MIDImix", 12, GREY)
    y = heading(118, "First sound")
    y = bullets(y, [
        "Put GasPipe on an instrument track and play a note. Or press **Drone** (MUTE 5): no keyboard is needed.",
        "Push **Overblow** (fader 6) up slowly. The pipe holds its note, then jumps to its octave, then higher.",
        "Turn pipes 3 and 4 on (MUTE 3 and 4), then raise **Couple** (fader 7). The pipes start to pull on each other's pitch.",
        "Hold **SOLO** and press REC 2, 3 or 4: three more scenes, ready to change.",
        "Lost? **SOLO + MUTE 7** is Undo. **SOLO + MUTE 8** is Panic.",
    ])
    y = heading(y + 10, "How a pipe works", PAGES["PIPE"])
    y = flow(y)
    y = para(M, y, R - M, "Each note has four of these loops. Every pipe has its own copy of all 24 PIPE knobs, its own mouth and its own fader. "
             "The pipes can feed each other (Couple), and everything ends in one reverb (Space).")
    y = heading(y + 10, "The desk")
    scale = 0.93 * (R - M) / WIDTH
    text(M, y, "PIPE page, the home page. SOLO's second functions are in red.", 9, GREY)
    desk(M + 0.035 * (R - M), y + 7, scale, ["PIPE"])
    footer()

    # 2: setup
    y = heading(60, "Connecting the MIDImix in REAPER")
    y = para(M, y, R - M, "GasPipe expects the MIDImix as it leaves the factory: MIDI channel 1, factory CC and note numbers. If yours has been changed, restore the "
             "factory preset with Akai's editor.") + 4
    y = bullets(y, [
        "**Options > Preferences > MIDI Devices:** enable the MIDImix as an input **and** as an output. The output is for the lights.",
        "Put GasPipe on a track. Set the track input to **All MIDI Inputs**, arm it, and turn input monitoring on.",
        "In the track's routing window, set **MIDI Hardware Output** to the MIDImix. GasPipe sends nothing but light messages.",
        "Do not also set the MIDImix up as a REAPER control surface.",
        "Hold **SOLO** and press **SEND ALL**. Every knob and fader reports in, and the sound now matches the desk.",
    ])
    y = para(M, y + 2, R - M, "To keep keyboard and desk apart, give each its own armed track and send MIDI only from both to the GasPipe track.")
    y = para(M, y + 4, R - M, "**Channels.** Buttons are notes 1 to 27 on the MIDImix channel, far below any useful pitch. Notes 28 and up on that channel, and every note on other "
             "channels, play the pipes. If you have no MIDImix, set MIDImix channel to Off on the panel.")

    y = heading(y + 14, "Faders: the same on every page")
    y = button_table(y, [
        ["1 to 4", "Level of each pipe."],
        ["5  Breath", "How hard everything is blown. Also breath controller (CC 2) and expression (CC 11). Aftertouch adds to it."],
        ["6  Overblow", "Drives the pipes to higher partials. The mod wheel adds to it."],
        ["7  Couple", "How strongly the pipes feed each other. Shape, distance and phase are on the SPACE page."],
        ["8  Space", "Dry to reverb."],
        ["Master", "Volume. Not part of scenes, so recalling one never jumps in level."],
    ], [90, R - M - 90], ["Fader", "What it does"])

    y = heading(y + 8, "Buttons")
    third = (R - M - 80) / 2
    y = button_table(y, [
        ["MUTE 1-4", "Pipe on or off", "Solo that pipe (the others still sound inside the coupling)"],
        ["MUTE 5", "**Drone:** holds the notes that are down, or starts one", "**Strike:** hits every sounding pipe, or the last note"],
        ["MUTE 6", "**Gust** while held: more breath, some overblow", "**Vary:** shakes the knobs of the page you are on"],
        ["MUTE 7", "**Choke** while held: stops the pipes dead", "**Undo:** Vary, scenes and patches, 16 steps"],
        ["MUTE 8", "**Freeze:** holds the reverb for ever", "**Panic:** silence, and all latches off"],
        ["REC 1-4", "Depends on the page: see the next pages", "Recall scene 1 to 4"],
        ["REC 5-8", "Depends on the page: see the next pages", "Store scene 1 to 4"],
        ["BANK LEFT", "MOTION page, and back", ""],
        ["BANK RIGHT", "SPACE page, and back", ""],
    ], [80, third, third], ["Button", "Alone", "With SOLO held"])
    footer()

    # 3: PIPE
    y = heading(60, "PIPE page", PAGES["PIPE"])
    y = para(M, y, R - M, "Knobs run left to right in columns, top to bottom in each column. **REC 1-4** choose the pipe they edit. Hold one and press another to edit both together. "
             "**REC 5-8** choose the mouth.") + 5
    y = control_table(y, list(zip(PIPE[:24], PIPE_TEXT)), PAGES["PIPE"])
    footer()

    # 4: mouths, MOTION
    y = heading(60, "The four mouths", PAGES["PIPE"])
    y = button_table(y, [
        ["Steam", "Steam multiplied by the pipe's own wave, the idea behind the Erica Synths Steampipe. The widest range: strings, bells, organs, feedback. Overblow climbs smoothly."],
        ["Flue", "An air jet that swings across an edge: flutes and organ flues. Needs some Push. Overblow snaps to partials 2 and 3."],
        ["Reed", "A reed that closes as you blow harder. Bore at 100 % is a clarinet, at 0 an oboe or sax. Very low Breath does not speak. A high Highpass makes it squeak up to its twelfth."],
        ["Lip", "Buzzing lips: brass and didgeridoo. Overblow climbs the partials. Lowest Embouchure settings can break up, and light Breath does not speak."],
    ], [60, R - M - 60], ["Mouth", "Character"])
    y = heading(y + 8, "MOTION page: four LFOs", PAGES["MOTION"])
    y = para(M, y, R - M, "Columns 1 to 4 are LFO 1 to 4. Columns 5 to 8 say where each one goes. **REC 1-4** switch tempo sync, **REC 5-8** restart that LFO on every note.") + 5
    y = control_table(y, list(zip(LFO[:6], LFO_TEXT)), PAGES["MOTION"])
    y = para(M, y + 4, R - M, "An LFO moves a control the way a hand on its knob would, by up to half its travel each way at full Depth. Two LFOs on one control add up.")
    footer()

    # 5: SPACE
    y = heading(60, "SPACE page", PAGES["SPACE"])
    y = para(M, y, R - M, "**REC 1-4** set the coupling shape: **Pairs** (1 with 2, 3 with 4), **Ring** (each with its neighbours), **Chain** (each drives the next, one way), "
             "**Star** (the first with all the others). Pipes that are off are skipped. **REC 5-7** set Poly, Mono or Unison (all eight voices on one note). **REC 8** is Legato, for Mono and Unison.") + 5
    y = control_table(y, list(zip(GLOBAL[:24], SPACE_TEXT)), PAGES["SPACE"])
    footer()

    # 6: lights, pickup, scenes
    y = heading(60, "Reading the lights")
    y = button_table(y, [
        ["MUTE 1-4", "Lit: this pipe can be heard."],
        ["MUTE 5-8", "Lit: Drone, Gust, Choke or Freeze is on."],
        ["REC, PIPE page", "1-4: the pipes the knobs edit. 5-8: the mouth of the first of them."],
        ["REC, MOTION page", "1-4 blink at each LFO's speed; a short flash means it is synced. 5-8: restarts on each note."],
        ["REC, SPACE page", "1-4: coupling shape. 5-8: Poly, Mono, Unison, Legato."],
        ["BANK", "Left: MOTION page. Right: SPACE page. Both dark: PIPE page."],
        ["SOLO held", "MUTE 1-4: soloed pipes. REC 1-4: the current scene. REC 5-8: scenes you have stored yourself."],
        ["Blinking fast", "The pickup guide, below."],
    ], [110, R - M - 110], ["Light", "Meaning"])
    y = para(M, y - 2, R - M, "The MIDImix's SOLO button has no light of its own.", 9, GREY)
    y = heading(y + 10, "Pickup: why a knob seems to do nothing")
    y = para(M, y, R - M, "A knob cannot turn itself when you change page, pipe or scene. So that nothing jumps, it does nothing until it reaches the value the sound already has. While you turn it:")
    y = bullets(y + 3, ["the column's **MUTE** light blinks: turn it **up**;", "the column's **REC** light blinks: turn it **down**;",
                        "for the master fader, **BANK RIGHT** means up and **BANK LEFT** means down."])
    y = para(M, y + 1, R - M, "Hold **SOLO** while you turn to skip this and grab the value at once. The panel shows an arrow beside the knob too. Knob pickup can be switched off there.")
    y = heading(y + 12, "Scenes, patches and Undo")
    y = para(M, y, R - M, "A scene holds everything except Volume, the four hold buttons, solos and the setup row. The four scenes are saved with your project. Recalling one glides there over **Morph Time**, "
             "using the time that was set before you pressed. Integer settings such as mouths switch halfway.")
    y = para(M, y + 4, R - M, "**Vary** changes only what the current page's knobs show: the edited pipes, the LFOs, or the space. It leaves tuning and routing alone. Vary Amount sets how far it goes.")
    y = heading(y + 12, "On the panel")
    y = para(M, y, R - M, "The left side is the desk; everything on it works with the mouse. Drag knobs up and down, hold Shift for fine moves, double-click to reset, or use the wheel. The on-screen SOLO stays down "
             "until you click it again. Shift-click Edit buttons or pipes to edit several. On the right, each pipe shows its level, how far it is from its tuned pitch in cents, and its links.")
    footer()

    # 7: patches and recipes
    y = heading(60, "Patches")
    y = para(M, y, R - M, "On the panel only. Loading one can be undone.") + 2
    y = button_table(y, [[n, t] for n, t in PATCHES], [105, R - M - 105], ["Patch", "Try"])
    y = heading(y + 8, "Recipes")
    y = button_table(y, [
        ["Pipes that agree", "Two Steam pipes, Fine at -10 and +10. They beat. Raise Couple: by about 70 % they lock to one pitch. Turn Phase towards 90 and the locked note bends."],
        ["Bell tower", "Split 100 %, Highpass -4, Lowpass +6, Loop Decay 5 s, Sustain 0, Air/Noise 80 %. Sweep Split Point and press Strike."],
        ["Breathing room", "Drone Cathedral, Drone on. LFO on Couple, very slow. Store two scenes and set Morph Time to 20 s."],
        ["Overblown riff", "Flue, LFO 1 on Overblow, shape random, Sync at 1/8, REC 5 (Retrig) off. The transport must be running for it to follow the song."],
        ["Speak through it", "Audio into GasPipe, Ext Mix 100 %, Push 0, and hold a chord. The pipes ring with the input."],
        ["Chain of four", "Coupling shape Chain, a different mouth each, long attacks further down. Bring up pipe 4 alone: it is played by the other three."],
    ], [105, R - M - 105], ["Recipe", "How"])
    footer()

    # 8: trouble, MIDI map
    y = heading(60, "If something is wrong")
    y = button_table(y, [
        ["No lights", "Is the MIDImix enabled as an output, and set as the track's MIDI Hardware Output? Is MIDImix lights On? Lights catch up within about three seconds of plugging in."],
        ["Knobs do nothing", "Look for a blinking light: see Pickup. Otherwise check that the track is armed and monitoring, and MIDImix channel is 1."],
        ["No sound", "Is a pipe on, its fader up, and no other pipe soloed? Reed and Lip need Breath. With Ext Mix at 100 % something must be playing into the input."],
        ["A pipe is out of tune", "Overblow, Embouchure at its ends and strong coupling all pull the pitch, as on real pipes. The panel shows by how much. Highpass and Lowpass only do so with HP Comp or LP Comp turned down."],
        ["Low notes speak late", "The wave has further to travel. Shorten Attack, raise Push or Air/Noise, or add a Strike."],
        ["Lowest keys do nothing", "Notes 1 to 27 on the MIDImix channel are its buttons. Use another channel for the keyboard."],
    ], [125, R - M - 125], ["Symptom", "Check"])
    y = heading(y + 8, "MIDI map")
    cc = lambda row: "  ".join(str(n) for n in row)
    y = button_table(y, [
        ["Knobs, top", cc([16, 20, 24, 28, 46, 50, 54, 58])], ["Knobs, middle", cc([17, 21, 25, 29, 47, 51, 55, 59])], ["Knobs, bottom", cc([18, 22, 26, 30, 48, 52, 56, 60])],
        ["Faders, master", cc([19, 23, 27, 31, 49, 53, 57, 61]) + "  and 62"],
        ["MUTE notes", cc(range(1, 23, 3)) + "   (with SOLO: " + cc(range(2, 24, 3)) + ")"], ["REC notes", cc(range(3, 25, 3))],
        ["Other notes", "BANK LEFT 25, BANK RIGHT 26, SOLO 27"],
        ["Lights", "Note On with velocity 127 (on) or 0 (off), same notes, on the MIDImix channel"],
        ["From a keyboard", "Pitch bend, CC 1 (overblow), CC 2 and 11 (breath), CC 64, aftertouch, CC 120, 121, 123"],
    ], [105, R - M - 105], ["Control", "CC or note, columns 1 to 8"])
    y = heading(y + 8, "What has and has not been tried")
    para(M, y, R - M, "The controller map, lights and pickup were tested with simulated MIDImix messages, not with a real one. The overlay's control positions are estimates until someone "
         "measures a desk; its last sheet shows what to measure. GasPipe is an independent instrument. It is not made or endorsed by Erica Synths or Akai.")
    footer()
    surface.finish()


def main():
    parser = argparse.ArgumentParser(description="Draw GasPipe's MIDImix overlay and manual.")
    parser.add_argument("--output-dir", type=Path, default=PLUGIN / "docs")
    out = parser.parse_args().output_dir
    out.mkdir(parents=True, exist_ok=True)
    overlay(out / "gaspipe-overlay.pdf")
    manual(out / "gaspipe-manual.pdf")
    print(f"wrote {out}/gaspipe-overlay.pdf and {out}/gaspipe-manual.pdf")


if __name__ == "__main__":
    main()
