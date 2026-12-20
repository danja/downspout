# bassgen port

This directory holds the `downspout` port of `~/github/flues/lv2/bassgen`.

`bassgen` is a transport-aware MIDI bass generator with persistent pattern
state, loop-boundary variation, and a custom DPF UI. In `downspout`, the core
now stores normalized meter data and shapes rhythm around pulse starts,
pickups, and longer pulse-spanning notes rather than assuming every bar is
effectively `4/4`. It also now exposes explicit style modes:
`Auto`, `Straight`, `Reel`, `Waltz`, `Jig`, and `Slip Jig`.

`Offset` (0–1 beat, default 0) delays the whole pattern against the transport,
so notes land after the beat; 0.5 puts a downbeat note on the eighth-note
offbeat. It does not regenerate the pattern.

`Swing` (0–100 %, default 0, appended) delays every odd step of a straight 1/8
or 1/16 grid by up to half a step: about 67 % is a triplet shuffle, 100 % a
dotted (3:1) feel. Quarter and triplet subdivisions are not swung. `Slide`
(0–100 %, default 0, appended) holds that share of notes into the next note:
the new note-on is sent before the old note-off, so a mono synth with legato or
portamento glides, and a slide into the same pitch is a tie. Which notes slide
is fixed per pattern (a larger Slide keeps the slides of a smaller one). Both
act at playback and never regenerate or change the saved pattern.

Moving a shaping control (Root, Scale, Genre, Style, Length, Subdivision,
Density, Register, Hold, Accent, Color, Seed) or the host meter re-fits the
*same* generation rather than drawing a new one, so the pattern is a function
of the controls and the generation: a control moved and moved back gives the
same line again. Accent changes only velocities and Hold only durations (the
onsets and notes stay); Color keeps the rhythm except in Moroder, whose pulse
uses it; Density draws a new rhythm. A note that is still meant to sound is
not retriggered when a control moves, so Accent/Density automation and the
Conductor CCs are smooth. `New`, `Notes`, `Rhythm` and `Vary` draw new
material. With Vary on, a control move re-fits the latest generation, which is
not the same as the mutated line playing.

The DPF wrapper accepts incoming MIDI as context. The `Follow/Dodge` control
can make bass notes more likely on incoming drum/bass hits or suppress bass
notes on those beats. `Input Match` chooses whether input must match one exact
note, any note on the listen channel, or any note at all. `Input Sensitivity`
scales how strongly that input affects follow/dodge probability and, in channel
or any-note matching, how far injected follow notes are pulled toward a
companion interval above the incoming guide pitch.
Channel 10 keeps the exact listen-note trigger behavior used for drum-style
hits. Note-ons on the `Guide Ch` (appended, 0 = Off, default 1, which is the
fixed channel earlier versions used) are also accepted as musical guides: when
follow injection happens, their pitch steers the injected note toward a related
bass-register pitch instead of acting only as a trigger. Set `Guide Ch` to Off
so a keyboard on channel 1 does not steer the line.

`Key Follow` (appended, default Off) transposes the line so `Root` follows the
lowest note held on the guide channel, by -5..+6 semitones so it stays in its
register: play a chord track's roots on that channel and the bass changes key
with it. A change takes effect from the next note (a sounding note is never
bent), a released note leaves the key latched, and a key played while the
transport is stopped is the key the line starts in. Key Follow works with
Follow/Dodge off; the read-only `Key Shift` output reports the shift.

`Repeat` (appended: Auto, Off, 1 bar, 2 bars; default Auto) makes riffs: later
cells copy the first cell's rhythm and, in the riff genres (Techno, Acid, House,
Electro, Dub, Ambient, Funk, Sabbath, Rock), its notes and velocities. The
pattern's last beat is a turnaround: its off-steps are drawn again (busier),
it always has a pickup half a beat before the loop point, and the last note
leads back to the root from a fifth below, a step above or the seventh below.
Auto repeats one bar for Techno, Acid, Electro, Dub and Sabbath, two bars for
House, Funk, Rock and Ambient, and nothing for Jazz, Fugue, Moroder and the
directional genres, which shape the whole pattern. A pattern no longer than the
cell is unchanged. With Repeat, New rhythm keeps the first cell's notes.

The riff genres' note tables name seven-note functions (root, fifth, seventh,
octave). In scales with another number of notes (pentatonic, blues, bebop, whole
tone, diminished) each function maps to the nearest scale tone, so strong beats
keep the root and fifth (measured: pentatonic 52 % to 82 % of strong-beat notes
on the root or fifth, the same as seven-note scales). Seven-note scales are
unchanged. House adds off-step octave jumps and Electro octaves and the seventh.

`Randomise` (panel button) sets a new sound from `randomiseControls()`
(`include/bassgen_randomise.hpp`): Genre, Scale (mostly common bass scales),
Density, Hold, Accent, Color, Seed, Swing and Slide within musical ranges, and
Repeat back to Auto. It leaves the song's settings alone: Root, Length,
Register, Step grid, Style, Offset, Vary, output channel and MIDI input. Each
changed control is sent as an ordinary parameter change.

Lines drawn before this version play as saved; a control move or New now
draws with these rules.

Conductor CC changes (Density, Accent, Vary, Color, New) are reported to the
host as ordinary parameter changes, so the panel, host automation lanes and a
saved project show what is playing.

The panel's pattern strip shows what the line plays at each step (slides and
key follow included) with the playing step highlighted. It is carried by
read-only outputs: `Play Step`, `Strip Layout` and `Strip 1`..`Strip 64` (three
steps packed per value, see `include/bassgen_strip.hpp`).

The strip is editable. Click an empty cell to add a note there (drag right to
lengthen it), click a note to remove it (right-click also removes), drag a note
up or down to re-pitch it. Each edit is sent to the processor as one value of
the appended `Grid Edit` parameter (`include/bassgen_edit.hpp`): step, pitch and
length (or remove) packed into 24 bits. Edits are idempotent ("the note at step
s is now n, l steps long"), so a replayed value changes nothing; the processor
resets the parameter to 0 after applying one so a saved project does not replay
it onto a line regenerated since. Notes stay monophonic: a new note shortens
the note held across it and is clamped to end at the next note. Edits are part
of the saved pattern but are replaced whenever the line is regenerated (a
shaping control, New/Notes/Rhythm, Vary or a meter change), unless the line is
locked.

The `Lock` button (appended `Lock` parameter, default off) freezes the
pattern: moved Line and Shape controls, New/Notes/Rhythm (greyed out on the
panel), Randomise, Vary and a host meter change all leave it alone; grid edits
and playback-only controls (Swing, Slide, Offset, Key Follow, Follow/Dodge)
still apply. Unlocking redraws nothing by itself: the line follows the controls
again from the next control move or action press. One exception: if the host's
meter changed while locked, the line is redrawn for it on unlock. Pitches are
chromatic, and the panel subtracts the key-follow shift so the edited note is
the one you see. A seek forward or back
resyncs the line like a restart. Incoming note velocity
blends into emitted velocity when Follow/Dodge matches the input, both for
injected notes and at matched pattern-note boundaries; unmatched notes keep
their pattern velocity.
The `Color` control adjusts harmonic tension: for Jazz it moves dominant bars
from inside/bebop material toward altered, diminished, and whole-tone colors,
for Fugue it adds leading-tone pickup behavior, while other genres use it for
more blues, tritone, modal, or passing-note movement without changing the
selected scale.

Implementation status:

- portable core library exists and builds;
- deterministic tests exist and pass;
- host-neutral block engine exists for MIDI scheduling;
- text state serialization exists for controls, pattern, and variation;
- the DPF wrapper and custom UI build as `bassgen.vst3`;
- the core now handles shared-meter transport input and regenerates on meter
  changes;
- the core now has explicit style controls for simple, reel, waltz, jig, and
  slip-jig phrasing on top of the shared meter model;
- scale choices now include Lydian, Melodic Minor, Whole Tone, Altered,
  Half-Whole Diminished, Whole-Half Diminished, Bebop Dominant, Bebop Major,
  and Bebop Minor in addition to the original minor/major/modal/pentatonic/
  blues options. These were appended to the scale enum to preserve existing
  saved-state values;
- the appended Jazz genre biases rhythm toward walking beat anchors and maps
  four-bar phrases across ii-V-I-turnaround roots, with role-specific Dorian,
  Mixolydian/altered, and Major/Lydian color for ordinary scales. Dominant
  bars choose from Mixolydian, altered, half-whole diminished, whole-tone, and
  bebop dominant material, and beat-start notes target roots, thirds, fifths,
  and sevenths. One- and two-subdivision pickups add chromatic approaches and
  simple enclosures around the next chord-tone target while explicitly selected
  Jazz color scales remain constrained to their chosen vocabulary;
- the appended Fugue genre biases rhythm toward flowing subject steps and maps
  four-bar phrases across tonic subject, dominant answer, short episode, and
  tonic pedal/cadence behavior;
- the appended Rock genre preserves existing genre IDs while adding hard
  beat-start anchors, root/fifth/octave-biased note choice, longer holds, and
  stronger velocities for riff-like bass lines;
- the appended Moroder genre preserves existing genre IDs while adding a
  happy, repetitive subdivision-pulse bass line with tonic/fifth/octave focus
  and slider-driven color turns, density holes, short holds, and accents;
- the appended Descend/bar genre (ID 13) is the same line restarted in every bar: each bar steps down
  from the top of its own line and ends on the root, so the pattern repeats a falling figure rather
  than one long fall;
- the appended Descending genre (ID 12) plays one line down the scale across the
  whole pattern: the first event is the top of the line (up to about an octave and
  a half above the root) and the last always lands on the root, so a pattern with
  more notes simply steps down more slowly. `Color` is how far it wanders from
  that staircase: 0 follows it exactly and never rises; higher values let an
  event step back up, pause or dip ahead of the line, never leaping more than two
  scale degrees up. Most beat starts are pinned so the line keeps a pulse. The
  `Rhythm` action refits the same line to the new rhythm instead of copying notes
  by index;
- the appended Ascend/bar genre (ID 15) mirrors that idea in reverse: each bar starts on the root and
  climbs toward its own peak; the appended Ascending genre (ID 14) does the same for the whole pattern,
  ending on the upper line and starting on the root while `Color` allows limited backtracking or pauses
  without breaking the overall ascent;
- the general `Color` control is serialized and exposed in the UI, and affects
  Jazz dominant color, Fugue leading tones, and genre-specific tension choices
  for Funk, Acid, Dub, Ambient, Sabbath, Rock, Moroder, Descending (wander), and the electronic
  styles;
- incoming MIDI follow/dodge controls are wired through the wrapper, core, and
  UI, including channel/any-note input matching and input sensitivity for
  Ground-guided companion lines.

Reference docs:

- `docs/audit.md`
- `docs/extraction-plan.md`
- `docs/porting.md`
