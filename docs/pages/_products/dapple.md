---
title: Dapple
order: 254
bundle: dapple.vst3
kind: Instrument
category: instrument
group: synths
role: Reaction-diffusion synthesiser
screenshot: /assets/plugins/dapple.png
capabilities: [MIDI input, audio output]
summary: An eight-voice synthesiser whose waveforms grow like the markings on an animal's coat. Turing's reaction-diffusion idea draws stripes on a ring, the ring is one cycle of the sound, and a few controls decide how the stripes grow, sharpen, merge and move.
---

## Opinion

Not yet auditioned in a host. Most synthesisers move a finished waveform through a filter; here the waveform itself is alive, and the envelope of a note
is partly the story of a pattern growing. Expect it to be best at evolving tones, vocal buzzes and restless drones. It is not a precise
tool: the same settings can end up in different places from a different starting pattern, which is what the **Seed** control is for.

## How it works

### Turing's idea

In 1952 Alan Turing asked how a uniform ball of cells could ever become striped or spotted. His answer needed only two substances. One encourages
its own production, and also the production of a second, which holds the first back. The trick is that the second spreads faster. A small
chance surplus of the first then builds itself up locally, while the inhibitor that it makes runs ahead and stops the same thing happening nearby. The
result is peaks at a regular spacing: stripes, spots, or the dapples on a horse.

The important part for sound is that the spacing is not drawn by anyone. It comes from the rates of growth and spreading. Change a rate and the
pattern reorganises itself.

### The ring

Dapple grows such a pattern on a ring of 256 cells, and treats **one trip round the ring as one cycle of a waveform**. A dark stripe is a crest, a pale
gap is a trough. An oscillator reads round the ring at the pitch of the note, 220 times a second for the A below middle C, while the pattern itself changes far more
slowly. Because a ring has no ends, the waveform always joins up without a click. (Reading a slowly moving shape at audio rate is known as
scanned synthesis, from work by Bill Verplank, Max Mathews and Robert Shaw, who used a vibrating string where Dapple uses chemistry.)

A pattern of five stripes round the ring repeats five times a cycle, which is the fifth harmonic. So "which stripe spacings grow?" and "which harmonics
grow?" are the same question, and a single curve answers it:

![Bar chart of growth rate against harmonic: harmonics 3 to 6 grow, the others fade]({{ '/assets/dapple/growth.png' | relative_url }})

Every note starts from a faint random pattern containing all the harmonics. Those inside the hump grow, those outside it fade, and the note's
tone emerges from the noise. **Harmonic** moves the hump along, **Drive** raises or lowers the whole curve, and **Width** makes the hump broader.

Left there, growth would never end. A term that pushes back harder the larger the pattern gets brings it to rest at a certain height. That term also squares off the
stripes, which adds overtones that were never fed.

### Hearing the note

There is a catch. Five *equal* stripes contain only harmonics 5, 10, 15 and so on, and the ear hears that as a note five times higher. **Focus** solves it by
making growth stronger at one side of the ring than at the other:

![Two waveforms and their harmonics: five equal stripes give harmonics 5, 10 and 15 only; with Focus the stripes gather in the middle and every harmonic appears]({{ '/assets/dapple/focus.png' | relative_url }})

Now the ring looks different all the way round, so it repeats once per cycle and every harmonic is present, the first included. The burst of ripples
within each cycle is also very like what a voice does, which is why sweeping **Harmonic** can sound like changing vowels.

### Keeping it alive

A Turing pattern grows, tidies itself up and then stops, and a sound that stops changing is soon dull. Two controls prevent that:

- **Unrest** adds a slow second substance that follows the pattern and works against it. A stripe that has stood too long is worn away, and new ones
  take its place. In between, the pattern has to keep moving.
- **Drift** turns each harmonic slowly round the ring, the high ones faster, so the shape keeps changing as they pass each other.

These are the first five seconds of three presets. Time runs from left to right and each column is the ring cut open and laid flat, exactly as in the plugin's
**Stripes over time** view:

![Three stripe maps over five seconds. Merge: two stripes join and a new one opens in the gap. Talker: new stripes keep arriving. Shimmer: one broad band slides round the ring]({{ '/assets/dapple/stripes.png' | relative_url }})

### From stripes to notes

Each voice grows its own pattern, 400 times a second, and fades smoothly from each state to the next. Harmonics too high for the sample rate are left out before the
ring is read, so high notes stay clean. An ordinary attack, decay, sustain and release then shapes the volume, so a note always starts
when you play it and always ends, whatever the pattern is doing. **Env to Drive** lets the same envelope feed the pattern too: set **Drive** below zero and **Env to Drive** above it, and
the stripes grow with the note and dissolve on release, high harmonics first.

For the mathematically inclined: the ring follows a Swift-Hohenberg equation, a compact stand-in for a two-substance Turing system that forms the same kind of
patterns with fewer numbers to set.

```text
du/dt = rate x ( L u + focus cos(x) u + asymmetry u^2 - u^3 - unrest v )
dv/dt = rate x 0.2 (u - v)

growth of harmonic h:  L(h) = drive - d / (1 + d / cap),   d = ((1 - (h / harmonic)^2) / width)^2
```

`u` is the height of the pattern, `v` the slow substance behind Unrest, and `cap = drive + 1 / edge` (with a negative Drive counted as 0) limits how hard high harmonics are
damped. The plain equation damps them so strongly that it sounds dull; **Edge** is the cure. The linear part is solved exactly for each harmonic, which is what makes it cheap enough to
play. The [design notes](https://github.com/danja/downspout/blob/main/plugins/dapple/docs/design.md) have the details.

## Functionality

### Playing it

Pick a preset from **Start from**, then change **Harmonic**, **Unrest** and **Rate** to hear the most. When nothing is playing the panel shows a preview of the
pattern for the current settings; when you play, it shows the newest note.

| Preset | What it does |
|---|---|
| Dapple | the default: chevrons that keep arriving |
| Bloom | grows from almost nothing, then rests |
| Talker | a vocal buzz with moving notches |
| Wobble | a regular pulse, a few times a second |
| Swarm | many fine stripes, never settling |
| Shimmer | one broad band sliding round the ring |
| Merge | stripes that slowly join and make room for others |
| Pluck | Drive below zero: a bright start that dies to a few low harmonics |

### Controls

| Control | Range | Default | Effect |
|---|---|---|---|
| Harmonic | 1-16 | 5 | the number of stripes favoured, heard as a formant |
| Drive | -1 to 3 | 0.5 | growth; below 0 the pattern dies away (unless Focus is strong) |
| Focus | 0-2 | 1.2 | gathers the stripes at one side, and restores the fundamental |
| Edge | 0-6 | 1.5 | sharper stripes and more overtones |
| Unrest | 0-4 | 2 | keeps the pattern moving; strongest together with Focus |
| Rate | 0.5-200 a second | 12 | speed of growth and movement |
| Width | 0.3-8 | 2.5 | how many harmonics are fed |
| Asymmetry | 0-3 | 0.4 | makes crests and troughs differ, which adds even harmonics |
| Drift | 0-1 | 0 | slides the high harmonics round the ring |
| Bloom | 0-1 | 0.3 | how small the starting pattern is, so how long it takes to appear |
| Seed | 0-99 | 1 | which starting pattern; 0 gives every note a new one |
| Attack, Decay, Sustain, Release | 1-5000 ms, 5-10000 ms, 0-1, 5-10000 ms | 10, 600, 0.8, 300 | the volume of each note |
| Env to Drive | -2 to 2 | 0 | how much the envelope adds to Drive |
| Velocity | 0-1 | 0.6 | softer notes are quieter and bloom more slowly |
| Bend range | 0-24 st | 2 | pitch bend, followed separately on each MIDI channel |
| Level | 0-1 | 0.7 | output |

MIDI notes with velocity, pitch bend, the sustain pedal (CC 64), and CC 120, 121 and 123. Eight voices; a ninth note takes the oldest, released ones first. The output is mono, the same on
both channels: follow it with a chorus or reverb for width.

### Status

The solver agrees with the Python prototype it was developed in, and tests cover growth rates, tuning, aliasing, stability across the control ranges, the envelope, voices and
MIDI. Eight voices took about 2 % of one core at the default settings and under 30 % at the most expensive on the development machine. The standalone has been played with real MIDI. It has not yet been
listened to critically or validated in a VST3 host.
