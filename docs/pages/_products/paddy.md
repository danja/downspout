---
title: Paddy
order: 253
bundle: paddy.vst3
kind: Instrument
category: instrument
group: synths
role: Reverse bell instrument
screenshot: /assets/plugins/paddy.png
capabilities: [MIDI input, audio output]
summary: Swell into a single strike and let five independently tuned pairs of bell modes ring out in stereo.
---

Paddy is a 16-voice stereo MIDI instrument. Each note swells backwards into a single
clapper strike, then rings forwards. Its ten oscillators use the measured frequencies
and damping of the small Witlockx bell at Mafra.

## Playing

Click **Audition C4** or play a MIDI note. With **One shot**, a tap plays the full
gesture. With **Held**, releasing the key before impact fades the swell and cancels
the strike. CC64 sustains held notes, CC123 releases the channel and CC120 silences
the instrument and room.

Drag the orange strike line to set **Rise** (0–32 seconds). Drag the blue ring marker
to adjust **Ring** (0.05–90 seconds). Ring measures a 60 dB decay of the unmodified
hum. The two curves show the relative envelopes of the lower hum and nominal modes.
The white line tracks the newest voice.

Each of the five pairs has its own level (0–400%), tuning (±2400 cents) and decay
(1–800%). Wheel over Tune for one-cent steps. Right-click a slider to restore its
default. **Defaults** restores the whole patch. The host saves the controls with
the project.

## Experiments

- **Slow glass** — Rise 7 s, Ring 15 s, Focus 20%, Strike 0%, Beating 160% and Space 40%. Roll a high chord.
- **Submerged** — transpose down 24 semitones, set Hum decay to 300%, Colour to −12 dB/oct and Room decay to 20 s.
- **Fractured metal** — set Rise to 0, Beating to 900%, Tierce tune to +700 ct and Nominal tune to −1200 ct. Start with low Output.

Beating changes the separation within each pair. Focus aligns the phases at impact.
Colour tilts the spectrum above the played pitch. Hardness changes the clapper accent.
Play a new note to hear changes to the gesture and bell. Width, room settings and
Output affect ringing notes. High drive engages soft clipping.
