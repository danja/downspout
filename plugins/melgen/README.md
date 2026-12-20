# melgen

`melgen` is a phrase-aware MIDI melody generator derived from the proven
`bassgen` transport, state, and DPF wrapper architecture.

The musical core is new:

- scale-degree melody generation rather than bassline generation;
- explicit phrase metadata in pattern state;
- period forms: free, `A A`, `A B`, `A A'`, call/answer, and `A B A`;
- contour control: wandering, flat, rising, falling, arch, inverted arch;
- answer transforms: related, same, transpose, invert, compress, expand;
- a `Structure` control that moves from stochastic line generation toward
  stricter phrase derivation and cadence behavior.
- a `Follow` control that lets incoming MIDI notes pull generated pitches
  toward another line, such as `bassgen`, without copying it exactly.
- a `Color` control that increases melodic tension through wider scalar
  movement, phrase mutation, chromatic approaches, and simple enclosures.
- a strict, Fugue-friendly region of the existing phrase controls: `Call Answer`
  period, high `Structure`, and low `Leap`/`Rest` produces a tonic subject and
  dominant answer without adding a separate genre selector.
- scale choices include minor, major, Dorian, Phrygian, Mixolydian, harmonic
  minor, Lydian, melodic minor, whole tone, altered, diminished, bebop,
  pentatonic, blues, Locrian, and Phrygian dominant colors.

Current status:

- portable core exists;
- deterministic core tests exist;
- DPF/VST3 MIDI-input and MIDI-output wrapper exists;
- custom NanoVG UI exists, with `Line Shape` controls separated from
  `Phrase Structure` selectors and action buttons;
- install script enables `melgen` by default.

UI notes (Magneto look since v0.2; 1000x800 since v0.3):

- `MELODY`: a piano roll of the loop with a playhead, from read-only outputs
  (`play_step`, `strip_layout`, `strip_0`..`strip_63`; loops over 192 steps
  show one cell per 2 or 3 steps), plus `New`, `New notes`, `New rhythm`,
  `Randomise` and `Lock`. With Harmony on, the implied chords are named along
  the top. The roll is editable, as in BassGen: click an empty cell to add a
  note (drag right to lengthen), click a note to remove it (right-click also
  removes), drag a note up or down to re-pitch it. Each edit is one value of
  the appended `Grid Edit` parameter (`include/melgen_edit.hpp`), addressed by
  strip cell so long loops (2 or 3 steps a cell) still fit 24 bits: a new note
  starts on the cell's first step and lengths are whole cells. Edits are
  idempotent and the processor resets the parameter to 0 after applying one.
  The melody stays monophonic (a new note shortens the one held across it and
  stops at the next). Edits are saved with the pattern but replaced when the
  melody is regenerated (a Shape/Key/Phrase control, New/Notes/Rhythm, Vary or
  a meter change) unless `Lock` (appended parameter, default off) is on. Lock
  greys out New/New notes/New rhythm/Randomise and ignores Vary and meter
  changes; Follow still shapes what is played. Unlocking redraws nothing until a
  control moves, except for a host meter changed while locked.
- `KEY AND LOOP`: scale, step grid, root, register, loop and phrase length,
  seed with Dice, MIDI channel, Vary.
- `SHAPE`: density, rest, hold, accent, range, leap, inertia, color.
- `PHRASES AND INPUT`: period, contour, answer, structure, cadence, follow,
  Conductor channel, a readout of whether the strict fugue region is on, and
  Harmony with Progression (v0.3).

## Harmony (v0.3)

- `harmony` (0-1, default 0 = off) and `progression` (I IV V I, I vi IV V,
  I V vi IV, ii V I I, I IV I V, vi IV I V; default I IV V I). They sit at
  parameter indices 27-28, before the read-only outputs, which are new in
  v0.2 and never saved or automated.
- The progression's four chords are spread evenly across each phrase (chord
  roots are scale steps; chord notes are every other step from the root).
  With probability Harmony, a note on a beat, or one with a beat or more
  before the next onset, moves to the nearest chord note: one scale step,
  toward the previous note. The phrase's last note is left to Cadence, and
  Color's approach notes are chosen after, so they lead into the moved notes.
- Harmony draws from its own stream: at 0 every line is exactly what v0.2
  generated (the tests hold fingerprints recorded before the change).
- Measured over 40 seeds in C major: notes on a beat in the current chord
  38-56 % with Harmony off, 94-98 % at full; mean interval 2.83 st off,
  2.68-2.90 st at full depending on the progression (2.77 on average).

## Generation contract (v0.2)

- A pattern is a function of the controls and two serials: the rhythm serial
  seeds each phrase's onsets, the note serial each pitch choice (per phrase,
  separate streams). New advances both, New rhythm / New notes one each; any
  other control change re-fits the current serials, so moving a control and
  back restores the line. Every decision draws a fixed number of values, so a
  control nudge changes only what it governs. Patterns saved before v0.2 re-fit
  from their generation serial.
- Rhythm: onsets move by the grid's eighth (eighth triplet on 1/16T), a beat,
  or, increasingly with Density, a single 1/16 or 1/16T step. Durations are not
  drawn: Hold sets the share of the gap to the next onset (up to two beats).
  With Cadence above 0.4 a phrase's last note holds to the phrase end.
- Pitch: contour-guided walk as before; a contrasting phrase (A B, A B A) walks
  the mirrored contour instead of the old mechanical contour line. Cadences
  resolve to the nearest tonic, dominant (the scale's nearest note to a fifth)
  or mediant.
- New notes and Vary redraw pitches through the same pipeline (Vary swaps a
  share of notes for the alternative line's); they used to pick any degree in
  range at random.
- Color: an out-of-key note is only ever a short chromatic approach. A note
  off the beat, followed by the next note within a beat, may move a semitone
  from that next note (an enclosure from the other side at high Color). It
  never lands on a beat, never sustains, always steps onto an in-key note,
  and two never follow each other. Vary re-checks this after mixing lines. Measured over 60 seeds in C major:
  out-of-key notes 2.8 / 3.9 / 6.4 / 8.4 % at Color 25 / 50 / 75 / 100 %,
  none on a beat or held. Before, at the default 50 %: 9.6 %, 29 of 66 on a
  beat, 24 held a beat or more.
- Phrase joins (v0.3): each phrase after the first moves by whole octaves,
  as far as the range allows, so it starts within a fifth of where the
  previous phrase ended; the last phrase also weighs the loop's wrap back to
  the first note. Shape and pitch classes are kept, so cadences and chords
  stand. Strict fugue mode is left alone. Over 60 seeds and the six forms,
  phrase starts leaping more than an octave fell from 30 to 14 of 360, and the
  default line's mean interval from 2.96 to 2.84 st. Phrases that already
  fill the range cannot move, so 8-9 st joins remain there. Default loops
  whose phrases each climb an octave (Arch) still wrap with a big leap.
- Engine: a step boundary on a block edge plays once; a seek resyncs.
- New/Notes/Rhythm are request counters (0-1048576): DPF's VST3 bridge drops
  trigger parameters, so the buttons did nothing in VST3 hosts.

## Host compatibility

The DPF/VST3 wrapper exposes a silent stereo output bus for compatibility with
hosts that reject event-only plugins with no audio outputs. The portable core
remains MIDI-only, and the wrapper clears both output channels every block.
