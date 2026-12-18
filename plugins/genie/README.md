# Genie

A neural instrument you breed. Genie plays the pretrained DDSP-VST models (violin, flute,
trumpet, saxophone, sung vowels, bassoon, clarinet, trombone, tuba, melodica, sitar): a small
recurrent network turns pitch and loudness into the amplitudes of 60 harmonics and 65 noise
bands, which a harmonic oscillator bank and a filtered-noise source turn into sound
([magenta/ddsp](https://github.com/magenta/ddsp), ported to C++; no Python or TensorFlow at run time).

## Using it

1. **Choose a starter.** Five slots show five instruments, each with a spectrum fingerprint.
   **Preview** plays a short phrase; **More** shows the next five. **Choose** makes one the live
   sound, the one MIDI plays.
2. **Breed.** Genie renders 32 candidate variants of the live sound, throws out broken ones
   (non-finite, clipping, silent, or too close to the parent) and offers the four that differ most
   from the parent and from each other. **Distance** sets how far they may stray, from subtle to wild.
3. **Repeat.** Preview the variants, **Choose** one to breed from it, **Regenerate** for four more,
   **Back** to undo a choice.
4. **Save / Load** a `.genie` preset (JSON) at any point; presets default to
   `~/.config/downspout/genie/presets/`.

A variant can differ in its synthesis adapter (spectral tilt, odd/even balance, formant warp,
inharmonicity, harmonic limit, air, noise level and tilt), its network conditioning (pitch shift,
vibrato, loudness offset and curve), a blend with a second model, seeded low-rank perturbations of
the network weights, and an effect stage (tone, chorus, reverb). Each card names the genes that
moved most from the parent.

The breeding session (parent, variants, Back history) is saved with the project.

## Ports and controls

- MIDI in: notes with velocity, pitch bend (**Bend range**), sustain pedal (CC 64), CC 120/123.
- Stereo out. No audio input yet: **Target** = Effect is reserved for a later phase.
- Performance: Output, Attack, Decay, Sustain, Release (envelope into the network's loudness
  input), Loudness, Velocity, Tune, Bend range, Glide, Voices (1 = mono legato, up to 8).
- Breeding: Distance, Target.
- Outputs: sound status, preview playing, active voices, output peak.

About 27 % of a core for eight voices.

## Breeding without a host

`genie_breed` breeds from the command line: `starter`, `breed` (a preset, a seed and a Distance),
`render` and `models`, each writing `.genie` presets with a WAV of the probe phrase and printing a
JSON report. See [docs/design.md](docs/design.md), "Breeding from the command line".

## Models

The models ship inside the bundle (`genie.vst3/Contents/Resources/models`, float16, about
40 MB) under Apache-2.0; see `models/LICENSE` and `models/README.md`. Extra `.gmodel` files placed
in `~/.vst3/genie-data/models` appear as more starters.

## Status

Instrument mode is built: core (70 tests, ASan/UBSan clean), DPF wrapper, UI with a breeding
worker thread. Not yet validated in a host. Effect mode (audio in, pitch tracking) is phase 6.
Design and decisions: [docs/design.md](docs/design.md).
