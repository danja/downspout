# Qune

Stereo pitch quantiser. It tracks the pitch of a voice or a single-note instrument and
moves it to the nearest note of a chosen scale, or to the MIDI notes you hold. Three
quality tiers trade latency against smoothness, formants can be kept or moved, and a glide
control chooses between hard-tuned steps and a slide. Hold a MIDI chord with **Harmony** on
and the same voice sings those notes as well.

Magneto look: header, accent-banded panels, sliders and steppers, a dropdown for the scale
list, and a scrolling pitch trace showing what was heard and where it was sent.

## Signal flow

```
in L/R ─┬─ mono sum ─ pitch tracker ─ target note ─ glide ─ shift ─┐
        └────────── shifter (Fast / Good / Best) ◄───────────────┘ ─ mix ─ lead level ─┐
                                                                                       + ─ level ─ out L/R
MIDI chord ─ up to 8 voices, each a shifter from the sung pitch to its key ─ harmony ──┘
```

One pitch is tracked from the sum of the two channels and applied identically to both, so
the stereo image and level difference survive. Unvoiced sound (breath, consonants, silence)
is passed through unchanged. Polyphonic input is not supported: the tracker follows one
pitch.

## Controls

| Control | Meaning |
|---|---|
| Root, Scale | Key and one of 24 scales (see `docs/scales.md`; ordering is the canonical one used by plank, sprout and markov) |
| Take notes from | **Scale**: snap to the scale. **MIDI chord**: snap to the nearest held pitch class, in any octave. **MIDI note**: sing the last note played |
| When no key is held | **Bypass** leaves the voice alone, **Use scale** falls back to the scale |
| MIDI input | All channels, or one |
| Pitch bend range | Semitones for MIDI pitch bend (applied to MIDI targets) |
| MIDI out | Sends the target note as MIDI note-on/note-off while a pitch is corrected, one note at a time, legato. Channel and a fixed velocity are set alongside |
| Amount | -100 to +200 %. 0 leaves the pitch alone, 100 % lands it on the note. Above 100 % overshoots the note; negative values push the pitch away from it, for scrambled, detuned effects (shift is limited to +-24 st) |
| Glide | 0 = off (notes step at once); longer times slide between notes and let some vibrato through |
| Stickiness | Cents a pitch must travel past the halfway point before the target moves to the next note; the default is 30 cents, which keeps a held note stable through small drift |
| Transpose | Whole semitones added to the target. With Amount at 0 this is a plain transposer |
| Voicing | How noisy a sound can be and still count as pitched |
| Quality | Fast, Good or Best (below) |
| Pitch range | Bass 40-400 Hz, Voice 90-900, Lead 160-1600, Wide 40-1600. Narrower is cheaper and, in Good, faster |
| Formants | **Follow pitch** (resampler-style) or **Preserve** the spectral envelope. Good and Best only |
| Formant shift | Moves the envelope by up to +-24 semitones (chipmunk to monster) on top of the mode. Good and Best only |
| Mix, Level | Dry/corrected balance (dry is delayed to match) and output gain |

## Harmony

Switch **Harmony** on, hold a chord on the MIDI input and sing. Each key gets its own voice,
made by shifting the incoming voice to that key.

Nothing is generated, so timing comes from the performance:

- **Chord held first:** nothing sounds until you sing. The harmony then starts, swells and
  stops with each sung note.
- **Chord played or changed during a held note:** the voices fade in, or cross over, at that
  moment, over the **Fade** time. Keys are delayed by the plugin's latency, so a chord lands on
  the syllable it was played with, live or from a recorded MIDI track.
- **You change note while the chord stays:** the harmony holds the chord.
- **Breath and consonants** stay with the lead, so they do not pile up.

| Control | Meaning |
|---|---|
| Harmony | Off (default) or on. Keys already held are picked up |
| Octave | **As played**: the notes you hold, moved by octaves only when more than 24 semitones from the voice. **Near voice**: each note in the octave closest to the singer |
| Harmony, Lead voice | Levels. Lead voice at the bottom is off, leaving the harmony alone |
| Fade | Fade-in and fade-out of a key, 1 to 1000 ms |
| Spread | Stereo width. Voices are made from the mono sum and panned |
| Vibrato | How much of the singer's vibrato and small slides the harmony copies |
| Humanise | Small tuning offsets, slow drift and up to 25 ms of lateness, different for each voice. The lateness is set when a voice starts |
| Formant | 0 keeps the singer's own formants on every note; 100 % lets them follow the pitch (small voices high, large voices low). Good and Best only |
| Velocity | How much key velocity sets each voice's level |

**Good is the tier to use for harmony.** It holds the chord through the singer's note changes;
Best smears fast singing, and Fast has no look-ahead, so its harmony slips for about 20 to 35 ms
at each change and starts slightly late.

The lead is still whatever **Take notes from** says. The usual setting is **Scale**, or Amount 0
for an untouched lead. With MIDI chord or MIDI note the lead lands on a key that a harmony voice
is singing too, which doubles it. Amount, Glide, Transpose, Formant shift and Mix act on the lead
only; pitch bend moves the harmony as well.

## Quality tiers

| Tier | Algorithm | Latency | Formants | Notes |
|---|---|---|---|---|
| Fast | Pitch-synchronous splice delay line | about 4 ms nominal; the read head sits anywhere from a fraction of a millisecond to one period plus 3 ms | follow pitch | Cheapest. Best for live monitoring. At ratio 1 it is a plain delay |
| Good | Time-domain PSOLA, fractional pitch marks, normalised overlap | 2.4 periods of the range's lowest note: Lead 16 ms, Voice 28 ms, Bass and Wide 61 ms (at 48 kHz) | preserved, or moved by Formant shift | Clean on voice and monophonic instruments. Big downward shifts (more than about 4 semitones) squeeze the window and sound rougher |
| Best | Phase vocoder, peak locking, cepstral formant correction | 2048 samples at up to 50 kHz, scaled up at higher rates, about 43 ms | preserved, or moved by Formant shift | Smoothest on breathy, noisy or slightly polyphonic sound. Highest latency |

The latency in use is shown in the header, reported to the host, and used to delay the dry
path. Changing Quality or Pitch range fades the output out for about 10 ms around the
change, because it changes the latency of both paths.

## MIDI

Notes in: a note is a target for the lead, for the harmony, or both; nothing is synthesised. Pitch bend moves MIDI
targets. CC 64 (sustain) holds released notes. CC 120 and 123 clear held notes. There are
no other CC mappings; every control is a host parameter, so automate those.

Notes out: the whole-semitone target (including Transpose, excluding pitch bend) is sent as a
note-on when it is first found or changes, with the new note-on placed before the old
note-off so a mono synth plays legato. Note-off follows when the sound stops being pitched,
and when MIDI Out is turned off, the channel changes, or the plugin is reset. The message is
timed at detection, so it leads the delayed audio by the reported latency.

## Documented assumptions

- **State.** None. Every setting is a parameter, which DPF saves by symbol. Activation and
  sample-rate change clear the audio and MIDI state only, never the patch.
- **Transport.** Not used. The effect has no tempo behaviour.
- **MIDI.** One MIDI input. Held notes are runtime state, not saved. MIDI events are applied
  at their sample position by splitting the host block.
- **UI.** The panel shows live pitch, target, shift, latency and the eight harmony notes
  through output parameters, because DPF has no DSP-to-panel path for incoming MIDI. The trace samples
  those at about 33 Hz.
- **Block size.** Control updates run on a 32-sample grid that restarts at each host block
  edge, so output differs by rounding-scale amounts between host block sizes.

- **Parameter order.** The harmony parameters come after the original status outputs, so
  projects and automation saved with earlier versions keep their meaning. With Harmony off the
  output is the same as before, except that Fast is now in tune on large downward shifts.

## Known limits

- One pitch at a time. Chords, dense mixes and heavily distorted sound confuse the tracker.
- The first 10-30 ms of a new note can be corrected using the previous note's analysis.
- A large jump in pitch must repeat for two hops (about 8 ms) before it is believed, which is
  what rejects octave errors; a very fast legitimate leap is delayed by that much.
- Fast at Mix below 100 % is a creative blend rather than an aligned one, since the wet
  delay is not constant.
- Wide range at 96 kHz is the heaviest case; see `docs/design.md` for measured load.

See `docs/design.md` for the algorithms, the measurements behind the numbers above, and
what is still untested.
