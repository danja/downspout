# Paddy

Paddy is a polyphonic MIDI instrument for slow, bell-like pads. A note draws a low
hum out of silence. The metal brightens and its beating comes into focus at one
strike, then the same bell rings out into a stereo space. Play a chord together for
one broad impact, or roll the notes for a series of overlapping arrivals.

## Playing the instrument

The default gesture takes 3 seconds to reach the strike. A tap plays the whole
gesture, including the 9-second hum decay. The strike is part of the sound, so
the host sees zero processing latency. To land a chord on a downbeat, place its
MIDI notes one Rise interval earlier.

| Control | Range | Default | What to listen for |
|---|---|---|---|
| Rise | 0–32 s | 3 s | Time from note-on to impact. Zero plays the forward bell alone. |
| Ring | 0.05–90 s | 9 s | Time for the longest hum mode to fall by 60 dB after impact. |
| Focus | 0–100% | 65% | How tightly the modes converge in phase at impact. |
| Strike | 0–300% | 25% | Level of the short clapper accent. Zero leaves the modal crest. |
| Colour | −36 to +24 dB/oct | −3 | Spectral tilt above the prime. |
| Beating | 0–1200% | 100% | Separation within each pair. Zero merges the pair. |
| Width | 0–100% | 65% | Opposing pan of the two members of each pair. |
| Space | 0–100% | 18% | Wet mix of a shared diffuse stereo tail. |
| Gate | One shot / Held | One shot | Held lets key release damp a swell or ringing note. |
| Release | 10 ms–30 s | 1.5 s | Additional 60 dB fade in Held mode. |
| Output | −60 to +12 dB | −12 dB | Final stereo gain. |
| Hardness | 0–100% | 60% | Opens the clapper low-pass filter with velocity. |
| Transpose | −48 to +48 st | 0 | Whole instrument pitch in semitones. |
| Velocity | 0–100% | 100% | Blends maximum strength into played velocity. |
| Room decay | 0.1–60 s | 4 s | Low-frequency reverb decay time. |
| Damping | 200–18000 Hz | 4000 Hz | Room feedback low-pass cutoff. |
| Pair level | 0–400% | See below | Each pair has a separate gain. |
| Pair tune | ±2400 ct | 0 | Offset from the measured ratio. |
| Pair decay | 1–800% | 100% | Scales each mode's T60 on both sides. |

Rise is linear down to zero. Ring, Release, Room decay and pair decay use
logarithmic sliders. Latch the
gesture, timbre and gate settings at note-on. Smooth Width, Space and Output
over 20 ms for continuous playing. Release is sampled when damping begins.

In Held mode a release before the crest cancels the accent and freezes the
current modal gains before fading them, so a short note cannot surge later.
After the crest, multiply the natural ring by the release fade. Holding a key
allows the bell to die away naturally. CC64 defers releases in Held mode.
CC123 releases all keys, including one-shots, with the same damping rule.
CC120 clears voices and room immediately. Repeated notes overlap, with note-offs
paired oldest first on each channel. Velocity zero is note-off.

## Sound model

Use the reduced modal equations in Carvalho, Debut and Antunes (2021),
*Physical modelling techniques for the dynamical characterization and sound
synthesis of historical bells*, pp. 10–12, equations 5–11 and Table 1.
The paper projects a clapper force onto the bell modes. Paddy uses their
free response on both sides of impact, following approach A in the reverse-bell
note. The strike approximation below replaces the coupled velocity-Verlet
simulation for real-time voices. The paper's reverse engineering refers to
recovering a bell's properties. The backwards musical gesture comes from the
second reference. [Paper](../../../docs/reference/bells.pdf) · [Reverse bells](../../../docs/reference/reverse-bells.md)

### Tuning and decay

Start with the experimental Witlockx small bell. Use the measured frequencies
directly because some printed ratios disagree with the Hz columns. Divide by
2894.95 Hz, the mean of the prime pair, to put the prime at the MIDI pitch.
Damping is a percentage in the paper. Pair gains are musical settings.

| Pair | Measured Hz | Damping % | Pair gain |
|---|---|---|---|
| Hum | 1487.6, 1490.8 | 0.02, 0.02 | 0.60 |
| Prime | 2891.8, 2898.1 | 0.03, 0.02 | 1.00 |
| Tierce | 3593.8, 3594.0 | 0.04, 0.04 | 0.38 |
| Quint | 4854.4, 4855.9 | 0.02, 0.03 | 0.23 |
| Nominal | 6048.2, 6060.8 | 0.03, 0.03 | 0.32 |

For each measured frequency h and its pair midpoint m, use
`r = (m + Beating × (h − m)) / 2894.95`, with Beating expressed as a fraction.
Set `f = r × 440 × 2^((key − 69)/12)`. At A4 the prime beats about 0.96 times
per second. Pan the pair in opposite directions with equal-power gains.
Keep both members audible in mono. Fade out modes from 0.42 to 0.48 times
the sample rate and omit higher modes.

For the damped mode equation, the amplitude decay rate is `2π f ζ`, where
`ζ = dampingPercent / 100`. Preserve the relative rates across the keyboard
by setting `w = f ζ / min(f ζ)` over all ten modes. This keeps Ring predictable
when playing chords across octaves. Split each pair gain equally. Multiply
by velocity fraction v raised to 1.4 and, above the prime, by
`10^((Colour + 6 × (v − 1)) × log2(r) / 20)`. Hard strikes sound brighter.

### One crest, two directions

For each voice let `u = (sample − strikeSample) / sampleRate` in seconds.
The strike sample is the note-on sample plus rounded Rise in samples.
Compute each mode from its distance to that sample.

~~~text
before impact   a = exp(−ln(1000) × w × (−u) / Rise)
after impact    a = exp(−ln(1000) × w × u / Ring)
both sides      x = gain × a × cos(2π f × abs(u) + phase)
~~~

The pre-strike branch is skipped for zero Rise. Fade in the first 5 ms
of a swell or half its length, whichever is shorter. Phase is a repeatable
per-mode offset in ±π/2 scaled by (1 − Focus). The oscillator retraces its
path through the same phase at the crest. Emit the crest once. This gives
an exact time mirror for equal Rise and Ring outside the fade and accent.
Unequal times stretch the envelopes while preserving pitch. Use bounded
envelopes and double-precision phasors reset at the strike. Recompute rising
levels every 64 samples to recover from inaudibly small initial values.
Limit the positive spectral tilt contribution to 24 dB per mode.

For impact use a single 0.3 ms half-sine raised to 3/2, a simplified contact
pulse inspired by the Hertz exponent in equations 10–11. Remove DC and
low-pass the accent at 200 Hz plus 16 kHz times hardness times strength.
Generate four sub-samples and average them per output sample. The paper's modal
masses, strike projections and radiation gains are unavailable for a full
reconstruction. Keep the ten measured components exposed in the dry sound.

Feed one stereo room after the voice sum. Start with an eight-line orthogonal
feedback delay network, 31–79 ms mutually distinct delays, 4 s low-frequency
decay and 4 kHz damping. Keep the direct crest audible and the wet return
decorrelated. A final tanh soft clipper bounds coherent peaks. Heavy drive produces additional harmonics.

## Panel and integration

Use a Magneto-style panel. Put a wide time plot above the controls with a
strike line, separate hum and nominal envelopes and a playhead for the newest
voice. Drag the line to edit Rise and the right edge to edit Ring. Show both
durations numerically. A small keyboard-free **Audition** button plays a C4
gesture. Group controls under **Gesture**, **Bell**, **Space** and **Output**.
Show the active voice count and peak level. Dim Release in One shot mode.

Use Genie's instrument path as a DPF reference. One MIDI input, zero audio
inputs, stereo output. A portable C++ core owns the mode table, sample-offset
event processing, 16 preallocated voices and room. Steal the quietest fading
voice first, otherwise the lowest current level with oldest as tie-breaker.
A stolen voice drops 60 dB in 5 ms. Allocate all buffers at prepare time.

DPF exposes ordinary automatable parameters and read-only outputs for voice
count, peak and playhead. Audition uses a parameter counter that fires once
per change and initialises silently on restore. Save patches through host
parameters. Activation and rate changes clear runtime voices and room while
preserving settings. Free-running seconds work with stopped transport.

## Listening and acceptance

- **Distant bronze** uses the defaults. Tap C3, G3 and D4 together. Listen
  for the hum first, a single bright arrival and slow beating in the tail.
- **Glass tide** uses Rise 7 s, Ring 15 s, Focus 20%, Strike 0%, Beating
  160% and Space 40%. Roll a high chord. Each swell should melt into the next.
- **Close bell** uses Rise 0 s, Ring 4 s, Space 0% and Strike 60%. Compare
  against a reversed dry render with equal times and Strike disabled.
- Verify dry mirror symmetry, one crest sample, measured mode frequencies,
  beating and individual T60 values. Sweep the keyboard and Beating range for
  aliasing. Render at 44.1, 48 and 96 kHz with irregular block sizes.
- Test short taps, early release, pedal, repeated keys, panic, stealing,
  maximum-polyphony peaks, finite tails and silence after cleanup. Measure
  CPU at full polyphony. Save and reopen a patch in a host and inspect a
  full-resolution standalone capture before accepting the implementation.
