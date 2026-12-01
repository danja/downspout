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
summary: Pick one of the pretrained DDSP neural instruments (violin, flute, trumpet, sax, voice and six more), then breed it, four variants per round, and save what you find as a preset.
---

## Opinion

Not yet auditioned in a host. Genie is a way of finding sounds by choosing rather than by turning knobs: you hear five instruments, pick one, and get four
relatives of it; pick again and the family drifts. The sounds start from networks trained on real players, so even odd variants keep a sense of breath and bow.

## Functionality

The instruments are the DDSP-VST models from Google Magenta's [DDSP](https://github.com/magenta/ddsp) project, ported to C++: a small recurrent network turns
pitch and loudness into 60 harmonic amplitudes and 65 noise bands 50 times a second, and an oscillator bank and filtered noise make the sound. The models
ship inside the bundle (Apache-2.0).

### Breeding

- **Starters**: five instruments at a time, **More** for the rest. Each card shows a spectrum fingerprint of a short phrase, with brightness, noisiness and attack.
- **Preview** plays that phrase; **Choose** makes the sound live (MIDI plays it) and breeds four variants from it.
- Each round renders 32 candidates, rejects broken, clipping, silent or too-similar ones, and keeps the four most different. **Distance** sets how far they stray.
- **Regenerate** for four more, **Back** to undo a choice, **Save** / **Load** `.genie` presets (JSON).

A variant can change the synthesis (spectral tilt, odd/even balance, formants, inharmonicity, air, noise), the network's conditioning (pitch shift, vibrato,
loudness curve), blend in a second model, perturb the network's weights, or add tone, chorus and reverb. Each card says what moved most.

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

### Status

Instrument mode is built and covered by 69 core tests (also under ASan/UBSan), including the decoder against reference outputs from the original models,
every gene being audible, and deterministic breeding. Not yet validated in a host. An effect mode (audio in, pitch-tracked) is planned.
