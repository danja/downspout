# Dapple design notes

For what the plugin does and why it sounds as it does, read [the product page](../../../docs/pages/_products/dapple.md). This is about the implementation.

## Equation

```text
du/dt = rate (L u + focus cos(x) u + asymmetry u^2 - u^3 - unrest v)
dv/dt = rate R (u - v),  R = 0.2

d(h)    = ((1 - (h/harmonic)^2) / width)^2
L(h)    = drive - d / (1 + d / cap) + i turn(h),  cap = max(drive, 0) + 1/edge
turn(h) = drift h^3 / (1 + drift h^3 / 5)
```

Swift-Hohenberg was chosen over a two-species model (Gray-Scott, Gierer-Meinhardt) because one field with a direct "favoured harmonic" gives controls that mean something. The
prototype showed two faults in the plain equation, each fixed by one term:

| Fault | Measured | Term |
|---|---|---|
| Dull: overtones are damped as h^4 | 7 harmonics within 40 dB | Edge caps the damping: 26 at Edge 1, 42 at Edge 3 |
| Freezes: it has an energy that only falls | movement 0 once settled | Unrest, a slow recovery field |

"Movement" is the distance the harmonic magnitudes travel in a second, relative to the pattern's level. The mean of the ring is held at 0. The limit in `turn` is there because an unlimited
h^3 rotation made the solver diverge at high Drift with Edge on. The control maps to drift = 0.03 x^2.

## Several outcomes for one setting

The same settings can settle into different behaviours. For Talker, some seeds give a movement of about 12 and others about 0.6; Wobble has two states as well. Seed is therefore a sound
control, and the presets fix it. The presets' seeds were chosen to match the prototype sounds that were auditioned, and Merge's (16) because its stripes really do go on merging for seconds: most seeds just settle.

## Solver

The state is 63 harmonics. The linear part is advanced exactly and the rest with ETD2RK, evaluated on a ring of 256 points; 256 is more than 4 x 63, so the cubic term cannot alias. `v` uses the exact
solution for `u` held at its mean over the step. A pattern is advanced 400 times a second in `substepsFor()` steps, which keeps rate x (|drive| + focus + asymmetry^2 + unrest + 1) x dt below 0.25. Over
half a second that agrees with steps eight times finer to within 2 % on every preset.

A pattern whose energy leaves the range 1e-30 to 1e6 is cleared: below is silence and denormals, above can only be a blow-up. No random or extreme setting tried has reached the upper end.

## Voice

- Each pattern step is drawn as a 1024-point cycle by inverse FFT and read with cubic interpolation, fading linearly from the previous cycle over the 2.5 ms.
- Harmonics above 0.47 x the sample rate are removed when the cycle is drawn. The last one fades with pitch, so a bend cannot switch it on suddenly.
- The envelope is separate from the pattern because the pattern alone is a poor one: its attack is tied to Rate, it has no release, and with Focus up it can sustain at a negative Drive. Env to Drive joins
  them again by choice. Decay and Release are times to a thousandth.
- Bloom sets the size of the starting pattern as 10^(-3.3 bloom). Velocity adds up to 0.4 to Bloom for soft notes as well as lowering the level.
- Level is compensated by 1 / sqrt(1 + drive + asymmetry^2 / 4), since both raise the pattern's height.
- A voice that is taken over fades its last value over about 2 ms.

## Panel

DPF's VST3 bridge has no route from the processor to the editor except output parameters, so the newest voice's first 24 harmonics are 48 read-only outputs, plus the voice count. With no notes the editor runs
its own pattern from the same core code, labelled as a preview.

## Cost

Measured on the development machine, one core, 48 kHz, eight voices: about 2 % of real time at the defaults, about 28 % at the costliest settings.

## Not done

- Listening in a VST3 host, and saving and reopening a project.
- The output is mono. Reading the ring at two slightly different speeds would give a cheap stereo spread.
