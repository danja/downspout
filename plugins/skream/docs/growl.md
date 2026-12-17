# The growl stage (v0.2)

v0.1 was a saturator and a resonant low-pass in a feedback loop. Measured on a steady 43.65 Hz saw its spectrum did
not move at all (centroid 371 Hz throughout), and a sine bass came out with nothing above -47 dB: distortion, not a
growl. Growl recipes agree on what was missing: a harmonically dense source, FM, a vowel or band-pass filter moved by a
tempo-synced LFO, distortion again, then heavy multiband compression, with the sub kept apart.

## Signal path

Runs on the scream filter's output, before Mix and Output Gain.

1. LR4 split at 110 Hz. The low part is replaced by the **dry** input's low end, at the Sub level.
2. **Throat**: a delay line modulated by the note's own fundamental (dry input, low-passed at 160 Hz). This is FM with
   its sidebands on the note's harmonics. Above 50 % a flip-flop on that fundamental also gates alternate cycles, which
   adds sub-harmonics: the rattle an octave down.
3. Drive 1: the signal divided by its own envelope, offset, into an anti-aliased tanh. Any input level, and even a sine,
   becomes an uneven pulse holding every harmonic. +6 dB/octave above 450 Hz then evens out the pulse's slope.
4. Five parallel band-passes at the bass-voice formants of OO OH AH EH EE (frequencies after the Csound manual's table;
   levels much flatter than a singer's, so the upper formants cut through), interpolated along that line. Neighbouring
   bands alternate in sign, which keeps the dips between them deep. **Size** shifts them all.
5. Drive 2, again level-independent, adds harmonics around the formants: the snarl.
6. **Smash**: two bands (split at 1.8 kHz), each pulled towards a fixed level from above and below. Smash also sets how
   much of the input's dynamics come back. A gate follows the input, so silence stays silent.

**Movement**: the mouth travels From -> To and back along a shape (Sine, Open, Close, Snap, Gate, Random), one period per
Talk speed. *Each note* restarts it on an onset in the audio or any MIDI note-on; *Song beat* locks it to the song
position (free-running at the host tempo when stopped, 120 bpm if the host gives none).

## Compatibility

- Growl 0 skips the stage: output is bit-identical to v0.1 (checked against the v0.1 engine).
- New instances start with Growl at 100. Input Gain's saved text now ends in ` v2`; a project without that mark predates
  the stage and loads with Growl 0, so it sounds as it did.
- Growl is saved as DPF state like the older controls. The nine movement and voice controls are ordinary automatable
  parameters (`vowel_from`, `vowel_to`, `talk_rate`, `talk_shape`, `talk_per_note`, `throat`, `smash`, `mouth_size`,
  `sub`); `mouth` is a read-only output for the panel's marker.

## Measurements (48 kHz, 43.65 Hz input)

- Tone movement with the default patch: centroid 503-1289 Hz on a saw, 419-690 Hz on a sine.
- Inharmonic (aliased) energy with a held EE: about -34 dB below the harmonics up to 350 Hz notes. The drives use
  first-order anti-aliasing only; at these harmonic densities that was judged acceptable.
- CPU about 2 % of real time in stereo on the development machine (v0.1: about 1 %).
