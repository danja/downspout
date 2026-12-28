# GasPipe

Physical modelling instrument: four coupled pipes per note, played from an Akai MIDImix or the copy of it on the panel.
Inspired by the Erica Synths Steampipe. It is an independent design, not made or endorsed by Erica Synths or Akai.

- Bundle: `gaspipe.vst3` (instrument, 2 in / 2 out, MIDI in and out). Eight voices, four pipes each.
- **Each pipe:** steam (air and noise with an envelope) blows a **mouth** (Steam, Flue, Reed or Lip), which drives a tuned loop
  with Split, Bore, Harmonics, a saturator and high-pass / low-pass filters. Pipes feed each other through **Couple**.
- **MIDImix:** every knob, fader and button is used, on three knob pages (PIPE, MOTION, SPACE). Its lights show pipes, page,
  mouth, LFO speed and scenes, and guide each knob to the value the sound already has.
- **No keyboard needed:** Drone holds a note, Strike hits the pipes.
- Four LFOs, four scenes with a morph time, 16 patches, Vary with 16 steps of Undo, reverb with Freeze, and an audio input that
  can blow the pipes in place of steam.

## Documents

| File | For |
|---|---|
| [`docs/gaspipe-manual.pdf`](docs/gaspipe-manual.pdf) | Playing it: setup, every control, lights, recipes |
| [`docs/gaspipe-overlay.pdf`](docs/gaspipe-overlay.pdf) | Paper overlay for the MIDImix, 1:1 on A4. Control positions are still estimates: print sheet 5 first |
| [`docs/midimix.md`](docs/midimix.md) | CC and note map, lights, pickup rules |
| [`docs/design.md`](docs/design.md) | How the model works, measurements, limits, sources |

After changing a control's name, range or default, run `scripts/generate-gaspipe-manual.py` (needs pycairo).

## MIDI

Notes play the pipes on any channel, except notes 1 to 27 on the MIDImix channel (default 1), which are its buttons. Pitch bend is
per channel. CC 1 adds Overblow, CC 2 and CC 11 scale Breath, aftertouch adds Breath, CC 64 sustains. The MIDI output carries only
light messages for the MIDImix. GasPipe does not listen to Conductor, whose CC 20 to 24 are MIDImix knobs.

## Tests

```sh
cmake --build build --target downspout_gaspipe_core_tests gaspipe-vst3
ctest --test-dir build -R gaspipe
```
