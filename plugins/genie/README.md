# Genie

A neural instrument you breed. Genie plays the pretrained DDSP-VST models (violin, flute,
trumpet, saxophone, sung vowels, bassoon, clarinet, trombone, tuba, melodica, sitar): a small
recurrent network turns pitch and loudness into the amplitudes of 60 harmonics and 65 noise
bands, which a harmonic oscillator bank and a filtered-noise source turn into sound
([magenta/ddsp](https://github.com/magenta/ddsp), ported to C++; no Python or TensorFlow at run time).

## Using it

1. **Preview** plays a short phrase. Browse five candidates at a time with **Prev** and **Next**.
2. Rate any candidates across the population. **+** favours a parent, **0** gives it normal
   odds, and **−** excludes it. Leave at least two eligible.
3. **Breed next** crosses pairs from the whole population. **Distance** controls the strength
   of occasional mutations. **Back** restores the previous generation and its votes.
4. **Select** any candidate to play it via MIDI. The live sound survives browsing, voting,
   breeding and Back. **Save preset** writes that sound and its performance settings to a
   `.genie` file. **Load preset** recalls it independently of the population.
   The default directory is `~/.config/downspout/genie/presets/`.

A variant can differ in its synthesis adapter (spectral tilt, odd/even balance, formant warp,
inharmonicity, harmonic limit, air, noise level and tilt), its network conditioning (pitch shift,
vibrato, loudness offset and curve), a blend with a second model, seeded low-rank perturbations of
the network weights, and an effect stage (tone, chorus, reverb).

The project stores the population, votes, page, history and live sound.

## Ports and controls

- MIDI in: notes with velocity, pitch bend (**Bend range**), sustain pedal (CC 64), CC 120/123.
- Stereo out. Set **Target** to Instrument for live MIDI or Effect for audio input.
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

Design and decisions: [docs/design.md](docs/design.md).
