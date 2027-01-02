# The Gecko voice

Sam's second voice is **Geckospeach** by **Dan Brickley** ([danbri.org](https://danbri.org)), ported from its
JavaScript (github.com/danbri/glitchcan-minigam, `geckopeach/`; vendored in `third_party/geckospeach`, with its
source, commit and licence note in the README there). The **Voice** parameter (`voice`, SAM / Gecko, index 19)
chooses which one speaks. Everything else about the plugin (the text, Keys and Transport, the steps, the MCP server)
is the same for both.

## What Geckospeach is

SAM strings stored formant frames together. Geckospeach models a person:

```
text -> words and sounds -> timing and melody -> mouth plan (rules) -> network -> 27 tracks per 10 ms -> tube -> sound
```

1. **Words** (`gecko_text.cpp`). A pronouncing dictionary (`data/words.txt`), letter rules for words it lacks,
   heteronyms ("read", "wind", "live", "close") chosen by context, weak forms of small words, and a reader for
   numbers, money, times and abbreviations.
2. **Timing and melody** (`gecko_timer.cpp`). Small networks give pauses, lengths and pitch; the melody also borrows
   the small movements of a recorded sentence with the same stress pattern, and each consonant its dip in pitch.
3. **The plan** (`gecko_plan.cpp`). Rules say where the lips, tongue and soft palate go for each sound, and when;
   springs move them there.
4. **The network** (`gecko_tracks.cpp`). It corrects the plan using the sounds around each moment: 29 values each
   10 ms, of which 27 are tracks of the tube and 2 shape the pulses of the vocal folds.
5. **The tube** (`gecko_core.cpp`). A 48-slice waveguide (at 48 kHz) with a nose, soft walls and side pockets, an LF
   model of the folds plus five stored pulse shapes, breath and hiss sources, and long filters for the microphone and
   the room.

A score is deterministic: the same text and settings always give the same sound.

## How Sam plays it

Geckospeach must plan a whole sentence before it can say any of it, but Sam speaks one token at a time, when a key is
pressed or a step comes round. So:

- **The score.** While Voice is Gecko, a worker thread (`GeckoBank`, `gecko_voices.cpp`) builds one score for the
  whole text whenever the text, Speed, Pitch, Phonetic or the sample rate change, and hands it to the audio thread
  with a `try_lock`. Old scores go back to the worker to be freed. A sentence takes tens of milliseconds; the default
  text about 30 ms. While Voice is SAM nothing is built.
- **Tokens.** The score is made from Sam's own whitespace tokens, and every sound remembers its token, so slot *n* is
  the same word for both voices. A rest (`_`) becomes a short pause in the sentence.
- **Clips.** When Sam would speak token *n*, a Gecko voice plays that token's part of the score: from 10 ms before
  its first sound to 30 ms after its last, with an 8 ms fade in and a 20 ms fade out. The tube runs live, from rest,
  at the start of the clip. A token keeps the timing and melody it has inside the sentence, so a step that is shorter
  than the word overlaps the next word, as with SAM.
- **Singing.** In Keys mode, and in Transport mode with Monotone on, the folds close at the key's pitch (with
  Transpose and pitch bend) or at Sam's monotone pitch, 6805.56 / Pitch Hz, instead of the score's melody. The
  closings are made just ahead of the tube; the other values of each pulse (slackness, level, the mix of pulse
  shapes) are those the score gives at that moment, so the word keeps its voicing. The closings are evenly spaced:
  Geckospeach's own small wander of pitch is part of its melody, which singing replaces.
- **Waiting.** A word started before its score is ready is silent. Speak (and the MCP `say` tool) waits for the score
  instead, so the first words of a new text are not lost.

## Parameters

| Sam control | Gecko |
|---|---|
| Speed (lower is faster, 72) | rate 1.3 x 72 / Speed, limited to 0.45-3 |
| Pitch (lower is higher, 64) | melody scaled by 0.8 x 64 / Pitch, limited to 0.35-2.2; with Monotone, 6805.56 / Pitch Hz as for SAM |
| Throat (128; higher is smaller) | length of the whole tube, nose included: 2^((128 - Throat) / 256), so 1.41 to 0.71 times |
| Mouth (128; higher is more open) | widens the tube towards the lips and narrows it towards the throat, or the reverse: up to 0.35 (ln of the width) at each end |
| Phonetic | the tokens are SAM phoneme codes, mapped to Geckospeach's (ARPAbet): stress 1-5 is primary, 6-8 secondary; `Q` is dropped |
| Tone, Level | as for SAM |

Sam's defaults (Speed 72, Pitch 64) give rate 1.3 and pitch 0.8, the settings of the Geckospeach page. The voice is
scaled so its peaks are about those of SAM; its RMS is about 6 dB lower, since speech with breaths and soft syllables
is less dense than SAM's even buzz.

## Other voices

Geckospeach models one man. **Mouth and Throat are Sam's addition** (`Head` in `gecko_core.hpp`): they reshape the
tube under the same tongue, lips and timing. They do what SAM's do to its formants: a higher Throat raises every
resonance, a higher Mouth raises the first. Measured on a held "ah", the first resonance is at 725 Hz; Mouth 0-255
moves it from 575 to 775 Hz and Throat 0-255 from 550 to 950 Hz. At 128 and 128 nothing is changed, so the comparison
with the JavaScript below still holds. They are read when a word starts, need no new score, and the longer tube is
prepared beforehand, so nothing is allocated.

The length is a whole number of slices (48 at 48 kHz for Geckospeach's own), so Throat moves in steps of about 2 %.

| Preset | Speed | Pitch | Throat | Mouth | Spoken pitch (median) |
|---|---|---|---|---|---|
| Gecko | 72 | 64 | 128 | 128 | 88 Hz |
| Lady | 72 | 34 | 180 | 140 | 167 Hz |
| Kid | 78 | 26 | 235 | 160 | 216 Hz |
| Giant | 100 | 100 | 10 | 110 | 57 Hz |
| Cartoon | 56 | 24 | 255 | 230 | 238 Hz |
| Zombie | 140 | 84 | 100 | 10 | 68 Hz |

They were chosen from these measurements and the usual ratios of vocal tract length, not by ear. The melody, accent and
breathiness stay those of the one man Geckospeach learned from.

**Level.** A narrower throat and a higher pitch both make the tube louder (about 16 dB for a whole unit of `Head::open`,
and 6 dB an octave). Both are taken out again: the first exactly at the measured slope, the second above 100 Hz, so
Geckospeach's own speaking voice is not touched. Before this, sung notes from about C4 up clipped at the default Level.

Gecko has four voices of polyphony (SAM has eight); the oldest is stolen.

## Singing a tune

`include/gecko_sing.hpp` sings a whole lyric offline: words, each syllable with its own note or notes, into a buffer. The plugin does not
use it yet; [Valis](https://github.com/danja/valis) does, for guide vocals.

Each phrase is planned as Geckospeach speaks it. Then its tracks are stretched in time: the start of each vowel falls on its note, the consonants keep their
length just before the next note (up to half of the time between the two), and the middle of the vowel fills the rest. The folds
close at the pitch of the notes, with a short glide between them and a slight vibrato on long ones. A phrase ends at a punctuation mark or a rest of 0.4 s.

Measured on a lyric of 217 words with a speech recogniser (faster-whisper, `base.en`), by how far the tune was moved: 9 % of words were wrong 7 and 4
semitones down, 12 % as written, 10 % 3 up, 17 % 5 up and 31 % 8 up. Hence `kLowestSungKey` and `kHighestSungKey`. The
recogniser is not a listener: the figures compare keys, and do not say how it sounds.

`cmake/Gecko.cmake` builds the voice, with this, as the library `downspout_gecko`, which needs neither SAM nor DPF.

## The port

Each JavaScript function has a C++ counterpart with the same name and its comments. Where it matters for the result,
the port keeps the JavaScript's float32 arrays, its `Math.round`, its stable sorts, the order of its random numbers,
and the order of its sums.

Checked against the JavaScript (`tools/gecko-reference.mjs` under Node 18 or later):

- the words and sounds of 15 test sentences (heteronyms, weak forms, titles, `U.S.`, `BBC`, `$5`, `25%`, `1984`,
  `1,234`, `21st`, nonsense words, brackets, `7:05pm`, questions): identical;
- the whole pipeline, text to audio, on the same sentences: durations identical, all 27 tracks within 1e-5, audio
  within 1e-12, also at 44.1 and 96 kHz and other rates and pitches;
- `tests/gecko_tests.cpp` holds three of these cases (`tests/gecko_golden.hpp`, written by `tools/gecko-golden.py`):
  the phones and the RMS of each 10 ms of sound within 1e-6.

### What of the text reader is ported

Words, the dictionary, letter rules, heteronyms, noun and verb forms, weak forms; abbreviations and titles (`Dr.`,
`Mr.`, `St.`, initials, dotted acronyms, short capitalised words spelled out); `&`, `+`, `=`, `@`; quotes, dashes and
brackets as pauses. Numbers: whole numbers with or without commas, decimals, ordinals (`21st`), years by context
(`in 1984`, `1990s`), money with `$` and `k`/`m`/`bn`, percent, units, clock times (`7:05pm`, `8:00`), signs and
leading zeros.

Geckospeach reads a whole string; Sam gives it whitespace tokens, so each token is read with its neighbours as
context. This agrees on every case tested, but a number written with spaces inside it (`10 000`) is read as separate
numbers.

## CPU and memory

One live voice of the tube costs about 2-4 % of one core in real time at 48 kHz (more with a low Throat: the tube is
up to 1.41 times as long), and roughly twice that at 96 kHz
(measured on the development machine; four voices at once stay well under a core). The voice data, networks and dictionary add about 3 MB to the plugin; they are
read once, by the first score. The audio thread does not allocate (tested).

## Files

| File | Part of Geckospeach |
|---|---|
| `include/gecko_core.hpp`, `src/gecko_core.cpp` | `geckospeach-core.js`: the tube and the folds |
| `include/gecko_model.hpp`, `src/gecko_model.cpp` | loading `man3.json` and `man3.bin` |
| `include/gecko_speaker.hpp`, `src/gecko_text.cpp` | part 2: words |
| `src/gecko_timer.cpp` | part 3: timing and melody |
| `src/gecko_plan.cpp` | part 4: the mouth plan |
| `src/gecko_tracks.cpp` | part 5 and the score: network, tracks, filters, `speak()` |
| `include/gecko_voices.hpp`, `src/gecko_voices.cpp` | Sam's side: the worker, the clips, singing |
| `include/gecko_sing.hpp`, `src/gecko_sing.cpp` | singing words on notes, offline |
| `cmake/Gecko.cmake` | the library `downspout_gecko` |
| `cmake/EmbedFile.cmake` | builds the data files into the plugin |
| `tools/gecko-reference.mjs`, `tools/gecko-golden.py` | the reference and the golden values |
