# Nodal design

## Where it comes from

[Antinode](https://github.com/jackobailey/antinode) by jackobailey is a physically modelled drum and cymbal synth. Its repository
has no licence for its own code, so Nodal takes ideas and published physics only. No code, fitted tables, kits or artwork were
copied, and Nodal is not made or endorsed by Antinode's author.

| Idea from Antinode | In Nodal |
|---|---|
| Pitches worked out from real dimensions | Yes, with its own air and plate model (below) |
| Where you hit chooses the patterns | Yes, for MIDI notes and for clicks on the drawn piece |
| A level for each pattern of nodal lines | Yes: seven patterns and the rest for drums, eight bands for cymbals |
| Snare wires, chokes, hat pedal, position CC 16 to 18 | Yes |
| Drums ringing with each other | Yes, while they play, not only at the hit |
| A room with microphones | Yes: an overhead pair with wall bounces, and a reverb |
| Separate outputs for each piece | No: one stereo output |

The main difference is that patterns are not started again by every hit. Each piece is one bank that always exists, and a hit pushes
it. Rolls therefore build up, controls bend a ringing sound, and one piece can move another.

## Drums

- **Patterns:** a round skin has lines across and rings around, named (lines, rings). Pitches follow zeros of the Bessel functions;
  all patterns up to a zero of 36 are kept (320 for each drum).
- **Air:** moving air makes a skin heavier. Outside, the load is the exact one for a skin in a wide board and air that cannot be
  squeezed, with a correction as the wave on the skin nears the speed of sound. Inside, the shell's walls allow only patterns of
  their own, and the skin's motion is divided among the six it matches best.
- **Two heads** are solved as a pair joined by the air. The air between them is also a spring, but only for patterns that pump it.
- **Decay:** sound radiated away, which is strongest for (0,1), then the skin's own loss, which grows with pitch.
- **Drop:** a skin that swings is pulled tighter, so every pattern rises together and falls as the swing dies.
- **Wires** rattle with noise for as long as the lower part of the sound moves them.

Check: with its kettle shell, the Orchestra floor drum's patterns (1,1), (2,1), (3,1), (4,1) and (5,1) stand at
1 : 1.50 : 1.98 : 2.45 : 2.91. Real timpani are described as close to 1 : 1.5 : 2 : 2.5 : 3. Nothing was tuned to get there.

## Cymbals and gongs

- **Patterns** of a free round plate, from an approximation within 9 % of Leissa's table, raised by the dome (Bell) and spread
  by Hammer. Up to 1024 are kept, which is close to the real number for a thin crash up to the limit of hearing.
- **Bloom:** the bank is cut at 1.1 and 3.8 kHz. The cube of what one part does, some of it made noisy, pushes the part above. Energy
  only goes up, so this cannot run away whatever the settings.
- **Hat:** with the two cymbals close, motion beyond the gap makes them rattle, and closing them takes the sound away.

## Hits, sympathy and room

- A hit is a rounded push. A softer beater or a gentler hit lasts longer, which leaves the treble asleep. A short sharp part at
  the start carries the tick of the stick, and drums add short patterns for the stick and shell.
- **Sympathy:** each drum hears the others 32 samples late, limited, and only through its lowest patterns.
- Settings are read every 32 samples counted from the start, so the host's buffer size does not change the sound. In the room it
  can change the last bit of a sample, because echoes are added in another order.
- One piece is rebuilt at a time when settings move, about 0.14 ms each, so that loading a kit is not one long block.

## Measured (Core Ultra 7 265K, 48 kHz, one core)

| | |
|---|---|
| Whole kit ringing | 7 % on average |
| One 256-sample block with all nine pieces hit at once | 10 to 26 % of its time, over several runs |
| Silent | 0.14 % |
| Studio kit | Kick 41, Snare 192, Toms 162 and 125, Floor 81 Hz |
| Rendered pitch against the model, 44.1, 48 and 96 kHz | within 4 cents |

Levels by octave band and decay were set by comparing Studio with twelve CC0 recordings from Freesound. They were used only for
measuring: none is in the plugin or the repository.

## State and the panel

- There is no plugin state. The host saves the 208 sound settings, four panel values and the hit counts as parameters.
- Hits from the panel are request counters (`downspout/request_counter.hpp`). When a host restores a project into a running plugin,
  the old counts arrive with every other setting. More than 40 settings within one block marks a restore, and counts that change in
  the next 0.15 s are taken as old. A Carla test showed hits being played on reopening before this was added.
- Kits, Vary and Undo live in the panel and send ordinary parameters. Undo is lost when the panel closes.
- The panel builds the same model as the engine, so the lines it draws are the patterns that sound.

## Limits

- Not yet judged by ear, and not yet tried in REAPER or with an electronic kit.
- Patterns do not split into pairs by uneven tuning; Hammer does this for cymbals only.
- Bloom works in three broad steps. A real gong climbs smoothly.
- A cross-stick is a rim hit with a hand on the skin, not a model of its own.
- With Note Map on Own Notes, the hat uses Open and the pedal: there is no closed or foot note.

## Sources

- [Antinode](https://github.com/jackobailey/antinode), jackobailey
- N. H. Fletcher and T. D. Rossing, *The Physics of Musical Instruments*: drum heads, air loading, timpani, cymbals
- A. W. Leissa, *Vibration of Plates*, NASA SP-160: free circular plates
