# Conductor → Generator MIDI Mapping

## Overview

Conductor emits MIDI CCs on each block boundary to communicate song structure.
Generators with a **Conductor Ch** parameter can listen on a configurable channel
and apply those CCs to live controls, so generator behaviour changes automatically
as the arrangement progresses.

## Conductor output protocol

All messages are sent on Conductor's configurable output channel (default: **ch 16**).

| CC (default) | Name    | Block values (Null / Intro / Theme / Develop / Break / Reprise / Coda) |
|:---:|---------|------------------------------------------------------------------------|
| 20 | Scene   | 1 / 0 / 16 / 32 / 64 / 96 / 127                                       |
| 21 | Density | 0 / 30 / 48 / 74 / 18 / 62 / 20                                       |
| 22 | Energy  | 0 / 28 / 44 / 68 / 20 / 58 / 42                                       |
| 23 | Mutation| 0 / 12 / 24 / 54 / 38 / 32 / 8                                        |
| 24 | Reset   | 0 / 127 / 0 / 0 / 0 / 0 / 127                                         |

CCs are sent once per bar boundary when a new block starts, including a queued
jump. The five legacy scene values are retained; Theme (16) and Null (1) were
inserted around them. `include/downspout/conductor_protocol.hpp` is the shared
source of truth for this table: Conductor's editor emits it and the receivers
that decode Scene read it. CC 21–24 are absolute 0–127 control values; 127 is
both the maximum and the Reset trigger. Reset=127 marks block boundaries where
a new pattern should be generated (Intro and Coda).

## BassGen mapping

BassGen adds two new parameters:

| Parameter | Symbol | Range | Default | Purpose |
|-----------|--------|-------|---------|---------|
| Conductor Ch | `conductor_ch` | 0–16 | 0 (off) | MIDI channel to receive Conductor CCs; 0 = disabled |
| Conductor Scene | `conductor_scene` | 0–1 | 0 (off) | When on, CC 20 maps Conductor blocks to `color` |

CC→control mapping (all values scaled linearly from 0–127 → 0.0–1.0):

| CC | Conductor name | BassGen control | Notes |
|----|---------------|-----------------|-------|
| 20 | Scene | `color` | Opt-in via `conductor_scene = 1`; see table below |
| 21 | Density | `density` | Direct note-density override |
| 22 | Energy | `accent` | Higher energy → stronger accents |
| 23 | Mutation | `vary` | Higher mutation → more auto-variation |
| 24 | Reset | `actionNew` (trigger) | Fires when CC value = 127; generates a fresh pattern |

CC 20 is ignored while `conductor_scene = 0` (the default), so existing projects are unchanged.
When enabled, the shared seven-block scene table is decoded and mapped to `color`:

| Conductor block | CC 20 value | `color` |
|-----------------|-------------|---------|
| Null | 1 | unchanged (no override) |
| Intro | 0 | 0.25 |
| Theme | 16 | 0.45 |
| Develop | 32 | 0.85 |
| Break | 64 | 1.00 |
| Reprise | 96 | 0.65 |
| Coda | 127 | 0.30 |

Genre and scale remain arrangement-level decisions that the composer sets by hand.

## DrumGen mapping

DrumGen gains a MIDI input port and two new parameters:

| Parameter | Symbol | Range | Default | Purpose |
|-----------|--------|-------|---------|---------|
| Conductor Ch | `conductor_ch` | 0–16 | 0 (off) | MIDI channel to receive Conductor CCs; 0 = disabled |
| Conductor Scene | `conductor_scene` | 0–1 | 0 (off) | When on, CC 20 maps Conductor blocks to `fill` |

CC→control mapping:

| CC | Conductor name | DrumGen control | Notes |
|----|---------------|-----------------|-------|
| 20 | Scene | `fill` | Opt-in via `conductor_scene = 1`; see table below |
| 21 | Density | `density` | Overall hit density |
| 22 | Energy | `variation` | Higher energy → busier, more varied patterns |
| 23 | Mutation | `vary` | Auto-mutation rate |
| 24 | Reset | `actionNew` (trigger) | Fires when CC value = 127; generates a fresh pattern |

CC 20 is ignored while `conductor_scene = 0` (the default), so existing projects are unchanged.
When enabled, the shared seven-block scene table is decoded and mapped to `fill`:

| Conductor block | CC 20 value | `fill` |
|-----------------|-------------|--------|
| Null | 1 | unchanged (no override) |
| Intro | 0 | 0.10 |
| Theme | 16 | 0.30 |
| Develop | 32 | 0.65 |
| Break | 64 | 1.00 |
| Reprise | 96 | 0.50 |
| Coda | 127 | 0.20 |

Genre selection remains a manual choice.

## Ground mapping

Ground gains a MIDI input port and one new parameter:

| Parameter | Symbol | Range | Default | Purpose |
|-----------|--------|-------|---------|---------|
| Conductor Ch | `conductor_ch` | 0–16 | 0 (off) | MIDI channel to receive Conductor CCs; 0 = disabled |

CC→control mapping:

| CC | Conductor name | Ground control | Notes |
|----|---------------|----------------|-------|
| 20 | Scene | `tension` + phrase role override | Tier 2: Scene 0–127 → tension 0.0–1.0. Tier 3: also writes a phrase role override for the current phrase (see table below) |
| 21 | Density | `density` | Overall note density |
| 22 | Energy | `motion` | Higher energy → more melodic movement |
| 23 | Mutation | `vary` | Auto-mutation rate |
| 24 | Reset | `actionNewForm` (trigger) | Fires when CC value = 127; regenerates the whole arc |

### CC 20 scene → phrase role mapping (Tier 3)

| CC 20 value | Conductor block | Ground phrase role |
|:-----------:|-----------------|-------------------|
| 1 | Null | no override |
| 0 | Intro | Statement |
| 16 | Theme | Pedal |
| 32 | Develop | Climb |
| 64 | Break | Breakdown |
| 96 | Reprise | Answer |
| 127 | Coda | Cadence |

Other CC 20 values snap to the nearest block value. The mapping is defined in
the shared protocol header and covered by Ground's core tests.

The role is written as an override for the phrase currently playing.  Only the active
phrase is overridden; earlier phrases retain their assigned roles.

## DAW routing

1. Route Conductor MIDI output into BassGen, DrumGen, and/or Ground MIDI input.
2. Set **Conductor Ch** on each generator to match Conductor's output channel (default 16).
3. Leave generator Ch at its output channel (BassGen default 1, DrumGen default 10, Ground default 1).

The CC channel matching is done in the DPF wrapper before `processBlock`, so it is
RT-safe and requires no changes to the portable cores.

## CC number assumptions

Receivers hardcode Conductor's default CC numbers (20–24). If the user changes
Conductor's CC assignments, the generators will not follow. The *values* for each
block are no longer duplicated by hand: receivers that decode Scene use the same
`conductor_protocol.hpp` table as the editor.

## Bubbles mapping

Bubbles adds one new parameter for Conductor reception:

| Parameter | Symbol | Range | Default | Purpose |
|-----------|--------|-------|---------|---------|
| Conductor Ch | `conductor_ch` | 0–16 | 0 (off) | MIDI channel to receive Conductor CCs; 0 = disabled |

CC→control mapping:

| CC | Conductor name | Bubbles control | Notes |
|----|---------------|-----------------|-------|
| 21 | Density | `density` | Overall bubble/drip spawn rate |
| 22 | Energy | `flow` | Noise flow and wave amplitude |
| 23 | Mutation | `randomness` | Stochastic pitch jitter |
| 24 | Reset | spawn burst (trigger) | Fires when CC value = 127; immediately triggers a burst of bubble/drip events |

CC 20 (Scene) is not mapped — mode selection is a manual arrangement decision.

## Lifeform mapping

Lifeform gains one parameter, **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off). The control sits in the
bottom button row of the panel (click to cycle Off, then channels 1-16).

| CC | Conductor name | Lifeform control | Notes |
|----|---------------|------------------|-------|
| 21 | Density | `density` | How full a random pattern is |
| 22 | Energy | `velocity` | Note velocity |
| 23 | Mutation | `mutation` | Chance cells flip each generation |
| 24 | Reset | randomise (trigger) | Fires when CC value = 127; draws a fresh random pattern at the current density |

CC 20 (Scene) is not mapped. The Conductor CCs still pass through when **Pass Input** is on, so a Conductor feeding
Lifeform can keep feeding what follows. Launchpad button CCs (91-99 and 19-89) are unaffected.

## Luma mapping

Luma gains one parameter, **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off), the **Cond** button at the right
of the bottom button row.

| CC | Conductor name | Luma control | Notes |
|----|---------------|--------------|-------|
| 21 | Density | `density` | How full a scattered pattern is |
| 22 | Energy | `energy` | Note energy |
| 24 | Reset | scatter (trigger) | Fires when CC value = 127 |

CC 20 (Scene) and CC 23 (Mutation) are not mapped. The CCs still pass through when **Pass** is on. Launchpad button
CCs are unaffected.

## Polymeter mapping

Polymeter gains a MIDI input and three parameters: **Conductor ch** (`conductor_ch`, 0-16, default 0 = off) and two
master controls the CCs drive, **Density** (`density`, 0-1, default 1) and **Energy** (`energy`, 0-1, default 1). Both
masters default to "no change", so a project that does not use them plays exactly as before.

| CC | Conductor name | Polymeter control | Notes |
|----|---------------|-------------------|-------|
| 21 | Density | `density` | Multiplies every lane's Probability |
| 22 | Energy | `energy` | Scales every lane's velocity (100% = as set, 0% = 40% of it) |
| 23 | Mutation | `seed` | Spans the whole seed range, so it re-rolls the probability choices and the automaton rows |
| 24 | Reset | restart (trigger) | Fires when CC value = 127; every lane restarts from its first step at the next bar line |

CC 20 (Scene) is not mapped. The restart waits for a bar line, so a restart sent mid-bar takes effect when the bar
changes. A transport stop or jump discards a pending restart.

## Xoxolo mapping

Xoxolo gains a MIDI input and three parameters: **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off), **Density**
(`density`, shown as "Hit density") and **Energy** (`energy`), both 0-1 with a default of 1 = no change.

| CC | Conductor name | Xoxolo control | Notes |
|----|---------------|----------------|-------|
| 21 | Density | `density` | Probability that a programmed hit plays (seeded by step and lane, so repeatable) |
| 22 | Energy | `energy` | Velocity: 100% plays the programmed 100, 0% plays 40 |
| 23 | Mutation | evolve generation | Adds 0-63 generations to the Evolve layer (see the Evolve controls); has no effect on lanes that are not marked or while the rule is off |
| 24 | Reset | restart (trigger) | Fires when CC value = 127; the pattern and the evolve generation are counted from the next bar line |

CC 20 (Scene) is not mapped. The mutation shift is performance state and is not saved with the project.

## Counterpointer mapping

Counterpointer gains one parameter, **Conductor** (`conductor_ch`, 0-16, default 0 = off).

| CC | Conductor name | Counterpointer control | Notes |
|----|---------------|------------------------|-------|
| 21 | Density | `density` | How often the counter-line plays |
| 22 | Energy | `embellish` | Ornamentation around the line |
| 23 | Mutation | `short_random` | Short-range randomness |
| 24 | Reset | relearn (trigger) | Fires when CC value = 127; learns the incoming line afresh |

CC 20 (Scene) is not mapped.

## Cadence mapping

Cadence gains one parameter, **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off).

| CC | Conductor name | Cadence control | Notes |
|----|---------------|-----------------|-------|
| 21 | Density | `complexity` | Harmonic richness |
| 22 | Energy | `movement` | How much the harmony moves |
| 23 | Mutation | `vary` | Variation |
| 24 | Reset | relearn (trigger) | Fires when CC value = 127; learns the incoming harmony afresh |

CC 20 (Scene) is not mapped.

## Arpgen mapping

Arpgen gains one parameter, **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off), appended after
its status outputs. The CCs set the controls directly, as if you had moved them, so a later change on
the panel or from host automation takes over until the next CC arrives.

| CC | Conductor name | Arpgen control | Notes |
|----|---------------|----------------|-------|
| 21 | Density | `octaves` | 1-4, four equal steps over 0-127 |
| 22 | Energy | `rate` | 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32: six equal steps, slow to fast |

CC 20 (Scene), 23 (Mutation) and 24 (Reset) are not mapped. With **Pass Input** on, the Conductor's CCs
are passed through with the rest of the input.

## M-Mix mapping

M-Mix gains one parameter, **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off), appended after
Mute. As with Arpgen the CCs move the controls directly, so a later panel or automation change takes
over until the next CC.

| CC | Conductor name | M-Mix control | Notes |
|----|---------------|---------------|-------|
| 21 | Density | `bias` (Open Bias) | 0-100%: the chance a gate change opens, so higher density passes more notes |
| 22 | Energy | `maintain`, inverted | 100% to 0%: higher energy holds the gate state less often, so it changes more |

CC 20 (Scene), 23 (Mutation) and 24 (Reset) are not mapped. Non-note MIDI already passes through
M-Mix, so the Conductor's CCs continue downstream.

## Markov mapping

Markov has one parameter for Conductor reception, **Conductor ch** (`conductor_ch`, 0-16, default 0 = off).

| CC | Conductor name | Markov control | Notes |
|----|---------------|----------------|-------|
| 21 | Density | `density` | Chance a step sounds |
| 22 | Energy | `velocity` | Base velocity, 1-127 |
| 23 | Mutation | `chaos` | 0 sharpens the favourites, 1 flattens toward uniform |
| 24 | Reset | re-roll (trigger) | Fires when CC value = 127; at the next bar line the phrase count starts again with a new random draw |

CC 20 (Scene) is not mapped. A pending re-roll is dropped when the transport stops or jumps.

## Floozy mapping

Floozy accepts Conductor on **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off).
CC 20 is decoded through the shared block table into Body Type: Null and Intro → 0,
Theme → 1, Develop → 3, Break → 4, Reprise → 5, Coda → 6. CC 21–24 set Source
Level, Master Gain, Interface Intensity and reset respectively; Floozy resets at
any value of 64 or more, so Conductor's Intro and Coda Reset=127 both fire.

## Harmonic Atlas mapping

Harmonic Atlas accepts Conductor on **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off).
CC 20 selects movement from the shared block table: Null/Intro → Tonal, Theme/Develop →
Modal, Break → Chromatic, Reprise/Coda → Neo-Riemannian. CC 22 sets Tension and
CC 23 sets Inversion Range; CC 24 at 127 discards the current harmonic position.
CC 21 is not mapped.

## Melgen mapping

Melgen accepts Conductor on **Conductor Ch** (`conductor_ch`, 0-16, default 0 = off).
CC 20 selects Contour from the shared block table: Null/Intro → Wandering, Theme →
Flat, Develop → Rising, Break → Falling, Reprise → Arch, Coda → Inverted Arch.
CC 21 selects Scale, CC 22 Density, CC 23 Variation and CC 24 at 127 requests a
new phrase.

## Magneto mapping

Magneto is not a Conductor receiver. It takes ordinary controller and note
messages on the channel chosen by its **MIDI in** parameter (`midi_ch`;
0 = off, 1–16 = that channel only, 17 = all).

Notes set crankshaft speed rather than gating a voice. The note is transposed
down two octaves first, then read as a frequency and converted with
`rpm = 120 x hz`, so C1 idles near 980 rpm, C2 sits near 1960, and C4 reaches
the 9000 rpm limit. Velocity sets Throttle on the same scale as CC 1. With four cylinders the firing rate lands on the pitch
actually played, since firing rate = cylinders x engine cycle rate. Note-off is
ignored: the engine holds the last speed and load it was given and Inertia does
the rest. Under *Host Sync* a note still sets Throttle but not RPM, which Sync
owns.

| CC | Magneto control | Notes |
|----|-----------------|-------|
| 1 | Throttle | Mod wheel. Ignition energy and block vibration |
| 2 | RPM | Full 400–9000 rpm range |
| 3 | Silencing | Muffler action, 0 straight through to 1 silent |
| 4 | Growl | Cycle asymmetry |
| 5 | Straight pipe | 0.20–4.00 m |
| 6 | Turbulence | Aspiration noise |
| 7 | Output | Channel volume |
| 11 | Throttle | Expression, alias of CC 1 |

CC 1–4 are deliberately the four most audible controls because those are the
numbers [Drift](../plugins/drift/) emits from its four lanes by default, so
routing Drift into Magneto modulates the engine without configuration. Retarget
Drift's lane CCs to 5, 6 or 7 to reach the rest.

A controller moves the engine but not the on-screen slider — DPF has no
DSP-side path back to the panel. The tachometer reads the processor's live
speed, so it stays truthful under MIDI, automation or tempo control.

## Fathom mapping

Fathom is not a Conductor receiver. It takes ordinary note, controller and pitch-bend
messages on the channel chosen by its **MIDI in** parameter (`midi_ch`; 0 = off, 1-16 =
that channel only, 17 = all).

A note starts one of four voices (voice stealing; a repeated note reuses its voice).
Velocity shades the level between 60% and 100%. Note-off releases the voice unless
**Hold** is on; CC 64 (sustain pedal, 64 and above = on) drives Hold, and letting it go
releases voices whose keys are up. CC 123 releases every note, held or not; CC 120
silences everything at once and clears the delay network. Pitch bend is +-2 semitones.

| CC | Fathom control | Range |
|----|----------------|-------|
| 1 | Warp | 0-100% |
| 2 | Span | 0-100% |
| 3 | Morph | 0-100% |
| 4 | Seed | 0-100% |
| 5 | Fuse | 0-100% |
| 6 | Field | 40 Hz-20 kHz |
| 7 | Level | 0-100% |
| 8 | Notch | 0-100% |
| 9 | Mix | 0-100% |
| 10 | Time | 10 ms-0.8 s |
| 11 | Form | 0-100% |
| 12 | Feed | 0-100% |
| 13 | Shift | -500 to +500 Hz (centre off) |
| 14 | Basis | -24 to +24 semitones |

CC 1-4 are the numbers [Drift](../plugins/drift/) emits from its four lanes by default, so
routing Drift into Fathom moves Warp, Span, Morph and Seed without configuration. A
controller moves the sound but not the on-screen slider, since DPF has no DSP-side path back
to the panel.

## Trajectory mapping

Trajectory is not a Conductor receiver. It takes ordinary note and controller messages
on the channel chosen by its **MIDI in** parameter (`midi_ch`; 0 = off, 1-16 = that
channel only, 17 = all).

A note starts a voice (eight, with voice stealing); note-on re-seats the bouncing point at
**Start Position** and launches it along **Launch Angle**. Velocity scales the voice by
the **Velocity** parameter (0 ignores velocity, 1 is fully proportional). Note-off
releases the voice. CC 123 releases every held note; CC 120 silences all voices at once.

| CC | Trajectory control | Range |
|----|--------------------|-------|
| 1 | Sides | 3-12 (rounded) |
| 2 | Start Position | 0-360 deg |
| 3 | Launch Angle | 0-360 deg |
| 4 | Bounce Jitter | 0-10 deg |
| 5 | X Level | 0-100% |
| 6 | Y Level | 0-100% |
| 7 | Level | 0-100% |

CC 1-6 are the six oscillator controls in panel order, and CC 1-4 are the numbers
[Drift](../plugins/drift/) emits from its four lanes by default, so routing Drift into
Trajectory modulates the oscillator without configuration. Retarget a lane to CC 5 or 6
to reach X Level or Y Level. Start Position only takes effect on the next note; Sides and
Launch Angle also act on sounding voices (Launch Angle turns the point's heading without
moving it, so a sweep does not click).

A controller moves the sound but not the on-screen slider, since DPF has no DSP-side
path back to the panel.

## Beards mapping

Beards is both a Drift receiver and a Conductor receiver, on two separate channel
parameters (each 0 = off): **MIDI in** (`midi_ch`, 0-17, 17 = all) and **Conductor**
(`conductor_ch`, 0-16). The CCs set the controls directly, as if you had moved them; a
later panel or automation change takes over until the next CC. The panel does not
follow CC changes (DPF has no DSP-to-UI path for that).

| CC (MIDI in) | Beards control | Notes |
|:---:|----------------|-------|
| 1 | Position | Drift lane 1 default |
| 2 | Size | Drift lane 2 default |
| 3 | Density | Drift lane 3 default; 48-52% is silent |
| 4 | Dry/Wet | Drift lane 4 default |
| 5 | Shape | |
| 6 | Pitch | 0-127 spans -24 to +24 semitones |
| 7 | Feedback | |
| 8 | Reverb | |
| 9-12 | Pitch, Position, Size, Shape scatter | |
| 64 | Freeze | 64 or more freezes, 63 or less releases |

| CC (Conductor) | Conductor name | Beards control | Notes |
|:---:|---------------|----------------|-------|
| 21 | Density | `density` | Grain rate |
| 22 | Energy | `dry_wet` | More energy, more wet |
| 23 | Mutation | Position scatter, and Pitch scatter at half the value | Pitch scatter is halved so full mutation is not a 24 semitone spray |
| 24 | Reset | grain (trigger) | Fires when CC value = 127; one grain at the start of the next block |

CC 20 (Scene) is not mapped. Conductor's CCs are not passed through (Beards has no MIDI output).

## Behaviour when disabled

When **Conductor Ch** = 0, all CC scanning is skipped and existing Note On follow/dodge
behaviour (BassGen) or fully generative behaviour (DrumGen) is unchanged. The same holds for Lifeform, Polymeter and
Xoxolo: with the channel off, and the masters at their defaults, output is bit-for-bit what it was before.

## Qune mapping

Qune is an audio effect with one MIDI input and one MIDI output. Input notes are *targets*,
not synthesised voices; with **Harmony** (`harmony`) on, up to eight are also sung by the incoming voice. The output sends the quantised target as note-on/note-off (see below). The channel filter is **MIDI In** (`midi_ch`; 0 = all, 1-16 = that channel only).

| Message | Effect |
|---------|--------|
| Note on / off | Adds or releases a target note. In **MIDI chord** mode the nearest held pitch class (any octave) is the target; in **MIDI note** mode the last held note |
| Pitch bend | Moves MIDI targets and the harmony by up to **Bend Range** semitones (`bend_range`, default 2) |
| CC 64 | Sustain: released notes stay held while the pedal is down |
| CC 120, 123 | Clear every held note |

Output (`midi_out` on/off, `out_channel` 1-16, `out_velocity` 1-127): one note at a time, the
whole-semitone target including Transpose (pitch bend is not sent). On a change the new
note-on precedes the old note-off (legato). The note is released when the input stops being
pitched, when MIDI Out is switched off, when the channel changes and on reset. Sent at
detection time, so it leads the delayed audio by the reported latency.

Everything else, including Amount, Glide, Quality and Formant, is a host parameter and has no
CC. Notes are used when **Target** is MIDI chord or MIDI note, and by the harmony in any mode; in
Scale mode with Harmony off they are ignored. Harmony notes are delayed by the reported latency to
line up with the audio. **When no key is held** chooses between leaving the voice alone and falling back to
the scale. Held notes are runtime state and are not saved with the project.

## Box mapping

Box is a stereo audio effect with one MIDI input. **CC Channel** selects which
MIDI channel is listened to (1-16, default 1). Only the four fixed controllers
below are decoded; all other CCs are ignored. Values span each parameter's full
published range, using the same logarithmic track as the panel slider where the
parameter is logarithmic.

| CC | Parameter | Notes |
|----|-----------|-------|
| 1  | Body Size | 0.05–4x; plate frequency falls with size² |
| 2  | Damping   | 0.02–8x; modal T60 scales inversely |
| 3  | Soundhole | 0–300 mm; zero seals the box and removes the air mode |
| 4  | Drive     | 0–36 dB into the wood model |

These are Drift's default lanes, so Drift can drive Box with no reconfiguration.
A received CC overwrites the corresponding host parameter, so the change is
saved with the project and visible in the UI. There is no per-CC enable or
remap; use CC Channel to isolate the source.
