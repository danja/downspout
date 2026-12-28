# GasPipe and the Akai MIDImix

The factory preset, the same one Gremlin uses: MIDI channel 1. Code: `gaspipe_midimix.hpp` / `.cpp`, which hold no audio or host code.

| Column | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | Master |
|---|---|---|---|---|---|---|---|---|---|
| Knob, top (CC) | 16 | 20 | 24 | 28 | 46 | 50 | 54 | 58 | |
| Knob, middle | 17 | 21 | 25 | 29 | 47 | 51 | 55 | 59 | |
| Knob, bottom | 18 | 22 | 26 | 30 | 48 | 52 | 56 | 60 | |
| Fader | 19 | 23 | 27 | 31 | 49 | 53 | 57 | 61 | 62 |
| MUTE (note) | 1 | 4 | 7 | 10 | 13 | 16 | 19 | 22 | |
| SOLO + MUTE | 2 | 5 | 8 | 11 | 14 | 17 | 20 | 23 | |
| REC ARM | 3 | 6 | 9 | 12 | 15 | 18 | 21 | 24 | |

BANK LEFT 25, BANK RIGHT 26, SOLO 27. SOLO has no light.

## Knob pages

| PIPE | 1 Steam | 2 Envelope | 3 Envelope | 4 Mouth | 5 Tune | 6 Bore | 7 Shape | 8 Filter |
|---|---|---|---|---|---|---|---|---|
| Top | Air/Noise | Attack | Release | Gain | Tune | Split Point | Soft/Hard | Highpass |
| Middle | Cutoff | Decay | Env Amount | Push | Fine | Split | Symmetry | Lowpass |
| Bottom | Resonance | Sustain | Keytrack | Embouchure | Harmonics | Bore | Loop Decay | Loop Release |

| SPACE | 1 Coupling | 2 Voice | 3 Stereo | 4 Ext in | 5 Reverb | 6 Rev tone | 7 Tracking | 8 Perform |
|---|---|---|---|---|---|---|---|---|
| Top | Distance | Glide | Voice Spread | Ext Mix | Size | Bass | HP Comp | Morph Time |
| Middle | Phase | Drift | Pipe Spread | Follower | Rev Decay | Treble | LP Comp | Vary Amount |
| Bottom | Detune | Velocity | Rev Spread | Chop | Pre-delay | Spin | Env Keytrack | Strike |

MOTION: columns 1 to 4 are LFO 1 to 4 Rate / Shape / Depth, columns 5 to 8 their Dest / Target / Fade-in.
Faders never change: Pipe 1 to 4, Breath, Overblow, Couple, Space, Volume.

## Buttons

| Button | Alone | SOLO held |
|---|---|---|
| MUTE 1-4 | pipe on/off | solo pipe |
| MUTE 5-8 | Drone (latch), Gust (hold), Choke (hold), Freeze (latch) | Strike, Vary, Undo, Panic |
| REC 1-4 | PIPE: edit pipe (hold one, press another for both). MOTION: LFO sync. SPACE: Pairs, Ring, Chain, Star | recall scene |
| REC 5-8 | PIPE: mouth. MOTION: LFO retrigger. SPACE: Poly, Mono, Unison, Legato | store scene |
| BANK LEFT / RIGHT | MOTION / SPACE page, and back to PIPE | the same |

## Pickup

A knob or fader controls a value while that value is the one it last wrote. After a page, pipe, scene or host change it does nothing until
it reaches or crosses the value. Meanwhile, for 0.8 s after each movement, the column's MUTE light blinks for "turn up" or its REC
light for "turn down". The master fader uses BANK RIGHT for up and BANK LEFT for down. Holding SOLO skips pickup, so SOLO + SEND ALL makes the sound match
the desk. The Knob pickup setting turns it off.

## Lights

Note On, velocity 127 or 0, same note numbers and channel as the buttons. Messages are at least 1.5 ms apart. Changes go out at once and
one light is refreshed every 0.12 s, so a desk plugged in late catches up in about three seconds.
