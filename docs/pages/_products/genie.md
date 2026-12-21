---
title: Genie
order: 252
bundle: genie.vst3
kind: Instrument
category: instrument
group: synths
role: Neural instrument breeder
screenshot: /assets/plugins/genie.png
capabilities: [MIDI input, audio output, presets]
summary: Preview and rate neural instruments, breed the next generation and select a live MIDI sound to save as a preset.
---

## Functionality

The instruments are the DDSP-VST models from Google Magenta's [DDSP](https://github.com/magenta/ddsp) project, ported to C++: a small recurrent network turns
pitch and loudness into 60 harmonic amplitudes and 65 noise bands 50 times a second, and an oscillator bank and filtered noise make the sound. The models
ship inside the bundle (Apache-2.0).

### Breeding

1. **Preview** plays a short phrase. Browse five candidates at a time with **Prev** and **Next**.
2. Rate any candidates across the population. **+** favours a parent, **0** gives it normal
   odds, and **−** excludes it. Leave at least two eligible.
3. **Breed next** crosses pairs from the whole population. **Distance** controls the strength
   of occasional mutations. **Back** restores the previous generation and its votes.
4. **Select** any candidate to play it via MIDI. The live sound survives browsing, voting,
   breeding and Back. **Save preset** writes that sound and its performance settings to a
   `.genie` file. **Load preset** recalls it independently of the population.

A variant can change the synthesis (spectral tilt, odd/even balance, formants, inharmonicity, air, noise), the network's conditioning (pitch shift, vibrato,
loudness curve), blend in a second model, perturb the network's weights, or add tone, chorus and reverb.

### Parameters

| Control | Range | Default |
|---|---|---|
| Attack / Decay / Release | 1-2000 / 1-4000 / 5-5000 ms | 40 / 200 / 250 ms |
| Sustain | 0-1 | 0.8 |
| Loudness (network input) | -40-0 dB | -10 dB |
| Velocity range | 0-30 dB | 18 dB |
| Tune, Bend range | ±100 ct, 0-24 st | 0, 2 st |
| Glide | 0-2000 ms | off |
| Voices | 1 (mono legato)-8 | 6 |
| Output | -60-+12 dB | -6 dB |
| Distance | 0-1 | 0.5 |

### Playing it

MIDI notes with velocity, pitch bend, sustain pedal (CC 64), CC 120 and 123. The envelope drives the network's loudness input, so a soft note is a different
timbre, not just quieter. About 27 % of a core for eight voices. The breeding session is saved with the project.
