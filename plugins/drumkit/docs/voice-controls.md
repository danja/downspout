# drumkit voice controls (v0.2)

Every voice has eight controls, shown as two columns of four in the voice panel: the left column shapes the drum,
the right adds character and extra resonators. All v0.2 controls are appended after the read-only Trig outputs
(parameter indices 86-135), range 0-1, and default to the v0.1 sound: an extra resonator is off at 0 and its tail
is cleared when it is turned off; a control that replaces a fixed v0.1 constant (Snare/Clap Decay, Crash Swell,
hat Pitch, Tom Sweep, Cowbell Detune) reproduces that constant exactly at its default. `defaultsReproduceVersion01`
in `tests/drumkit_core_tests.cpp` pins the v0.1 render energies.

Shared building blocks (`include/modules/Resonators.hpp`):

- **ModalBank**: six decaying-sine modes with material ratio sets (membrane, free bar, church bell, gong,
  cymbal), struck with the hit and also fed by the dry voice; higher modes decay faster.
- **CombResonator**: a tuned feedback comb with a damped loop; feedback is set from a -60 dB ring time.
- **waveFold**, **Decimator** (sample-and-hold plus bit reduction), **RingModulator**.
- Rings stop and zero their state after ~40 ms below -100 dB, so long tails do not idle in denormals.

| Voice | Left column | Right column |
|---|---|---|
| Kick | Pitch, Decay, Drive, Punch | Transient, **Fold** (wavefolder after the drive), **Shell** (membrane modes on the pitch, up to 2.5 s), **Tunnel** (feedback comb an octave down, up to 3.7 s) |
| Clap | Density, Tone, **Decay** (60 ms-2.2 s; above the default adds a noisy room tail), **Scatter** (ragged timing and up to eight extra clappers) | Metal, **Room** (two short combs: tiled room to ringing metal box), **Ring** (ring modulation 60 Hz-3 kHz), **Fold** |
| Snare | Tone, Snap, **Decay** (50 ms-1.4 s body), **Rattle** (snare wires driven by the head) | Metal, **Ring** (membrane modes, up to 3.2 s: steel drum territory), **Tube** (comb under the shell), **Fold** |
| Crash | Bright, Decay, **Swell** (5 ms-1.6 s attack: reverse cymbal), **Wobble** (3-13 Hz flutter) | Metal, **Bell** (church-bell partials, up to 6 s), **Sizzle** (rivets), **Fold** |
| Closed / Open HH | Bright, Decay, **Pitch** (oscillators and filters ±2 octaves), **Spread** (stretches the six partial ratios apart and raises them) | Metal, **Bell** (cymbal modes: a ride-bell ping), **Fold**, **Grit** (decimation) |
| Low / High Tom | Pitch, Decay, **Sweep** (pitch-drop depth, none to 8x: tuned drum to laser zap), **Buzz** (sympathetic snare wires) | Metal, **Head** (membrane modes, up to 4 s: timpani), **Tube** (comb a fifth down), **Fold** |
| Bash | Size, Spread, Decay, Drive | Noise, Edge, **Gong** (gong modes an octave down, up to 8 s), **Scream** (output fed back into the resonators) |
| Cowbell | Tone, Decay, **Detune** (second partial 1.0-2.6, 1.45 at the default), **Bend** (starts up to three octaves sharp and dives) | Metal, **Bell** (bell partials), **Ring** (a comb that holds the note), **Fold** |
| Clave | Tone, Decay, **Bend** (resonance dives from three octaves up: a chirp), **Ratchet** (up to 11 accelerating, fading repeats) | Metal, **Wood** (free-bar modes two octaves down: marimba to xylophone), **Tube** (slit-drum comb), **Grit** |

New controls are in bold.

## Crash fix (behaviour change)

v0.1 passed the crash's band centres as 1.5-10 Hz instead of 1.5-10 kHz, so all three bandpasses clamped to 20 Hz
and the "crash" was a quiet sub-bass rumble (peak about 0.075, 47 zero crossings a second). v0.2 uses the range
in Hz, as the source comment always said: the default crash is now bright noise (peak about 0.49), so projects
that used the old crash will sound different. `crashIsBrightNoise` covers it.
