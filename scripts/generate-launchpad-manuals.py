#!/usr/bin/env python3
"""Draw the two-page A4 user manuals for the Launchpad plugins (needs pycairo).

Usage: scripts/generate-launchpad-manuals.py [--output-dir DIR] [plugin ...]

With no plugin names, draws all of them into plugins/<plugin>/docs/. Key functions,
colours and defaults follow each plugin's processor source and *_params.hpp; update
this script when those change.
"""
import math
import re
import sys
from pathlib import Path

import cairo

W, H = 595.276, 841.89
M = 36
R = W - M
INK, GREY, PALE = "#1b242c", "#5a6670", "#eef1f3"
BLUE, PURPLE, AMBER = "#2f6fd0", "#8a45b5", "#c9701a"
CYAN, RED, PINK, GREEN = "#13879a", "#c93434", "#d13a86", "#2fa84f"

ROOT = Path(__file__).resolve().parent.parent
c = None  # the current page's cairo context


def colour(h):
    c.set_source_rgb(*(int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)))


def font(size, bold=False):
    c.select_font_face("Liberation Sans", cairo.FONT_SLANT_NORMAL,
                       cairo.FONT_WEIGHT_BOLD if bold else cairo.FONT_WEIGHT_NORMAL)
    c.set_font_size(size)


def text(x, y, s, size=9, col=INK, bold=False, align="l"):
    font(size, bold)
    colour(col)
    w = c.text_extents(s).x_advance
    c.move_to(x - {"l": 0, "c": w / 2, "r": w}[align], y)
    c.show_text(s)


def para(x, y, width, s, size=9, col=INK, lead=1.3):
    """Wrapped text; **word** is bold. Returns the next baseline."""
    colour(col)
    words, space = [], False
    for i, part in enumerate(s.split("**")):
        bold = i % 2 == 1
        for j, w in enumerate(part.split(" ")):
            space = space or j > 0
            if w:  # a space before a bold marker carries over to the next word
                words.append((w, bold, space))
                space = False
    cx = x
    for w, bold, space in words:
        font(size, bold)
        gap = size * 0.278 if space and cx > x else 0
        adv = c.text_extents(w).x_advance
        if space and cx + gap + adv > x + width:
            cx, gap = x, 0
            y += size * lead
        c.move_to(cx + gap, y)
        c.show_text(w)
        cx += gap + adv
    return y + size * lead


def box(x, y, w, h, fill, r=4, stroke=None, line=0.8):
    c.new_path()
    for a, (px, py) in enumerate([(x + w - r, y + r), (x + w - r, y + h - r),
                                  (x + r, y + h - r), (x + r, y + r)]):
        c.arc(px, py, r, (a - 1) * math.pi / 2, a * math.pi / 2)
    c.close_path()
    colour(fill)
    if stroke:
        c.fill_preserve()
        colour(stroke)
        c.set_line_width(line)
        c.stroke()
    else:
        c.fill()


def arrow(cx, cy, direction, col="#ffffff", s=5):
    c.save()
    c.translate(cx, cy)
    c.rotate({"r": 0, "d": 90, "l": 180, "u": 270}[direction] * math.pi / 180)
    c.move_to(s, 0)
    c.line_to(-s * 0.7, -s * 0.9)
    c.line_to(-s * 0.7, s * 0.9)
    c.close_path()
    colour(col)
    c.fill()
    c.restore()


def heading(x, y, w, s, col=INK):
    text(x, y, s, 11.5, col, True)
    colour(col)
    c.set_line_width(1)
    c.move_to(x, y + 4.5)
    c.line_to(x + w, y + 4.5)
    c.stroke()
    return y + 18


# ── PadSeq ──────────────────────────────────────────────────────────────────
def padseq():
    # Page 1 is line art on white, to be easy on printer ink.
    # ── Page 1: the keys ────────────────────────────────────────────────────────
    text(M, 56, "PadSeq", 25, INK, True)
    text(M + 95, 56, "8x8 step sequencer for Launchpad Mini MK3 / X", 11, GREY)
    text(R, 56, "Key guide", 11, GREY, align="r")

    P, K = 44, 38                     # pad pitch and key size
    gx, ty = M + 6, 128               # grid left, top-row top
    gy = ty + P
    box(M, ty - 6, P * 9 + 6, P * 9 + 6, "#ffffff", 9, GREY, 1)

    groups = [(0, 2, "NOTE VIEW", BLUE, ("lower", "higher")),
              (2, 2, "PAGE", PURPLE, ("back", "next")),
              (4, 2, "SCALE", AMBER, ("back", "next")),
              (6, 1, "RANDOM", CYAN, ("change it",)),
              (7, 1, "CLEAR", RED, ("+ panic",))]
    for start, n, name, col, subs in groups:
        x = gx + start * P
        box(x, 84, n * P - 6, 18, "#ffffff", 3, col, 1)
        text(x + (n * P - 6) / 2, 96.5, name, 10 if n == 2 else 7.4, col, True, "c")
        for i, sub in enumerate(subs):
            text(x + i * P + K / 2, 114, sub, 9 if n == 2 else 8, col, True, "c")
            box(x + i * P, ty, K, K, "#ffffff", 4, col, 1.3)
    for i, d in enumerate("udlr"):
        arrow(gx + i * P + K / 2, ty + K / 2, d, BLUE if i < 2 else PURPLE)
    for i, name in enumerate(("Session", "Drums", "Keys", "User"), 4):
        text(gx + i * P + K / 2, ty + K / 2 + 3, name, 8,
             (AMBER, AMBER, CYAN, RED)[i - 4], True, "c")
    box(gx + 8 * P, ty, K, K, "#ffffff", 4, "#b4bdc4")
    text(gx + 8 * P + K / 2, ty + K / 2 + 3, "logo", 8, GREY, False, "c")
    text(gx + 8 * P + K + 14, ty + K / 2 + 3, "Logo: not used", 9, GREY)

    pattern = {(0, 0), (0, 4), (0, 6), (2, 2), (2, 5), (4, 1), (4, 3), (4, 7), (7, 6)}
    playing = 2
    for note in range(8):
        y = gy + (7 - note) * P
        for step in range(8):
            on = (note, step) in pattern
            x = gx + step * P
            box(x, y, K, K, "#ffffff", 4, GREEN if on else "#b4bdc4", 1.3 if on else 0.6)
            if on:
                c.new_path()
                c.arc(x + K / 2, y + K / 2, 5, 0, 2 * math.pi)
                colour(GREEN)
                c.set_line_width(1.3)
                c.stroke() if step == playing else c.fill()
        lit = any(n == note for n, _ in pattern)
        kx = gx + 8 * P
        key = PINK if lit else GREY
        box(kx, y, K, K, "#ffffff", 4, key, 1.3 if lit else 0.6)
        if note:
            arrow(kx + K / 2, y + K / 2, "r", key)
        else:
            for i, s in enumerate(("Stop", "Solo", "Mute")):
                text(kx + K / 2, y + 12 + i * 9.5, s, 7.5, key, True, "c")
        names = ["C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"]
        drums = ["Kick", "Snare", "Closed hat", "Open hat", "Low tom", "Mid tom", "High tom", "Crash"]
        text(kx + K + 14, y + K / 2 + 4, names[note], 12.5, PINK, True)
        text(kx + K + 42, y + K / 2 + 3.5, drums[note], 9, INK)
    end = gy + 8 * P
    nx = gx + 8 * P + K + 14
    text(nx, gy - 7, "PLAY THIS ROW", 9.5, PINK, True)
    text(nx, end + 5, "Scale", 8, PINK, True)
    text(nx + 28, end + 5, "GM Drums", 8, INK, True)
    text(gx, end + 14, "Time runs left to right, 8 steps per page. Lowest note at the bottom. Dot = note, ring = playing now.", 8.5, GREY)

    y = end + 39
    y = heading(M, y, R - M, "Top keys")
    rows = [
        (BLUE, "Note view", "Up / Down arrows",
         "Shifts all eight rows one scale note at a time, so the whole pattern is transposed. **Watch out: the Up arrow goes lower, the Down arrow goes higher.** No effect in GM Drums."),
        (PURPLE, "Page", "Left / Right arrows",
         "Shows the previous or next 8 steps. Playback carries on through the whole pattern."),
        (AMBER, "Scale", "Session / Drums",
         "Previous or next of 33 scales. The pads stay put and their pitches change. No effect in GM Drums."),
        (CYAN, "Random", "Keys",
         "Varies the pattern on every page: drops some hits, adds a few. On an empty pattern, makes a sparse new one."),
        (RED, "Clear + panic", "User",
         "Erases every page at once and silences all notes on PadSeq's MIDI channel. Lights go dark until your next edit or key press."),
    ]
    for col, name, key, body in rows:
        box(M, y - 8, 4, 19, col, 1)
        text(M + 10, y, name, 9.5, col, True)
        text(M + 10, y + 11, key, 8, GREY)
        y = max(para(M + 112, y, R - M - 112, body, 9), y + 22) + 4
    y = heading(M, y + 7, R - M, "Right keys", PINK)
    y = para(M, y, R - M, "Each key **plays the note of its row once**, at the set velocity, ending on the next step. It works while the sequencer is stopped and does not record or change the pattern. Pink means that row has notes on this page; dim (grey here) means it has none. Note names above are for the defaults (Major, root C4).", 9)
    text(M, H - 20, "Key names are those printed on the Mini MK3. On a Launchpad X, use the same positions: the printed names differ.", 8, GREY)
    print("page 1 text ends", round(y), "limit", round(H - 32))
    c.show_page()

    # ── Page 2: everything else ─────────────────────────────────────────────────
    text(M, 56, "PadSeq", 25, INK, True)
    text(M + 95, 56, "Setup, lights and on-screen controls", 11, GREY)
    CW = 253
    RX = R - CW

    y = heading(M, 88, CW, "Quick start")
    for i, s in enumerate([
        "Put PadSeq on a track. Send the Launchpad's **MIDI input** to that track.",
        "Send the track's MIDI output to **your instrument and back to the Launchpad**. PadSeq switches the Launchpad to programmer mode itself.",
        "Set the instrument to listen on **MIDI channel 4**, PadSeq's default.",
        "Press pads to switch steps on and off, then press play in your host.",
    ], 1):
        c.new_path()
        c.arc(M + 7, y - 3, 7, 0, 2 * math.pi)
        colour(INK)
        c.fill()
        text(M + 7, y, str(i), 8.5, "#ffffff", True, "c")
        y = para(M + 21, y, CW - 21, s) + 5
    text(M, y + 1, "No Launchpad? Everything also works from the plugin window.", 8.5, GREY)

    y = heading(M, y + 27, CW, "What the pad lights mean")
    for fill, s in [(GREEN, "**Green**: this step has a note"),
                    ("#ffffff", "**White**: the note playing now"),
                    ("#75808a", "**Dim column**: playhead, no note here"),
                    ("#39434b", "**Off**: empty, or past the end of the pattern")]:
        box(M, y - 10, 14, 14, fill, 3, "#75808a")
        y = para(M + 21, y, CW - 21, s) + 6.5

    y = heading(M, y + 13, CW, "Pattern length and pages")
    y = para(M, y, CW, "Each step is a sixteenth note, so 16 steps is one bar of 4/4. **Steps** sets the length, from 1 to 32:") + 3
    for i in range(4):
        x = M + i * (CW + 6) / 4
        w = (CW + 6) / 4 - 6
        box(x, y - 5, w, 29, PURPLE if i < 2 else PALE, 3, PURPLE)
        text(x + w / 2, y + 7, f"Page {i + 1}", 9, "#ffffff" if i < 2 else INK, True, "c")
        text(x + w / 2, y + 18, f"steps {i * 8 + 1}-{i * 8 + 8}", 8, "#ffffff" if i < 2 else INK, False, "c")
    y += 37
    y = para(M, y, CW, "Filled pages are the default 16 steps. You can only page as far as the pattern goes.") + 3
    y = para(M, y, CW, "**Shortening the pattern erases the steps cut off.** Lengthening it again does not bring them back.")

    y = heading(M, y + 16, CW, "Clock")
    for name, s in [("Auto", "Follows the host when it supplies a song position, otherwise runs on its own. The default."),
                    ("Host", "Runs only with the host. Every start, jump or loop back begins again at step 1."),
                    ("Free", "Runs all the time at Free Tempo, ignoring the host.")]:
        text(M, y, name, 9, INK, True)
        y = para(M + 32, y, CW - 32, s) + 4
    left_end = y

    y = heading(RX, 88, CW, "On-screen controls")
    controls = [
        ("Steps", "16", "Pattern length, 1 to 32"),
        ("Page", "1", "Which 8 steps you see"),
        ("Auto / Host / Free", "Auto", "Clock source"),
        ("Free Tempo", "120", "40 to 240 BPM, own clock only"),
        ("Velocity", "100", "Loudness of every note"),
        ("Scale", "Major", "33 scales"),
        ("Root", "60 (C4)", "Note the scale starts from"),
        ("Note View", "0", "Shift rows by scale notes"),
        ("MIDI Ch", "4", "Output channel for notes"),
        ("Note Map", "Scale", "Scale notes or GM drums"),
        ("LED", "On", "Launchpad lights on or off"),
        ("LED Out", "SysEx", "How light messages are sent"),
        ("Random Seed", "12345", "Restarts Random's sequence"),
    ]
    text(RX + 4, y, "Control", 8, GREY, True)
    text(RX + 88, y, "Default", 8, GREY, True)
    text(RX + 130, y, "What it does", 8, GREY, True)
    y += 14
    for i, (name, default, what) in enumerate(controls):
        if i % 2 == 0:
            box(RX, y - 10.5, CW, 15, PALE, 2)
        text(RX + 4, y, name, 8.5, INK, True)
        text(RX + 88, y, default, 8.5)
        text(RX + 130, y, what, 8.5)
        y += 15
    y = para(RX, y + 3, CW, "**Pass Input** (off by default) is in the host's parameter list only. It passes other incoming MIDI through to the output.", 8.5, GREY)

    y = heading(RX, y + 17, CW, "If something is wrong")
    for q, a in [
        ("Pads do nothing",
         "Check the track's MIDI output reaches the Launchpad, then switch **LED** off and on. That sends the programmer mode message again."),
        ("Pads work but there are no lights",
         "Check LED is On and LED Out is SysEx. If your host blocks SysEx, try **N+CC**. After Clear, darkness is normal until the next press."),
        ("The instrument plays stray notes",
         "With **N+CC**, light messages go out as notes on channel 1. Use SysEx, or make the instrument listen only on PadSeq's channel."),
        ("No sound from the pattern",
         "Match the instrument's channel to **MIDI Ch**. In Auto or Host, press play in the host."),
        ("A note is stuck",
         "Press **Clear** (User key). This also erases the pattern."),
    ]:
        text(RX, y, q, 9, INK, True)
        y = para(RX, y + 11.5, CW, a, 8.8) + 5

    y = max(y, left_end) + 8
    box(M, y, R - M, 50, PALE, 5)
    text(M + 12, y + 17, "Before you press Random or Clear", 9.5, INK, True)
    para(M + 12, y + 31, R - M - 24, "Both act on every page, and PadSeq has no undo of its own. Save the project or a host preset first if you want to keep the pattern: it is stored with your project like any other setting.", 8.8)
    left_end = round(left_end)
    y = heading(M, y + 74, R - M, "The 33 scales, in the order the Scale keys step through them")
    header = (Path(__file__).resolve().parent.parent
              / "plugins/padseq/include/padseq_params.hpp").read_text()
    scales = re.findall(r'"([^"]+)"', header.split("kScaleNames = {{")[1].split("}};")[0])
    assert len(scales) == 33
    for i, name in enumerate(scales):
        x, sy = M + (i // 7) * (R - M) / 5, y + (i % 7) * 13
        text(x + 13, sy, str(i), 8.5, AMBER, True, "r")
        text(x + 18, sy, name, 8.5)
    y += 6 * 13
    print("page 2 columns end", round(left_end), "scales end", round(y), "limit", round(H - 30))
    c.show_page()

# ── Shared layout for the other plugins (line art on both pages) ────────────
P, K = 44, 38                       # pad pitch and key size
GX, TY = M + 6, 128                 # grid left, top-row top
GY = TY + P
CW = 253                            # page 2 column width
RX = R - CW
YELLOW, OFF = "#9a7b00", "#b4bdc4"
TOP_KEYS = ("Up", "Down", "Left", "Right", "Session", "Drums", "Keys", "User")
NOTE = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")


def note_name(n):
    return f"{NOTE[n % 12]}{n // 12 - 1}"


def width(s, size, bold=False):
    font(size, bold)
    return c.text_extents(s).x_advance


def fitted(x, y, s, size, maxw, col=INK, bold=False, align="l"):
    """Shrink a label to its space; refuse to go too small to read."""
    while width(s, size, bold) > maxw:
        size -= 0.1
        assert size > 5.9, f"no room for {s!r}"
    text(x, y, s, size, col, bold, align)


def title(name, sub, right=""):
    text(M, 56, name, 25, INK, True)
    text(M + width(name, 25, True) + 9, 56, sub, 11, GREY)
    if right:
        text(R, 56, right, 11, GREY, align="r")


def ring(cx, cy, col, filled=True, r=5):
    c.new_path()
    c.arc(cx, cy, r, 0, 2 * math.pi)
    colour(col)
    c.set_line_width(1.3)
    c.fill() if filled else c.stroke()


def pad(row, col, outline=OFF, line=0.6):
    """Outline one grid pad (row 0 at the bottom); returns its corner."""
    x, y = GX + col * P, GY + (7 - row) * P
    box(x, y, K, K, "#ffffff", 4, outline, line)
    return x, y


def side_label(row, rows, s, col):
    """Rotated name in the left margin, spanning `rows` rows from `row` up."""
    top = GY + (7 - (row + rows - 1)) * P
    c.save()
    c.translate(M - 6, top + (rows * P - 6) / 2)
    c.rotate(-math.pi / 2)
    fitted(0, 0, s, 8.5, rows * P - 8, col, True, "c")
    c.restore()


def key_page(name, sub, groups, logo, draw_pads, side_head, side_col, sides, caption,
             rows, right_body, sub_dx=42):
    """Page 1. groups: (first key, count, NAME, colour, captions);
    sides, bottom to top: (label, detail, lit)."""
    title(name, sub, "Key guide")
    box(M, TY - 6, P * 9 + 6, P * 9 + 6, "#ffffff", 9, GREY, 1)
    for start, n, label, col, subs in groups:
        x, w = GX + start * P, n * P - 6
        box(x, 84, w, 18, "#ffffff", 3, col, 1)
        fitted(x + w / 2, 96.5, label, 10, w - 4, col, True, "c")
        for i in range(n):
            kx = x + i * P
            fitted(kx + K / 2, 114, subs[i], 9, K + 4, col, True, "c")
            box(kx, TY, K, K, "#ffffff", 4, col, 1.3)
            if start + i < 4:
                arrow(kx + K / 2, TY + K / 2, "udlr"[start + i], col)
            else:
                text(kx + K / 2, TY + K / 2 + 3, TOP_KEYS[start + i], 8, col, True, "c")
    box(GX + 8 * P, TY, K, K, "#ffffff", 4, OFF)
    text(GX + 8 * P + K / 2, TY + K / 2 + 3, "logo", 8, GREY, False, "c")
    nx = GX + 8 * P + K + 14
    fitted(nx, TY + K / 2 + 3, "Logo: " + logo, 9, R - nx, GREY)

    draw_pads()
    kx = GX + 8 * P
    for row, (label, detail, lit) in enumerate(sides):
        y = GY + (7 - row) * P
        col = side_col if lit else GREY
        box(kx, y, K, K, "#ffffff", 4, col, 1.3 if lit else 0.6)
        if row:
            arrow(kx + K / 2, y + K / 2, "r", col)
        else:
            for i, s in enumerate(("Stop", "Solo", "Mute")):
                text(kx + K / 2, y + 12 + i * 9.5, s, 7.5, col, True, "c")
        fitted(nx, y + K / 2 + 4, label, 12.5, sub_dx - 4 if detail else R - nx, side_col, True)
        if detail:
            fitted(nx + sub_dx, y + K / 2 + 3.5, detail, 9, R - nx - sub_dx)
    fitted(nx, GY - 7, side_head, 9.5, R - nx, side_col, True)
    end = GY + 8 * P
    fitted(GX, end + 14, caption, 8.5, R - GX, GREY)

    y = heading(M, end + 37, R - M, "Top keys")
    for col, label, key, body in rows:
        box(M, y - 8, 3, 11, "#ffffff", 1, col, 1)
        fitted(M + 10, y, label, 9.5, 84, col, True)
        fitted(M + 96, y, key, 8, 72, GREY)
        y = para(M + 170, y, R - M - 170, body, 9) + 3.5
    y = heading(M, y + 9, R - M, "Right keys", side_col)
    y = para(M, y, R - M, right_body, 9)
    text(M, H - 20, "Key names are those printed on the Mini MK3. On a Launchpad X, use the same "
         "positions: the printed names differ.", 8, GREY)
    assert y < H - 24, f"{name} page 1 overflows: {y:.0f}"
    print(f"{name}: page 1 ends {y:.0f} of {H - 32:.0f}")
    c.show_page()


def steps(x, y, w, items):
    for i, s in enumerate(items, 1):
        ring(x + 7, y - 3, INK, False, 7)
        text(x + 7, y, str(i), 8.5, INK, True, "c")
        y = max(para(x + 21, y, w - 21, s) + 4, y + 18)
    return y


def lights(x, y, w, items):
    for col, s in items:
        box(x, y - 9.5, 13, 13, "#ffffff", 3, col or OFF, 1.5 if col else 0.6)
        if col:
            ring(x + 6.5, y - 3, col, True, 3)
        y = para(x + 21, y, w - 21, s) + 4.5
    return y


def terms(x, y, w, indent, items, size=9):
    for name, s in items:
        fitted(x, y, name, size, indent - 4, INK, True)
        y = para(x + indent, y, w - indent, s, size) + 3
    return y


def table(x, y, w, items, d1=84, d2=128):
    for dx, s in ((0, "Control"), (d1, "Default"), (d2, "What it does")):
        text(x + dx, y, s, 8, GREY, True)
    y += 13
    for name, default, what in items:
        colour("#d5dadd")
        c.set_line_width(0.5)
        c.move_to(x, y - 10)
        c.line_to(x + w, y - 10)
        c.stroke()
        fitted(x, y, name, 8.5, d1 - 4, INK, True)
        fitted(x + d1, y, default, 8.5, d2 - d1 - 4)
        fitted(x + d2, y, what, 8.5, w - d2)
        y += 14
    return y


def troubles(x, y, w, items):
    for q, a in items:
        text(x, y, q, 9, INK, True)
        y = para(x, y + 11.5, w, a, 8.8) + 4
    return y


def scale_list(y, plugin, head, columns=4):
    header = (ROOT / f"plugins/{plugin}/include/{plugin}_params.hpp").read_text()
    names = re.findall(r'"([^"]+)"', header.split("kScaleNames = {{")[1].split("}};")[0])
    y = heading(M, y, R - M, head)
    per = math.ceil(len(names) / columns)
    for i, name in enumerate(names):
        text(M + (i // per) * (R - M) / columns, y + (i % per) * 13, name, 8.5)
    return y + per * 13


def finish(name, y):
    assert y < H - 24, f"{name} page 2 overflows: {y:.0f}"
    print(f"{name}: page 2 ends {y:.0f} of {H - 30:.0f}")
    c.show_page()


SETUP_SUB = "Setup, lights and on-screen controls"


# ── Lifeform ────────────────────────────────────────────────────────────────
def lifeform():
    glider = {(1, 2), (2, 3), (3, 1), (3, 2), (3, 3)}

    def pads():
        for r in range(8):
            for col in range(8):
                on = (r, col) in glider
                x, y = pad(r, col, GREEN if on else OFF, 1.3 if on else 0.6)
                if on:
                    ring(x + K / 2, y + K / 2, GREEN)
        side_label(0, 2, "LOW: CH 4", BLUE)
        side_label(2, 3, "MIDDLE: CH 5", GREEN)
        side_label(5, 3, "HIGH: CH 6", AMBER)

    shapes = ["Blinker", "Glider", "Beacon", "Toad", "Spaceship", "Cross",
              "Sparse random", "Dense random"]
    key_page(
        "Lifeform", "Game of Life note generator for Launchpad Mini MK3 / X",
        [(0, 1, "RUN", GREEN, ("on / off",)), (1, 1, "STEP", INK, ("one beat",)),
         (2, 1, "RANDOM", PURPLE, ("fill",)), (3, 1, "CLEAR", RED, ("empty",)),
         (4, 1, "SEED", BLUE, ("next",)), (5, 2, "MUTATION", AMBER, ("less", "more")),
         (7, 1, "DENSITY", CYAN, ("more",))],
        "panic, see below", pads, "LOAD A PATTERN", PINK,
        [(str(i + 1), s, i == 1) for i, s in enumerate(shapes)],
        "Dot = living cell (seed 2, the glider, is shown). Press a pad to switch its cell on or off.",
        [(GREEN, "Run", "Up arrow", "Starts or stops evolution. Your host must also be playing, unless Clock is Free. Yellow light = stopped."),
         (INK, "Step", "Down arrow", "Plays the cells and moves on one generation, even while stopped."),
         (PURPLE, "Random", "Left arrow", "Replaces the whole board. Density sets how full it is."),
         (RED, "Clear", "Right arrow", "Empties the board. Evolution keeps running."),
         (BLUE, "Seed", "Session", "Loads the next of the eight patterns on the right."),
         (AMBER, "Mutation", "Drums / Keys", "Setting down or up by 4%: how often cells flip on their own."),
         (CYAN, "Density", "User", "Up 6%, heard at the next Random. No key lowers it, but seeds 7 and 8 reset it to 20% and 46%."),
         (GREY, "Panic", "Logo", "Stops, silences and clears everything. If your logo does not press, use Panic on screen.")],
        "Each key **replaces the board** with that pattern straight away. It does not start or stop evolution. Pink marks the last one loaded. Seeds 7 and 8 are different every time.",
        sub_dx=16)

    title("Lifeform", SETUP_SUB)
    y = heading(M, 88, CW, "Quick start")
    y = steps(M, y, CW, [
        "Put Lifeform on a track. Send the Launchpad's **MIDI input** to that track.",
        "Send the track's MIDI output to **your instruments and back to the Launchpad**.",
        "Set the instruments to **channels 4, 5 and 6** (low, middle and high rows), or set Output to Single and use channel 4 alone.",
        "Press play in your host. Press a right key for a pattern, then add cells with the pads."])
    y = heading(M, y + 12, CW, "How the board evolves")
    y = para(M, y, CW, "Once per beat the living cells play, then the board moves on one generation:") + 2
    y = terms(M, y, CW, 40, [
        ("Lives", "a cell with 2 or 3 living neighbours."),
        ("Born", "an empty cell with exactly 3."),
        ("Dies", "every other cell.")])
    y = para(M, y, CW, "Neighbours include diagonals, and the edges wrap round to the opposite side.")
    y = heading(M, y + 12, CW, "Which note a cell plays")
    y = para(M, y, CW, "Left to right climbs the scale. Each **pair of rows** is an octave above the pair below, and the upper row of a pair starts two scale notes further along. New cells play louder. In Drums mode the cells play drum sounds instead.")
    y = heading(M, y + 12, CW, "What the pad lights mean")
    left = lights(M, y, CW, [
        (GREY, "**White**: just born"), (BLUE, "**Blue**: living, rows 1 and 2"),
        (GREEN, "**Green**: living, rows 3 to 5"), (AMBER, "**Orange**: living, rows 6 and 7"),
        (PURPLE, "**Purple**: living, top row"), (None, "**Off**: empty")])

    y = heading(RX, 88, CW, "On-screen controls")
    y = table(RX, y, CW, [
        ("Scale", "Chromatic", "Click for the next of 16"),
        ("Clock", "Auto", "Auto, Host or Free"),
        ("Output", "Voices", "Voices, Single or Drums"),
        ("Emit", "Lean", "Lean: 8 notes a beat. Full: all"),
        ("Root", "48 (C3)", "Note the scale starts from"),
        ("Gate", "52%", "Note length"),
        ("Vel", "72%", "Loudness"),
        ("Mut", "0%", "Random changes per beat"),
        ("Dens", "34%", "How full Random makes it"),
        ("Ch", "4", "First MIDI output channel"),
        ("Block / Pass", "Block", "Pass lets other MIDI through"),
        ("LED", "On", "Launchpad lights on or off"),
        ("Cond", "Off", "Channel for Conductor control")])
    y = para(RX, y + 1, CW, "Auto and Host follow the host while it plays. Free runs all the time. Drums uses the Ch channel, not channel 10. On screen, Step advances the board **without playing** it; the Launchpad key does play it.", 8.5, GREY)
    y = heading(RX, y + 12, CW, "If something is wrong")
    y = troubles(RX, y, CW, [
        ("Nothing evolves", "Check Run is lit green and the host is playing. Panic switches Run off, so press Run again afterwards."),
        ("Pads do nothing", "Check the MIDI output reaches the Launchpad, then press **Panic** on screen. It sends the programmer mode message again, but clears the board."),
        ("An instrument plays stray notes", "Light messages are notes on channel 1. Make every instrument listen only on its own channel, and keep Ch at 4 or higher."),
        ("The sound dies out", "Some patterns settle or die. Raise Mutation to keep them moving, or load another.")])
    y = scale_list(max(left, y) + 14, "lifeform", "The 16 scales, in the order the Scale button steps through them")
    finish("Lifeform", y)


# ── Luma ────────────────────────────────────────────────────────────────────
def luma():
    major_aug = (0, 2, 4, 5, 8, 9, 11)       # Ionian #5, the default scale
    drums = ["Kick", "Snare", "Closed", "Open", "Low", "High", "Clap", "Ride"]
    drum_kind = ["", "", "hat", "hat", "tom", "tom", "", ""]

    def degree(d, octave):
        return note_name(48 + 12 * (octave + d // 7) + major_aug[d % 7])

    def pads():
        for r in range(8):
            colr = (BLUE, AMBER, GREEN, RED)[r // 2]
            for col in range(8):
                x, y = pad(r, col, colr, 0.8)
                if r > 5:
                    extra = drum_kind[col]
                    text(x + K / 2, y + (17 if extra else 22), drums[col], 8.5, colr, False, "c")
                    if extra:
                        text(x + K / 2, y + 27, extra, 8.5, colr, False, "c")
                    continue
                s = {0: lambda: degree(col % 5, -2), 1: lambda: degree(col % 5, -1),
                     2: lambda: degree(col, 0), 3: lambda: degree(col, 1),
                     4: lambda: degree(col, 1), 5: lambda: degree(col + 3, 2)}[r]()
                text(x + K / 2, y + K / 2 + 3.5, s, 10, colr, False, "c")
        for r, (s, colr) in enumerate((("BASS", BLUE), ("CHORDS", AMBER), ("MELODY", GREEN), ("DRUMS", RED))):
            side_label(r * 2, 2, s, colr)

    key_page(
        "Luma", "pad-driven band for Launchpad Mini MK3 / X",
        [(0, 2, "ROOT NOTE", BLUE, ("lower", "higher")), (2, 2, "SCALE", PURPLE, ("back", "next")),
         (4, 2, "DENSITY", GREEN, ("less", "more")), (6, 1, "CLEAR", RED, ("all off",)),
         (7, 1, "SCATTER", AMBER, ("random",))],
        "also clears", pads, "SET THE ENERGY", YELLOW,
        [(p, d, i < 4) for i, (p, d) in enumerate((
            ("13%", "calm"), ("25%", ""), ("38%", ""), ("50%", ""),
            ("63%", ""), ("75%", ""), ("88%", ""), ("100%", "full on")))],
        "Press a pad to switch its player on or off. Chord pads show the lowest note. Notes are for the default root and scale.",
        [(BLUE, "Root note", "Up / Down arrows", "Moves bass, chords and melody by a semitone. **Watch out: the Up arrow goes lower, the Down arrow goes higher.**"),
         (PURPLE, "Scale", "Left / Right arrows", "Previous or next of 16 scales. Stops at each end of the list."),
         (GREEN, "Density", "Session / Drums", "Down or up 8%: how often the switched-on pads actually play."),
         (RED, "Clear", "Keys", "Switches every pad off."),
         (AMBER, "Scatter", "User", "Replaces the pads with a new random handful.")],
        "Each key sets **Energy** for the whole band: higher is louder and a little busier. The keys light yellow from the bottom up to the current level, like a meter (the default, 48%, is shown).",
        sub_dx=42)

    title("Luma", SETUP_SUB)
    y = heading(M, 88, CW, "Quick start")
    y = steps(M, y, CW, [
        "Put Luma on a track. Send the Launchpad's **MIDI input** to that track.",
        "**Move the Channel slider from 1 to 4.** Channels 1 to 3 control the Launchpad's lights, so notes sent there disturb them.",
        "Send the track's MIDI output to **your instruments and back to the Launchpad**.",
        "Set the instruments to channel **4** (chords and melody), **5** (bass) and **10** (drums).",
        "Press play in your host, then switch on a few pads from the bottom up."])
    y = heading(M, y + 12, CW, "What a pad does")
    y = para(M, y, CW, "A pad is not a step in a pattern. It is a **player** that keeps going until you switch it off. The row sets its part and the column sets its note, or drum, and where in the beat it plays:") + 3
    y = terms(M, y, CW, 46, [
        ("Drums", "Two rows of the same sounds, the top one slightly louder. Columns further right play more often."),
        ("Melody", "The upper row is higher and busier."),
        ("Chords", "Three notes at once. The upper row is an octave higher and plays twice as often."),
        ("Bass", "The upper row is an octave higher and plays twice as often. The last three columns repeat the first three notes.")])
    y = para(M, y, CW, "Luma works in sixteenth notes. A pad may skip its turn: raise Density or Energy to hear it more.")
    y = heading(M, y + 12, CW, "What the pad lights mean")
    left = lights(M, y, CW, [
        (RED, "**Red**: drum pad on"), (GREEN, "**Green**: melody pad on"),
        (AMBER, "**Amber**: chord pad on"), (BLUE, "**Blue**: bass pad on"),
        (None, "**Off**, or dim on the bass rows: pad off")])

    y = heading(RX, 88, CW, "On-screen controls")
    y = table(RX, y, CW, [
        ("Scale", "Ionian #5", "Click for the next of 16"),
        ("Clock", "Auto", "Auto, Host or Free"),
        ("Output", "Split", "Split by part, or Single channel"),
        ("Root", "C3", "Note the scale starts from"),
        ("Density", "42%", "How often pads play"),
        ("Energy", "48%", "Loudness and activity"),
        ("Gate", "45%", "Note length"),
        ("Swing", "0%", "Delays every other step"),
        ("Channel", "1", "Set to 4, see Quick start"),
        ("Scatter", "", "Same as the User key"),
        ("Clear", "", "Same as the Keys key"),
        ("LED", "On", "Launchpad lights on or off"),
        ("Block / Pass", "Block", "Pass lets other MIDI through"),
        ("Cond", "Off", "Channel for Conductor control")])
    y = para(RX, y + 1, CW, "Auto follows the host when it supplies a song position, otherwise runs on its own. Host plays only with the host. Free runs all the time. In Single, everything uses Channel, drums included.", 8.5, GREY)
    y = heading(RX, y + 12, CW, "If something is wrong")
    y = troubles(RX, y, CW, [
        ("Lights flicker or show wrong colours", "Notes are reaching the Launchpad on channels 1 to 3. Set **Channel** to 4 or higher."),
        ("An instrument plays stray notes", "Light messages are notes on channel 1. Make every instrument listen only on its own channel."),
        ("Pads do nothing", "Check the MIDI output reaches the Launchpad, then reload the plugin. It sends the programmer mode message when it starts."),
        ("A note is stuck", "Use your host's all-notes-off command. The logo's clear does not silence notes already playing.")])
    y = scale_list(max(left, y) + 14, "luma", "The 16 scales, in the order the Scale keys step through them")
    finish("Luma", y)


# ── PaunchLad ───────────────────────────────────────────────────────────────
def paunchlad():
    names = ["ECHO", "CHOP", "DROP", "SPRING", "SNARE", "SIREN", "ALARM", "PANIC"]
    cols = [BLUE, YELLOW, AMBER, GREEN, BLUE, PURPLE, PURPLE, RED]
    # What each column adds to its row's basic sound, from triggerPad().
    adds = [
        ["horn", "", "bubbles", "", "horn", "", "bubbles", ""],
        ["", "", "", "", "rewind", "rewind", "rewind", "rewind"],
        ["", "", "", "", "monster", "monster", "monster", "monster"],
        ["", "", "zap", "", "", "zap", "", ""],
        ["", "horn", "", "", "", "horn", "thunder", "thunder"],
        ["", "zap", "", "", "riser", "riser", "riser", "riser"],
        ["", "horn", "zap", "monster", "", "zap", "horn", "monster"],
    ]
    adds[5][6] = "riser, zap"
    top = [("Freeze", "short"), ("Freeze", "medium"), ("Freeze", "long"), ("Mayhem", ""),
           ("Mayhem", ""), ("Mayhem", "monster"), ("All", "at once"), ("PANIC", "")]

    def pads():
        for r in range(8):
            for col in range(8):
                x, y = pad(r, col, cols[r], 0.8)
                main, extra = top[col] if r == 7 else (names[r].title(), adds[r][col])
                bold = main == "PANIC"
                fitted(x + K / 2, y + (17 if extra else 22), main, 8.5, K - 4, cols[r], bold, "c")
                if extra:
                    parts = extra.split(", ")
                    for i, part in enumerate(parts):
                        fitted(x + K / 2, y + 26 + i * 8, ("+ " if r < 7 else "") + part, 7.5, K - 3, INK, False, "c")

    key_page(
        "PaunchLad", "dub effects for Launchpad Mini MK3 / X",
        [(0, 1, "THROW", BLUE, ("echo",)), (1, 1, "SNARE", BLUE, ("echo",)),
         (2, 1, "ALARM", AMBER, ("horn",)), (3, 1, "SIREN", AMBER, ("riser",)),
         (4, 1, "ECHO", GREEN, ("more",)), (5, 1, "FEEDBK", GREEN, ("more",)),
         (6, 2, "PANIC", RED, ("stop all", "stop all"))],
        "panic too", pads, "ALARM + LEVEL", PURPLE,
        [(p, f"alarm {i + 1}", i < 4) for i, p in enumerate(
            ("13%", "25%", "38%", "50%", "63%", "75%", "88%", "100%"))],
        "Every pad is a one-shot effect. In most rows, pads further right are longer, faster or wilder.",
        [(BLUE, "Echo throw", "Up arrow", "Same as the bottom left pad."),
         (BLUE, "Snare echo", "Down arrow", "Same as pad 3 of the Snare row."),
         (AMBER, "Horn alarm", "Left arrow", "Same as pad 7 of the Alarm row."),
         (AMBER, "Siren riser", "Right arrow", "Same as pad 5 of the Siren row."),
         (GREEN, "Echo level", "Session", "Up 8%. **There is no key to lower it**: use the Echo slider."),
         (GREEN, "Feedback", "Drums", "Up 8%. **There is no key to lower it**: use the Fbk slider."),
         (RED, "Panic", "Keys or User", "Stops every effect and empties the echo. Your slider settings are kept.")],
        "Each key does two things: **sets the level of all sirens and alarms**, quiet at the bottom and full at the top, and **sounds the alarm** from that column of the Alarm row. The keys light purple from the bottom up to the current level.",
        sub_dx=42)

    title("PaunchLad", SETUP_SUB)
    y = heading(M, 88, CW, "Quick start")
    y = steps(M, y, CW, [
        "Put PaunchLad on the audio you want to treat: a snare or drum bus, a vocal, or a send return.",
        "Send the Launchpad's **MIDI input** to that track.",
        "Send the track's MIDI output **only to the Launchpad**. It carries nothing but light messages, which an instrument would play as notes.",
        "Turn your monitors down a little, play some audio and press a pad."])
    y = heading(M, y + 12, CW, "The pads, row by row")
    left = terms(M, y, CW, 44, [
        ("Panic", "**Freeze** adds a rewind sound and makes the echo linger for 1, 2.5 or 4 beats. **Mayhem** cuts the dry sound and fires alarm, spring, crash and thunder together. **All** sets off the sirens too. The last pad is panic."),
        ("Alarm", "Two-tone alarm, faster and higher to the right."),
        ("Siren", "Sweeping siren with a laser fall."),
        ("Snare", "A big snare hit thrown into the echo. The echo is longer and repeats more to the right."),
        ("Spring", "Spring splash with bubbles. **Also moves the Tone slider**: dark on the left, bright on the right."),
        ("Drop", "Mutes the dry sound for a quarter beat (left) up to 2 beats (right), with a sub drop and thunder."),
        ("Chop", "Cuts the dry sound rapidly in and out, with a crash and zap."),
        ("Echo", "Throws your audio into the echo with a drum hit, from a quarter beat to 4 beats. Repeats build to the right."),
    ])
    left = para(M, left + 1, CW, "**Beats are always timed at 120 BPM**, whatever your host's tempo. On a Launchpad X, harder presses are stronger.")

    y = heading(RX, 88, CW, "On-screen controls")
    y = table(RX, y, CW, [
        ("Dry", "90%", "Level of the untreated sound"),
        ("Echo", "42%", "Level of the echo"),
        ("Fbk", "34%", "How long echoes repeat"),
        ("Tone", "42%", "Echo tone, dark to bright"),
        ("Siren", "50%", "Level of sirens and alarms"),
        ("Spring", "35%", "Level of spring splashes"),
        ("Out", "78%", "Final volume"),
        ("Panic", "", "Stop every effect"),
        ("Map", "1", "Turns the pad layout 90 degrees"),
        ("LED", "On", "Launchpad lights on or off")])
    y = heading(RX, y + 10, CW, "What the lights mean")
    y = para(RX, y, CW, "A pad flashes when it fires, in its row's colour:") + 2
    y = lights(RX, y, CW, [
        (BLUE, "**Blue**: Echo and Snare"), (YELLOW, "**Yellow**: Chop"),
        (AMBER, "**Orange**: Drop"), (GREEN, "**Green**: Spring"),
        (PURPLE, "**Purple**: Siren and Alarm"), (RED, "**Red**: Panic row"),
        (None, "**Off**, or dim on the bottom two rows: ready")])
    y = heading(RX, y + 10, CW, "If something is wrong")
    y = troubles(RX, y, CW, [
        ("It is out of control", "Press **Keys** or **User** on the top row. Then lower Fbk if the echo keeps building."),
        ("The pads do not match this guide", "Click **Map** until it reads Map 1. Keep LED on: with it off, PaunchLad expects a different pad layout."),
        ("Pads do nothing", "Check the MIDI output reaches the Launchpad. Then click **Map** four times, back to Map 1, to send the programmer mode message again."),
        ("An instrument plays odd notes", "PaunchLad's light messages are reaching it. Send its MIDI output only to the Launchpad.")])
    finish("PaunchLad", max(left, y))


# ── Plank ───────────────────────────────────────────────────────────────────
def plank():
    major = (0, 2, 4, 5, 7, 9, 11)

    def stride_steps(column, stride=7):
        """strideSteps() from plank_params.hpp, for the default major scale."""
        used, pos, result = [1] + [0] * 6, 0, 0
        for _ in range(column):
            pos += stride
            best = None
            for i, cand in enumerate(major):
                dist = cand - pos % 12
                dist += 12 if dist < -6 else -12 if dist > 6 else 0
                score = abs(dist) * 16 + used[i]
                if best is None or score < best[0]:
                    best = (score, i, dist)
            used[best[1]] += 1
            pos += best[2]
            result = best[1] + pos // 12 * 7
        return result

    def cell(r, col):
        d = r + stride_steps(col)
        return note_name(45 + 12 * (d // 7) + major[d % 7])

    # Bottom row, top corners and a middle pad, as labelled by the plugin's own UI.
    assert [cell(0, i) for i in range(8)] == ["A2", "E3", "B3", "F#4", "C#5", "G#5", "D6", "A6"]
    assert [cell(7, 0), cell(7, 7), cell(3, 3)] == ["A3", "A7", "B4"]

    def pads():
        for r in range(8):
            for col in range(8):
                x, y = pad(r, col, GREY, 0.7)
                text(x + K / 2, y + K / 2 + 3.5, cell(r, col), 10, INK, False, "c")

    key_page(
        "Plank", "eight-voice synth for Launchpad Mini MK3 / X",
        [(0, 2, "OCTAVE", BLUE, ("down", "up")), (2, 2, "MORPH", PURPLE, ("less", "more")),
         (4, 1, "LATCH", YELLOW, ("on / off",)), (5, 1, "DRIVE", AMBER, ("more",)),
         (6, 1, "RESO", CYAN, ("more",)), (7, 1, "PANIC", RED, ("stop all",))],
        "not used", pads, "CHOOSE A SCALE", PINK,
        [(s, "", i == 1) for i, s in enumerate((
            "Chromatic", "Major", "Minor", "Dorian", "Mixolydian", "Penta Maj", "Blues", "Whole Tone"))],
        "Each column is one string and plays one note at a time. Notes are for the default settings.",
        [(BLUE, "Octave", "Up / Down arrows", "Shifts the whole grid, from -2 to +3. **Watch out: the Up arrow goes down an octave, the Down arrow goes up.**"),
         (PURPLE, "Morph", "Left / Right arrows", "Changes the tone by 6%. With the struck engines it softens or hardens the hit."),
         (YELLOW, "Latch", "Session", "On: notes ring after you let go, and pressing a ringing pad stops it. Switching Latch off releases them all."),
         (AMBER, "Drive", "Drums", "Up 5%. **There is no key to lower it**: use the Drive slider."),
         (CYAN, "Resonance", "Keys", "Up 5%. **There is no key to lower it**: use the Reso slider."),
         (RED, "Panic", "User", "Stops every string and the echoes. Your sound settings are kept.")],
        "Each key **changes the scale of the whole grid** at once. Notes already ringing move to the new scale. Pink marks the current scale. The Scale menu on screen has 32, and no key is lit when you choose one that is not listed here.")

    title("Plank", SETUP_SUB)
    y = heading(M, 88, CW, "Quick start")
    y = steps(M, y, CW, [
        "Put Plank on an instrument track. Send the Launchpad's **MIDI input** to that track.",
        "Send the track's MIDI output **back to the Launchpad** for the lights.",
        "Hold pads to play. Use a different column for each note of a chord.",
        "Press **Session** for Latch, to leave notes ringing while you change the sound."])
    y = heading(M, y + 11, CW, "What the pad lights mean")
    y = para(M, y, CW, "A sounding string lights its whole column by loudness:") + 2
    y = lights(M, y, CW, [
        (GREY, "**White**: the pad being played"), (GREEN, "**Green**: quiet"),
        (YELLOW, "**Yellow**: medium"), (AMBER, "**Orange**: loud"),
        (RED, "**Red**: very loud"), (None, "**Off**: silent")])
    y = heading(M, y + 10, CW, "How the columns are tuned (Spread)")
    y = terms(M, y, CW, 46, [
        ("Stride", "About a fifth apart, always in the scale. The Stride menu sets the distance. The default."),
        ("Scale", "One scale note apart."),
        ("Fourths", "Like guitar strings. May leave the scale."),
        ("Fifths", "Exact fifths. May leave the scale."),
        ("Unison", "Every column the same.")])
    y = heading(M, y + 10, CW, "If something is wrong")
    left = troubles(M, y, CW, [
        ("Pads do nothing", "Check the MIDI output reaches the Launchpad, then press **Panic** on screen to send the programmer mode message again."),
        ("Notes will not stop", "Latch is on: its key is yellow. Press Session."),
        ("Another instrument plays stray notes", "Light messages are notes on channel 1. Make it listen only on Base Ch.")])

    y = heading(RX, 88, CW, "Menus")
    y = table(RX, y, CW, [
        ("Engine", "Plinky", "Plinky synth, or a struck object"),
        ("Exciter", "Mallet", "What strikes it: Mallet or Noise"),
        ("Scale", "Major", "32 scales"),
        ("Spread", "Stride", "How the columns are tuned"),
        ("Root", "45 (A2)", "Bottom left note"),
        ("Octave", "0", "Shift the grid by octaves"),
        ("Rotate", "0", "Start rows further up the scale"),
        ("Stride", "7", "Semitones between columns"),
        ("LFO A / LFO B", "Triangle", "Shape of each slow wobble"),
        ("A Dest", "Pitch", "What LFO A moves"),
        ("B Dest", "Cutoff", "What LFO B moves"),
        ("Base Ch", "4", "Channel used by MIDI")], d1=74, d2=118)
    y = para(RX, y + 1, CW, "The struck engines are Beam, Marimba, Drumhead, Membrane, Plate and String.", 8.5, GREY)
    y = heading(RX, y + 10, CW, "Sliders")
    y = terms(RX, y, CW, 62, [
        ("Oscillators", "**Morph** tone, **Detune** thickness, **Drive** grit, **Noise** hiss."),
        ("Struck only", "**Strike** where it is hit, **Damp** how long it rings, **Material** wood to metal. No effect on Plinky."),
        ("Filter", "**Cutoff** brightness, **Reso** emphasis, **F Env** how far each note opens the filter."),
        ("Envelopes", "**Attack, Decay, Sus, Rel**. The first set shapes loudness, the Mod set shapes the filter."),
        ("Pitch, LFO", "**A Rate, B Rate** wobble speed, **Interval** second oscillator offset, **Glide** slide between notes."),
        ("Effects", "**Dly** delay, **Verb** reverb, **Width** stereo, **Level** volume.")], 8.8)
    y = heading(RX, y + 10, CW, "Buttons")
    y = terms(RX, y, CW, 38, [
        ("Latch", "Same as the Session key."),
        ("MIDI", "Also sends your notes out, on Base Ch. Off by default."),
        ("LED", "Launchpad lights. On by default."),
        ("Pass", "Lets other incoming MIDI through. Off by default."),
        ("Panic", "Same as the User key.")], 8.8)
    y = para(M, max(left, y) + 8, R - M, "Delay time and feedback, reverb time and shimmer, and Microtune are in the host's parameter list only.", 8.5, GREY)
    finish("Plank", y)


# ── Command line ────────────────────────────────────────────────────────────
MANUALS = {"padseq": ("PadSeq", padseq), "lifeform": ("Lifeform", lifeform), "luma": ("Luma", luma),
           "paunchlad": ("PaunchLad", paunchlad), "plank": ("Plank", plank)}

if __name__ == "__main__":
    args = sys.argv[1:]
    out_dir = None
    if "--output-dir" in args:
        i = args.index("--output-dir")
        out_dir = Path(args[i + 1])
        del args[i:i + 2]
    for plugin in args or MANUALS:
        name, draw = MANUALS[plugin]
        out = (out_dir or ROOT / "plugins" / plugin / "docs") / f"{plugin}-manual.pdf"
        surface = cairo.PDFSurface(str(out), W, H)
        surface.set_metadata(cairo.PDFMetadata.TITLE, f"{name} user manual")
        c = cairo.Context(surface)
        draw()
        surface.finish()
        print(out)
