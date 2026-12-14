# cadence porting notes

Source plugin: `~/github/flues/lv2/cadence`

Notable behavior preserved in the current port:

- host-transport-synced learning over a repeating cycle;
- deterministic progression generation from captured note activity;
- voiced chord playback with register and continuous spread controls;
- arpeggiated playback phrasing that can thin chord hits down to rotating
  single-note chord tones;
- optional comp scheduling derived from captured onset timing;
- cycle-boundary variation driven by the `Vary` control;
- harmonic color bias driven by the `Color` control, defaulting to zero so
  earlier behavior remains the baseline until raised;
- extended chord slots for the new `Extended` chord-size mode, allowing
  generated 9th, 11th, and 13th voicings;
- saved state for controls, progression, and variation progress.

Learning and reset behavior:

- Cadence learns continuously while transport is playing. At each cycle
  boundary, the current capture updates the base progression and the capture is
  cleared for the next cycle.
- The DPF wrapper preserves the LV2 host-position fallbacks: a reported meter
  of zero or less becomes 4/4, and BPM of 1 or less becomes 120. Some hosts
  report a valid BBT with a zero meter; without the fallback, Beat and Bar
  collapse to one segment while Half Bar still appears to work.
- The explicit `Learn` action and timing-grid changes (`Cycle`, `Segment`) reset
  learned material because they change the capture contract. `Learn` is exposed
  as an ordinary integer request counter (0-1048576) rather than a trigger
  parameter, because DPF's VST3 bridge suppresses UI writes to trigger
  parameters; each panel press increments the counter.
- Harmony and voicing changes rebuild from the last learned capture when
  available, or revoice a restored saved progression when raw capture is not
  available. This keeps the plugin ready instead of dropping into an empty
  Learning state after ordinary sound-shaping changes.
- The DPF wrapper exposes `MIDI Input Activity` and `MIDI Output Activity`
  output parameters, mirrored in the UI header, to diagnose host MIDI routing.
  Input activity remains visible for one second so sparse bass lines do not
  appear disconnected between notes.
- The VST3 advertises `Instrument` alongside `Fx|Generator` so hosts can expose
  its event input consistently; the wrapper's silent stereo compatibility bus
  does not participate in Cadence's musical behavior.

Jazz note:

- Cadence now stores up to six notes per chord slot. Old four-note progression
  state remains readable because missing extension notes default to zero and
  `note_count` is serialized explicitly. The new extension qualities are only
  considered when `Chord` is set to `Extended`.
- `Spread` and `Arpeggio` are playback-facing controls. Spread changes the
  generated voicing width (0 = close, since v0.2), while Arpeggio leaves stored chord slots intact and
  changes which chord tones are emitted on each comp hit.

Current wrapper choice:

- the first DPF/VST3 wrapper has a custom control UI rather than relying on a
  generic host parameter view;
- the UI keeps the original control surface compact and direct instead of trying
  to recreate the old X11 interface exactly;
- no extra visualization or redesign work has been added ahead of host
  validation.

Known follow-up areas:

- verify learn and ready behavior in Reaper against the original LV2 plugin;
- confirm restart and rewind handling in looped playback;
- validate high `Arpeggio` settings with `Comp` and dense Extended voicings.
