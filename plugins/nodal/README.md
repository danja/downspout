# Nodal

A physically modelled drum kit: five drums and four cymbals or gongs, built from size, tension and thickness. Where you hit a
piece decides which of its patterns ring, as on a real one.

The ideas come from [Antinode](https://github.com/jackobailey/antinode) by jackobailey. Nodal is an independent implementation
that contains none of Antinode's code, tables or kits, and is not made or endorsed by its author.

- Bundle: `nodal.vst3` (instrument, no audio inputs, stereo out, MIDI in). No plugin state: every setting is a parameter.
- **Each piece** is a bank of ringing patterns that stays in place between hits: about 380 for a drum, up to 1024 for a cymbal.
  Rolls build up, and moving a control bends the sound that is already ringing.
- **Panel:** click a piece where you want to hit it (Shift soft, Ctrl hard). The lines drawn on it are where it stands still.
  Right-click sets the spot that MIDI notes play. Drag sliders; Shift is fine, double-click resets, and the wheel works too.
- Nine kits. **Vary** nudges the chosen piece, **Undo** takes back the last kit or Vary, and **Damp All** silences everything.

## Controls

Each piece has 14 controls and 8 levels, always in the same order.

| Drums | Cymbals | What it does |
|---|---|---|
| Size, Depth | Size, Thickness | Dimensions in cm (Thickness in mm). Bigger is lower; thicker is higher |
| Tension | Bell | How tight the skin is, in N/m; how domed the plate is |
| Lower Head | Hammer | Tension of the bottom skin against the top one; how uneven the metal is |
| Shell | Open | Two Heads, Kettle or Open; how far the hat opens, or a hand on a cymbal |
| Damping, Ring | Damping, Ring | Tape or a hand on it, most in the treble; length of everything |
| Beater | Beater | Soft felt to hard stick. A hard one touches for less time and wakes more treble |
| Spot | Spot | Where it is hit: middle to rim or edge |
| Drop | Bloom | How sharp a hard hit starts; how much energy climbs to the treble after a hard hit |
| Wires | Rivets | Snare wires; loose rivets |
| Level, Pan, Note | Level, Pan, Note | Mixing, and the note that plays it |
| Nodes | Nodes | A level for each low pattern, then the rest. On a cymbal, for bands of patterns |

| For the whole kit | What it does |
|---|---|
| Volume, Width | Output level, and how wide each piece is |
| Dynamics | How much velocity matters. At 0 every note is the same hit |
| Wander | Small changes of place and strength from hit to hit |
| Sympathy | How much the drums ring along with each other and with the cymbals |
| Room, Room Size, Walls | Amount, size in metres, and how hard the walls are |
| Mics | Close microphones to an overhead pair |
| Note Map | General MIDI, or only each piece's own Note |

## MIDI

Notes play on any channel. Note-off is ignored. With **Note Map** on General MIDI, each piece answers its own Note and these:

| Notes | Plays |
|---|---|
| 35, 36 | Kick |
| 38, 40, 37 | Snare: at the Spot, on the rim, side stick |
| 48, 50 / 45, 47 / 41, 43 | Tom 1 (50 on the rim) / Tom 2 / Floor |
| 42, 46, 44 | Hat: closed, open, foot. 22 and 26 are the closed and open edge |
| 49, 57 / 51, 53, 59 / 52, 55 | Crash / Ride (53 bell, 59 edge) / Spare |

Velocity sets how hard the hit is, so it changes tone as well as level. CC 4 is the hat pedal; once it has moved, the pedal decides
how open the hat is, not the note. CC 16, 17 and 18 move the spot outwards on the snare, ride and toms, as some electronic kits
send. Polyphonic aftertouch of 48 or more holds a piece silent. CC 120 and 123 stop all sound.

## Kits

Studio, Jazz, Arena, Dub, Hands, Orchestra, Gongs, Pocket and Impossible. A kit sets every piece and the room. It leaves Note,
Volume, Width, Dynamics, Wander and Sympathy alone.

## Tests

```sh
cmake --build build --target downspout_nodal_core_tests nodal-vst3
ctest --test-dir build -R nodal
```

Name one test to run it alone, for example `downspout_nodal_core_tests testNoteMap`. How the model works, what was measured and what
is missing: [`docs/design.md`](docs/design.md).
