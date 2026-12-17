# drumgen port

This directory holds the `downspout` port of `~/github/flues/lv2/drumgen`.

Current focus:

- keep the portable core aligned with the existing MIDI-generator split;
- preserve pattern persistence and loop-boundary variation behavior;
- validate the thin DPF/VST3 wrapper against real hosts;
- keep genre and style additions deterministic and state-compatible.

Current reference docs:

- `docs/audit.md`
- `docs/extraction-plan.md`

Implementation status:

- plugin scaffold now exists in `downspout`;
- CMake wiring now exists behind `DOWNSPOUT_BUILD_DRUMGEN` and is now enabled by default;
- per-plugin audit and extraction docs now exist;
- portable core type definitions now exist;
- portable pattern, transport, variation, and state-sanitization code now exists;
- a host-neutral MIDI scheduling engine now exists;
- text serialization for controls, pattern state, and variation state now exists;
- deterministic core and engine tests now exist and pass;
- a DPF-backed `drumgen.vst3` wrapper now builds with a custom control UI;
- the core now follows shared meter input beyond bar length alone: compound and
  triple meters get dedicated pulse-aware anchor and fill behavior;
- the wrapper now exposes explicit `Auto`, `Straight`, `Reel`, `Waltz`, `Jig`,
  `Slip Jig`, and `Diddley` style modes so users can force rhythmic vocabulary
  instead of relying only on meter-derived auto behavior. `Diddley` pins a
  two-bar "shave and a haircut, two bits" 3-2 accent shape with clave,
  kick/snare reinforcement, and light hats;
- genres now include Breakbeat, Amen, Jungle, Hip Hop, Jazz, and Fugue
  alongside the earlier Rock, Disco, Shuffle, Electro, Dub, Motorik, Bossa, and
  Afro options. Fugue intentionally produces a sparse pulse rather than a full
  drum style. Rock now pins a harder kick/backbeat/hat signature in Auto style
  so it lands as a direct rock groove before variation and fills are added.
- Rumba, Samba, and Township Jive were added as clave-led genres. In Auto style
  each one strikes a written figure in the clave lane from a 16th grid: rumba uses
  the 3-2 clave (`0,3,7,11,13`), samba the 2-3 (`0,3,6,8,11,14`), and township
  jive borrows the rumba 3-2 figure as its percussion spine. Because these genres
  carry a figure rather than a velocity bias, the lanes the figure owns are
  cleared and re-struck instead of being unioned with the stochastic pass; lanes
  it does not own (toms, open hat, and the bass-generation lanes) still respond to
  density and variation. The clave grid is defined independently of resolution, so
  the figure survives eighth- and quarter-note resolutions.

Recommended next steps:

1. validate `drumgen.vst3` in a host, especially action buttons, genre/style controls, and saved-state restore;
2. broaden tests around earlier-state-format handling where it still applies to the current wrapper-facing state mapping;
3. decide whether a preview grid is worth adding after host validation.

Current wrapper behavior note:

- the manual `Fill` action now targets the current bar when there is still room
  to hear the fill, otherwise it targets the next bar, and it forces a stronger
  fill amount than the passive fill slider alone.

## Control behaviour (v0.2)

- Moving a pattern control (Genre, Style, Kit Map, Bars, Resolution, Density,
  Variation, Fill Amount, Seed or any Mix amount) re-fits the current
  generation instead of drawing a new one: the beat is a function of the
  controls and the generation, so a control moved and moved back gives the same
  beat. `Channel` only routes the output and never touches the pattern. `New`,
  `Vary` and the Conductor's CC 24 draw new beats.
- `Mutate` re-rolls one bar of the pattern (chosen from the generation and the
  press) and keeps the others; it used to redraw everything, exactly like New.
- Each lane draws from its own random stream, so a mix amount changes only its
  own lanes: raising Hat no longer reshuffles the kick. Lanes still interact on
  purpose in the cleanup pass (hats make room for fill toms, open/closed hat
  interlock, clap/snare doubling).
- Below its default, an amount thins its lanes by metrical weight: 16ths go
  first, then offbeats, then beats, and the downbeat and backbeats last; 0 is
  silent. Density does the same for every lane (Density 0 keeps a quarter-note
  skeleton with the kick on every downbeat). At the defaults and above nothing
  is removed, so the default beats keep their character. Lanes carrying a
  written figure (the clave genres in Auto style, and Diddley's clave, kick,
  snare and hats) are never thinned. Before this the lower half of Kick,
  Backbeat, Hat and Percussion, and most of Density, had no audible effect
  (measured: Kick 0 to 0.5 moved a 2-bar pattern from 5.4 to 5.7 kicks; Hat 0
  still played 15 hats; Density 0 to 1 moved 40 to 48 hits).
- Panel: the Magneto look (header, a PATTERN grid of all eleven lanes with a
  playhead, and GROOVE, MIX and CONDUCTOR AND AUTOMATON panels), 1000x880.
  The grid comes from read-only outputs (`play_step`, `grid_layout`,
  `grid_0`..`grid_58`). Choosing a template previews it in the grid; Load plays it.
- Randomise (a fourth action button) draws a new genre, mix and seed from
  ranges that keep a usable groove, and leaves Style, bars, grid, kit, channel,
  Vary, the Conductor and the Automaton alone. Each change is an ordinary
  parameter write, so hosts record it.
- Voice Links is a real parameter (appended, default Off). It previously existed
  only in saved state. It now re-fits the beat when toggled, survives Mutate and
  Fill, and its kick-gap claves follow the Percussion amount (it used to put a
  clave on every free odd step: half the pattern).
- The Snare/Clap parameter advertised a 0.76 default while the core and panel
  used 0.28, so a host's reset-to-default changed the beat; it now says 0.28.
- A step on a block edge plays once (at 174 bpm some steps were sent twice), and
  a seek forward or back plays the step it lands on.

## Grid editing (v0.3)

- Click a cell in the PATTERN grid to switch that hit on or off; drag to give
  every cell crossed the same state. A new hit takes its lane's average
  velocity. A template preview is not editable until it is loaded.
- Edited cells carry `kStepFlagEdited` in the saved pattern. They survive
  anything that re-fits the beat (Mix amounts, Density, Variation, Fill amount,
  Bars, Kit, Voice Links), and Mutate, Fill or a partial Vary refresh in another
  bar. They go when the beat is redrawn: New, Genre, Style, Seed, a step-grid or
  meter change, a redrawn bar, or a full Vary redraw.
- Edits reach the processor as eight appended integer parameters,
  `grid_edit_1`..`grid_edit_8` (`include/drumgen_edit.hpp`): each value packs a
  lane, a run of steps, on/off and a sequence number, and applies when it
  changes. The panel rotates through the slots because a host passes on one
  value per parameter and block. The applied values are saved with the controls,
  so reopening a project does not repeat them.
- With the Automaton on, its target lanes play the automaton's rows, which start
  from the edited lane.

## Host compatibility

The DPF/VST3 wrapper exposes a silent stereo output bus for compatibility with
hosts that reject event-only plugins with no audio outputs. The portable core
remains MIDI-only, and the wrapper clears both output channels every block.
