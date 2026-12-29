# GasPipe design

## Shape of the code

| File | Job |
|---|---|
| `gaspipe_params.hpp` | One table of every control, used by the DSP, controller, wrapper, UI and manual |
| `gaspipe_engine` | Voices, pipes, coupling, LFOs, external input |
| `gaspipe_reverb` | Eight-line feedback network |
| `gaspipe_midimix` | Controller map, pages, pickup, lights |
| `gaspipe_processor` | MIDI, one-shot requests, scenes, undo, state text |
| `gaspipe_patches`, `gaspipe_text` | Factory sounds, value and button text |

## One pipe

`steam -> mouth -> delay -> stiffness all-passes -> saturator -> high-pass / low-pass -> back to the mouth`

- **Steam** multiplies the blown air by the pipe's own wave, plus a direct feedback path. This is a reading of the block diagram in the Steampipe
  manual, not Erica Synths' code.
- **Flue** is an air jet through a clamped cubic, **Reed** a pressure-controlled reflection, **Lip** a two-pole lip resonance that opens the mouth. The
  shapes follow STK's Flute, Clarinet and Brass. All three are reworked so they stay in tune inside this loop.
- **Bore** blends a full-period reflection with an inverted half-period one. The fundamental keeps its gain while even harmonics fade.
- **Split** joins two delays by a rotation. It adds no energy.
- **Overblow** steps Flue and Lip through partials 1, 2 and 3 and raises the loop's high-pass. Steam climbs by the high-pass alone.
- **Couple** passes each pipe's output to its neighbours through a delay set by Distance, turned by Phase.

Loops run at 2x below 88.2 kHz, with a 47-tap half-band decimator. Controls update every 32 frames, the reverb runs at the host rate.

## Tuning

`tuneLoop()` shortens the delay by what the filters and all-passes add. One figure for the fundamental was not enough: with a high Highpass or a
raised Overblow another harmonic sets the pitch. So the delay of 12 harmonics is averaged, weighted by loop gain and by how strongly each mouth drives
that harmonic, and voted by which of the first four is likely to speak:

| Mouth | Weight of harmonic k |
|---|---|
| Lip | first only |
| Reed | `gain / k^(1 + 0.8 * (highpass octaves + 4))` |
| Flue | `gain / k^2` |
| Steam | `gain / sqrt(k)` |

These weights, and the small phase corrections for Flue and Lip, were fitted to measurements. They are not derived from theory.

## Measured

| What | Result |
|---|---|
| Tuning, notes 36 to 84, at 44.1, 48 and 96 kHz | worst +3.8 cents (test limit 5) |
| Two Steam pipes 20 cents apart, Couple 70 % | within 2 cents of each other |
| 32 pipes at 48 kHz, every loop stage in use | 12 % of one core on the development machine |
| 16 patches | within 1.4 dB (struck ones matched by peak) |

Random patches stay finite and bounded, silent voices fall asleep, and output does not depend on block size.

## Keeping it cheap

- **Denormals.** Dying loops and envelopes end in numbers that x86 handles many times slower. `NoDenormals` switches them off during `render()`, because not every host does. Before that, eight held notes of Iron String cost 30 % of a core once they had died away, against 4 % now.
- **Starting notes.** Delay lines are emptied by forgetting: `Line::valid` counts the real samples, and older ones are zeroed only when a read is about to reach them. Wiping a voice's lines touched 768 KB.
- **Tuning is solved in full every 32 samples.** Rescaling the last solution on a steady note saved a fifth of the load, but changed Lip pipes and coupled patches by up to 3.8 dB in one band, so it was dropped.
- **Panel.** Meters redraw the whole panel, so `uiIdle()` limits them to 20 frames a second. Controls still redraw at once.
- **Clicks.** A changed mouth, a pipe switched during a note and a voice moving across the stereo field are each smoothed over a few milliseconds. New notes keep their full attack.

## Limits

- Overblow, extreme Embouchure and strong coupling move the pitch, as in real pipes. The panel shows the error in cents.
- Reed and Lip do not speak at very low Breath. Lip can break up at the lowest Embouchure.
- Highpass stops at -4 octaves: below that the loop motorboated.

## State

Ordinary parameters are saved by the host. The `scenes` state holds the four scenes as text (`gaspipe 1`, `scene n flag`, `symbol value` lines,
`end`). Damaged text is rejected whole, unknown names are skipped, values are clamped.

One-shot actions (Strike, Vary, Undo, Panic, scenes) are request counters, because DPF's VST3 bridge does not pass trigger parameters on. DPF
restores state first and parameters after it, possibly while audio runs. For 0.4 s after scenes arrive, changed counters and patch
numbers are therefore taken as restored values, not presses.

## Sources

- Steampipe manual, July 2025, and the [Sound On Sound review](https://www.soundonsound.com/reviews/erica-synths-steampipe)
- STK [Flute](https://github.com/thestk/stk/blob/master/src/Flute.cpp), [Clarinet](https://github.com/thestk/stk/blob/master/include/Clarinet.h),
  [ReedTable](https://github.com/thestk/stk/blob/master/include/ReedTable.h), [Brass](https://github.com/thestk/stk/blob/master/include/Brass.h)
- [Smith, single-reed waveguide](https://ccrma.stanford.edu/~jos/pasp/Digital_Waveguide_Single_Reed_Implementation.html)
- [Rauhala and Valimaki, dispersion filters](https://dafx.de/paper-archive/details/n4Qv1ScD_VbmqShsq0ZVQQ)
- [Sawicki, organ pipe synchronisation](https://arxiv.org/html/2504.00556v1)
- MIDImix map: [Modality](https://github.com/ModalityTeam/Modality-toolkit/blob/master/Modality/MKtlDescriptions/akai-midimix.desc.scd),
  [tstriker](https://github.com/tstriker/akai-midimix), [MIDIMixD](https://github.com/billmoser/MIDIMixD); size from [Thomann](https://www.thomann.co.uk/akai_midimix.htm)

## Not yet checked

By ear, on a real MIDImix, or in REAPER. Carla was used with a simulated desk: knobs, faders, buttons, lights, panel, and save and reopen.
