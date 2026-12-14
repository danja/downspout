---
title: BassGen
order: 10
bundle: bassgen.vst3
kind: MIDI generator
category: generative
group: generators
role: Bassline generator
screenshot: /assets/plugins/bassgen.png
summary: Transport-synced bassline generator with style, scale, Moroder/Fugue/Jazz/Descending genres, variation, color, and MIDI follow/dodge controls.
---

## Opinion

Not bad at all. Excels at very repetitive patterns (Conductor & Ground are useful adjuncts). I'm a bit bored of the ones it defaults to.

## Functionality

BassGen creates monophonic bass parts that follow host transport and saved
pattern state. It can regenerate or mutate rhythmic material, choose from
scale/style controls, add harmonic color, and use incoming MIDI context to
follow or avoid drum and bass hits. Input matching can use an exact note, a
whole channel, or any note, with sensitivity for guided companion parts from
sources such as Ground. Its Jazz mode outlines ii-V-I-turnaround
movement with chord-tone targeting, dominant color, chromatic approaches, and
simple enclosures. Its Fugue mode uses a tonic subject, dominant answer,
episode, and tonic pedal/cadence shape for Bach-like continuo movement.
Moroder mode makes short, bright, repetitive subdivision-pulse bass lines with
slider-shaped holes and color turns. Descending mode plays one line down the
scale across the pattern, ending on the root; Color sets how much it wanders
from a strict staircase. Descend/bar restarts that line in every bar. Incoming
note velocity blends into emitted velocity when Follow/Dodge matches the input,
both at matched pattern-note boundaries and for injected notes.

**Swing** delays the off-steps of a straight 1/8 or 1/16 grid (about 67 % is a
triplet shuffle). **Slide** holds a share of notes into the next one with an
overlapping note-on, so a mono synth with legato or portamento glides, the way
acid lines do; a slide to the same pitch is a tie.

Turning a control no longer throws the bassline away: the pattern re-fits the
same generation, so moving a knob back restores the line, Accent only changes
velocities, and a held note is not retriggered by automation or Conductor CCs.
Use **New**, **Notes** or **Rhythm** (or Vary) when you want new material.

Riffs now repeat: **Repeat** (Auto by default) loops a one- or two-bar cell
and ends the pattern with a turnaround that leads back to the root, so a line
sounds like a bass part rather than a stream of notes. Pentatonic, blues and
bebop scales keep the root and fifth on the strong beats, House and Electro jump
octaves, and **Randomise** dials in a new sound without touching the key,
length or MIDI routing.

The panel shows the line as a strip, with the playing step highlighted.
**Key Follow** lets a chord track steer the bass: it moves Root to the lowest
note held on the **Guide Ch** (default 1; set it Off so a keyboard on channel 1
leaves the line alone). Conductor changes now show up in the panel and in host
automation.

### Conductor integration

Set **Conductor Ch** (0 = off, 1–16) to receive Conductor's section CCs on
the matching channel. Conductor CC 21 drives density, CC 22 drives accent,
CC 23 drives variation rate, and CC 24 (value 127) triggers a new pattern.
**Conductor Scene** is an appended on/off parameter (default Off). When On,
CC 20 maps Conductor's editable blocks to Color: Intro 0.25, Theme 0.45,
Develop 0.85, Break 1.0, Reprise 0.65 and Coda 0.30; Null leaves Color
unchanged. It is ignored by default so existing projects behave exactly as before.
Route Conductor's MIDI output to the BassGen track and match the channel
(Conductor default output channel is 16). See [MIDI Mapping](../../midi-mapping.md).

### Status

This works quite nicely for short, repetitive phrases. Its tracking of input midi still needs more work.
