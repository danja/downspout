---
title: MelGen
order: 50
bundle: melgen.vst3
kind: MIDI generator
category: generative
group: generators
role: Melody generator
screenshot: /assets/plugins/melgen.png
summary: Phrase-aware melody generator with contour, answer, structure, color, range, follow, and strict subject/answer behavior.
---

## Opinion

Sometimes it's really good, produces a convincing melody line. Often it's a bit unpredictable, likes discords.

## Functionality

MelGen creates melodic MIDI phrases with controls for contour, range, rests,
call-and-answer shape, color, and cadence behavior. The follow control lets
incoming MIDI pull the generated line toward another part without simply
copying it. High Structure with Call Answer and low Leap/Rest gives it a
Fugue-friendly tonic subject and dominant answer region.

**Inertia** (default 0, which leaves the line unchanged) adds Narmour-style melodic
implication: after a leap of three scale degrees or more the next move tends to turn
back without overshooting, and after a step it tends to continue in the same direction.
Idea from [Subsequence](https://subsystem.co/subsequence).

### v0.2

The generator was reworked after measuring it:

- **New notes** used to replace every pitch with a random degree anywhere in the
  range, which doubled the mean interval and tripled the leaps wider than a fifth.
  Vary did the same. Both now redraw pitches through the same contour, phrase and
  cadence logic, so the line stays as smooth as a freshly generated one.
- **New rhythm** did nothing on its first press and replaced the notes on later
  ones. Rhythm and pitch now come from separate random streams: New rhythm keeps
  the tune and New notes keeps the rhythm.
- Cadences used to drop to the lowest tonic in the range: 56 of 80 phrase endings
  leapt more than a fifth. They now resolve to the nearest tonic, dominant or
  mediant, and a cadence's last note is held to the end of its phrase.
- **Color** put about four in ten of its out-of-key notes on a beat, and a
  third were held a beat or more, which is where the discords came from. An
  out-of-key note is now only a short chromatic approach between beats that
  steps onto an in-key note. Downbeats and held notes stay in the scale.
- The **1/16** and **1/16 triplet** grids played straight eighths. Dense lines
  now use 16ths and triplets.
- Moving any control redrew the whole melody. It now re-fits the same line, so
  moving the control back brings the line back. Hold changes only lengths,
  Accent only velocities, Color only pitches.
- The New, Notes and Rhythm buttons did nothing in VST3 hosts.
- Some notes on block edges were sent twice, and a seek did not resync.
- The panel is now the Magneto look, with a piano-roll strip, a playhead and a
  **Randomise** button.

### v0.3

**Harmony** gives the line an implied chord progression. Pick a
**Progression** (I IV V I, I vi IV V, I V vi IV, ii V I I, I IV I V or
vi IV I V); its four chords are spread across each phrase, and Harmony sets
how often a note on a beat or a held note moves onto the chord (by one scale
step, toward the previous note). At full Harmony about 95 % of the notes on a
beat are chord notes, against about half with it off. The default, 0, leaves
every melody exactly as before. The chord names show along the piano roll.

Phrases now join: each phrase moves by octaves, keeping its shape, so it
starts near where the previous one ended. Before, a phrase placed itself
without looking back, and an inverted answer could start two octaves above
the call. Phrase starts leaping more than an octave fell by half.
