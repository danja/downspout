# Downspout Scale Reference

This is the canonical reference for scales used across Downspout plugins. **All scale-related decisions — adding new scales, mapping UI labels, writing tests — must be consistent with this document.** See the append-only rule below before touching any scale enum.

## Append-only rule

Scale enums are serialised as integers in host project state. Inserting a scale anywhere except the end silently reinterprets every saved project. The stability tests in bassgen and counterpointer enforce this: they pin the integer values of specific scales and will fail if anything is inserted before them.

**Never insert a scale in the middle of an existing enum. Always append at the end (before `count`/`SCALE_COUNT`).**

## Canonical list

The table below is the authoritative superset. Ordinal 0 starts at `chromatic` (present in counterpointer, lifeform, and bassgen subsets that begin there). Not every plugin exposes every row — see the per-plugin table.

| # | Canonical name | camelCase symbol | SCALE_ constant | Display name |
|---|---|---|---|---|
| 0 | chromatic | `chromatic` | `SCALE_CHROMATIC` | Chromatic |
| 1 | major | `major` | `SCALE_MAJOR` | Major |
| 2 | ionianSharp5 | `ionianSharp5` | `SCALE_IONIAN` | Ionian #5 |
| 3 | minor (natural) | `minor` | `SCALE_NAT_MINOR` | Minor |
| 4 | harmonicMinor | `harmonicMinor` | `SCALE_HARM_MINOR` | Harmonic Minor |
| 5 | melodicMinor | `melodicMinor` | `SCALE_MELODIC_MINOR` | Melodic Minor |
| 6 | dorian | `dorian` | `SCALE_DORIAN` | Dorian |
| 7 | phrygian | `phrygian` | `SCALE_PHRYGIAN` | Phrygian |
| 8 | lydian | `lydian` | `SCALE_LYDIAN` | Lydian |
| 9 | mixolydian | `mixolydian` | `SCALE_MIXOLYDIAN` | Mixolydian |
| 10 | locrian | `locrian` | `SCALE_LOCRIAN` | Locrian |
| 11 | phrygianDominant | `phrygianDominant` | `SCALE_PHRYGIAN_DOMINANT` | Phrygian Dominant |
| 12 | neapolitanMajor | `neapolitanMajor` | `SCALE_NEO_MAJOR` | Neapolitan Major |
| 13 | neapolitanMinor | `neapolitanMinor` | `SCALE_NEO_MINOR` | Neapolitan Minor |
| 14 | pentMajor | `pentMajor` | `SCALE_PENT_MAJOR` | Pentatonic Major |
| 15 | pentMinor | `pentMinor` | `SCALE_PENT_MINOR` | Pentatonic Minor |
| 16 | pentatonic | `pentatonic` | — | Pentatonic |
| 17 | blues | `blues` | `SCALE_BLUES` | Blues |
| 18 | wholeTone | `wholeTone` | `SCALE_WHOLE_TONE` | Whole Tone |
| 19 | altered | `altered` | `SCALE_ALTERED` | Altered |
| 20 | halfWholeDiminished | `halfWholeDiminished` | `SCALE_HALF_WHOLE_DIMINISHED` | Half-Whole Diminished |
| 21 | wholeHalfDiminished | `wholeHalfDiminished` | `SCALE_WHOLE_HALF_DIMINISHED` | Whole-Half Diminished |
| 22 | bebopDominant | `bebopDominant` | `SCALE_BEBOP_DOMINANT` | Bebop Dominant |
| 23 | bebopMajor | `bebopMajor` | `SCALE_BEBOP_MAJOR` | Bebop Major |
| 24 | bebopMinor | `bebopMinor` | `SCALE_BEBOP_MINOR` | Bebop Minor |
| 25 | hirajoshi | `hirajoshi` | — | Hirajoshi |
| 26 | insen | `insen` | — | Insen |
| 27 | iwato | `iwato` | — | Iwato |
| 28 | minyo | `minyo` | — | Minyo |
| 29 | triadMajor | `triadMajor` | — | Major Triad |
| 30 | triadMinor | `triadMinor` | — | Minor Triad |
| 31 | fifths | `fifths` | — | Fifths |
| 32 | romanian | `romanian` | — | Romanian |

Row 16 (`pentatonic`) is a generic single-scale entry used by lifeform and luma in place of the separate pentMajor/pentMinor pair. New plugins should prefer the explicit pair (14/15). Plank omits row 16, so its local ordinal matches the canonical row through 15 and is one less from canonical row 17 onward. Rows 25-32 were appended from Plinky's pinned `scaletab` (`ee4a340fe66fd2705299b4c15381acec44008f42`) and occupy Plank local ordinals 24-31; no existing ordinal moved.

## Per-plugin scale coverage

`✓` = included. Ordinals shown are the plugin's own local integer value (which may differ from the canonical table above if the plugin's enum starts at a different offset or omits earlier rows).

| Canonical name | bassgen | melgen | ground | counterpointer | cadence | arpgen | lifeform | luma | plank |
|---|---|---|---|---|---|---|---|---|---|
| chromatic | — | — | — | 0 | 0 | — | 0 | — | 0 |
| major | 0 | 0 | 0 | 1 | 1 | 0 | 1 | 0 | 1 |
| ionianSharp5 | 1 | 1 | 1 | 2 | 2 | 1 | 2 | 1 | 2 |
| minor | 2 | 2 | 2 | 3 | 3 | 2 | 3 | 2 | 3 |
| harmonicMinor | 3 | 3 | 3 | 4 | 4 | 3 | — | — | 4 |
| melodicMinor | 4 | 4 | 4 | 5 | 5 | — | — | — | 5 |
| dorian | 5 | 5 | 5 | 6 | 6 | 4 | 4 | 3 | 6 |
| phrygian | 6 | 6 | 6 | 7 | 7 | — | — | — | 7 |
| lydian | 7 | 7 | 7 | 8 | 8 | 6 | — | — | 8 |
| mixolydian | 8 | 8 | 8 | 9 | 9 | 5 | 5 | 4 | 9 |
| locrian | 9 | 9 | 9 | 10 | 10 | — | — | — | 10 |
| phrygianDominant | 10 | 10 | 10 | 11 | 11 | 7 | — | 7 | 11 |
| neapolitanMajor | 11 | 11 | 11 | 12 | 12 | 8 | 8 | 8 | 12 |
| neapolitanMinor | 12 | 12 | 12 | 13 | 13 | 9 | 9 | 9 | 13 |
| pentMajor | 13 | 13 | 13 | 14 | 14 | 10 | — | — | 14 |
| pentMinor | 14 | 14 | 14 | 15 | 15 | 11 | — | — | 15 |
| pentatonic | — | — | — | — | — | — | 6 | 5 | — |
| blues | 15 | 15 | 15 | 16 | 16 | 12 | 7 | 6 | 16 |
| wholeTone | 16 | 16 | 16 | 17 | 17 | — | — | — | 17 |
| altered | 17 | 17 | 17 | 18 | 18 | — | 10 | — | 18 |
| halfWholeDiminished | 18 | 18 | 18 | 19 | 19 | — | 11 | — | 19 |
| wholeHalfDiminished | 19 | 19 | 19 | 20 | 20 | — | 12 | — | 20 |
| bebopDominant | 20 | 20 | 20 | 21 | 21 | — | 13 | — | 21 |
| bebopMajor | 21 | 21 | 21 | 22 | 22 | — | 14 | — | 22 |
| bebopMinor | 22 | 22 | 22 | 23 | 23 | — | 15 | 15 | 23 |
| hirajoshi | — | — | — | — | — | — | — | — | 24 |
| insen | — | — | — | — | — | — | — | — | 25 |
| iwato | — | — | — | — | — | — | — | — | 26 |
| minyo | — | — | — | — | — | — | — | — | 27 |
| triadMajor | — | — | — | — | — | — | — | — | 28 |
| triadMinor | — | — | — | — | — | — | — | — | 29 |
| fifths | — | — | — | — | — | — | — | — | 30 |
| romanian | — | — | — | — | — | — | — | — | 31 |
| **count** | **23** | **23** | **23** | **24** | **24** | **13** | **16** | **16** | **32** |

Markov (`plugins/markov`) uses the same 24-scale ordering and masks its transition matrix with the scale; its
tests hold an independent copy of every scale's semitone set.

Qune (`plugins/qune`) uses the same 24-scale subset that Plank had before its Plinky append
(0 = chromatic through 23 = bebopMinor, no separate `pentatonic` row), applies the scale as a
pitch-class mask to pitch correction, and its tests pin the ordinals and hold an independent copy
of every scale's semitone set. Its scale list is a dropdown, as in bassgen.

Resonance Garden (`plugins/resonance-garden`) uses bassgen's 23-scale ordering (0 = Major through 22 =
Bebop Minor) for its internal fallback bank, as a dropdown. Its tests pin the ordinals and hold an
independent copy of every scale's semitone set.

Sprout (`plugins/sprout`) uses the same 24-scale subset that Plank had before its Plinky append
(0 = chromatic through 23 = bebopMinor, no separate `pentatonic` row) and its tests pin the
ordinals and hold an independent copy of every scale's semitone set.

Sieve (`plugins/sieve`) uses the same 24-scale subset that Plank had before its Plinky append
(0 = chromatic through 23 = bebopMinor, no separate `pentatonic` row) for its STFT mask, and its
tests hold an independent copy of every scale's semitone set. Root is a separate 0-11 pitch class
(C through B).

## Pitch content

Ordinals are stable, but the notes under an ordinal are a separate matter. Every plugin's table
must agree with these sets (semitones above the root). They are the textbook scales; a plugin
that disagrees is wrong, not different.

| Scale | Semitones |
|---|---|
| ionianSharp5 | 0 2 4 5 8 9 11 |
| neapolitanMajor | 0 1 3 5 7 9 11 |
| neapolitanMinor | 0 1 3 5 7 8 11 |
| halfWholeDiminished | 0 1 3 4 6 7 9 10 |
| wholeHalfDiminished | 0 2 3 5 6 8 9 11 |
| bebopDominant | 0 2 4 5 7 9 10 11 |
| bebopMajor | 0 2 4 5 7 8 9 11 |
| bebopMinor | 0 2 3 4 5 7 9 10 |
| hirajoshi | 0 2 3 7 8 |
| insen | 0 1 5 7 10 |
| iwato | 0 1 5 6 10 |
| minyo | 0 2 5 7 9 |
| triadMajor | 0 4 7 |
| triadMinor | 0 3 7 |
| fifths | 0 7 |
| romanian | 0 2 3 6 7 9 10 |

The diminished and bebop scales have eight notes; a table that stores seven has dropped one.
The eight Plinky additions are deliberately short two-, three- and five-note scales. Plank's
`kScaleDegreeCount` is the authority for how many table slots are real degrees; the zero padding
after a short scale is never read as a degree.

**History.** Until 2026-12-04 ordinal 2 was `Ionian` (`0 2 4 5 7 9 11`), identical to Major. It was renamed `Ionian #5` and its pitch table changed to `0 2 4 5 8 9 11` (raised fifth). Saved projects retain the same ordinal, but the notes under ordinal 2 now differ, so any project that had selected Ionian will sound different when reopened.

Until 2026-10-06 the two Neapolitan scales were `0 1 4 5 7 9 11` and
`0 1 3 5 7 8 10` in every plugin. The second is simply Phrygian, so the repository had a duplicate
scale under another name, and the first was not Neapolitan major. Both were corrected in all
thirteen plugin tables at once. Saved projects keep their ordinals, but the notes under 12 and 13
now differ, so a project using either scale sounds different when reopened. Plank's tests hold an
independent reference set for all 32 scales (`testEveryPadStaysInTheChosenScale`) and pin the
appended Plinky tables separately (`testPlinkyAppendOnlyScales`).

## Naming conventions

Two conventions coexist in the codebase:

- **camelCase enum class** (`ScaleId::bebopMinor`): bassgen, melgen, ground, lifeform, luma, plank. Preferred for new C++ plugins.
- **SCALE_ constants** (`SCALE_BEBOP_MINOR`): counterpointer, cadence, arpgen. Legacy style; do not use for new plugins.

When adding a scale selector parameter to a plugin, use the camelCase `enum class ScaleId` style and copy the subset from the nearest plugin with a similar feature set.

## Scale names for hosts

A plugin's Scale parameter should give the host the name of each value (DPF `enumValues`), from the same table the
panel uses, so a host's list, the catalog (`docs/catalog.json`) and the panel agree. Bassgen, Melgen, Ground,
Cadence, Worms, Harmonic Atlas and Counterpointer keep that table in
`plugins/<plugin>/include/<plugin>_scale_names.hpp`, with `static_assert`s on its size and on pinned names; Markov and
Sprout give the host their core's `scaleName()`. Agents set a scale by these names (Valis's `val:tonality` matches them), so a plugin that adds or
reorders scales must change this table with its enum.

## Stability test pins

These assertions exist to catch mid-enum insertions. They must remain passing:

- `bassgen`: `ScaleId::minor == 2`, `ScaleId::bebopMinor == 22`, `ScaleId::count == 23`
- `counterpointer`: `SCALE_BEBOP_MINOR == 23`, `SCALE_COUNT == 24`
- `plank`: `ScaleId::minor == 3`, `ScaleId::bebopMinor == 23`, `ScaleId::hirajoshi == 24`,
  `ScaleId::romanian == 31`, `ScaleId::count == 32`
- `resonance-garden`: `kScaleCount == 23`, `scaleName(2) == "Minor"`, `scaleName(22) == "Bebop Minor"`
- `qune`: `ScaleId::minor == 3`, `ScaleId::bebopMinor == 23`, `ScaleId::count == 24`
  (same 24-ordinal subset as Plank's original list, not including its eight appended scales)

Plank's local ordinals equal the canonical row through 15, then skip the generic `pentatonic`
row 16, so canonical rows 17-24 are local 16-23 and the new canonical rows 25-32 are local
24-31. This is an offset like lifeform's, but it starts later because Plank keeps the explicit
pentMajor/pentMinor pair.

If a test pin fails after a scale change, the change was an insertion rather than an append — revert and append instead.
