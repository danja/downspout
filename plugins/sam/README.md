# Sam

Software Automatic Mouth: the 1982 Commodore 64 formant speech synthesiser, as an instrument.
Type some text, then either **play it from MIDI** (each note speaks the next word, sung at the
pitch of the key) or **let the host transport read it aloud** (one word per step from a start bar,
locked to the bars and beats). See `docs/design.md`.

SAM's code is vendored in `third_party/sam` and **has no licence** (abandonware; see
`third_party/sam/SAM-LICENSE.md`). It carries local fixes, listed in `third_party/sam/PATCHES.md`.

**Gecko**, the second voice, is **Geckospeach by Dan Brickley** ([danbri.org](https://danbri.org)), ported to C++
from github.com/danbri/glitchcan-minigam: a physical model of the vocal tract driven by small neural networks, which
reads whole sentences, numbers and abbreviations included. **Spoken by** (the `voice` parameter) picks SAM or Gecko.
Source, commit and licence note: `third_party/geckospeach/README.md`. How Sam plays it: `docs/gecko.md`.

No audio input. Stereo output (the voice is mono, sent to both channels). One MIDI input.

## Modes

| Mode | What plays | Pitch | Needs |
|---|---|---|---|
| Keys | A note speaks one word; Advance picks which: **Next word** cycles through the text (and starts over when the transport starts), **Key = word** speaks word `(note - 48)` modulo the word count | The key, tuned (see below) | MIDI |
| Transport | Word *n* starts at step *n* counted from **Start bar**; **Loop** repeats the text. A word entered mid-step (after a locate or a loop wrap) is spoken from the matching point | **Pitch**, or the fixed **Monotone** pitch | Host transport. Silent while stopped; **Speak** plays one pass without it |

Words are the whitespace-separated pieces of the text. A lone `_` is a rest and still takes its slot.
**Read it as** chooses English (SAM's own spelling rules; `.` and `?` shape the pitch) or
**Phonemes** (`/HEH3LOW2 WER4LD`: SAM phoneme codes, digits 1-8 for stress, `/H` a breath).

## Controls

| Control | Range | Default |
|---|---|---|
| Mode | Keys / Transport | Keys |
| Speed | 20-200 (lower is faster) | 72 |
| Pitch | 16-255 (SAM units; Transport mode) | 64 |
| Mouth, Throat | 0-255 | 128, 128 |
| Monotone | Off / On (fixed pitch, as SAM's `-sing`; Transport mode) | Off |
| Phonetic | Off / On | Off |
| MIDI In | Off, Ch 1-16, All | All |
| Advance | Next word / Key = word | Next word |
| Transpose | -24 to +24 st | 0 |
| Release | 5-1000 ms | 60 ms |
| Step | 1/16, 1/8, 1/4, 1/2, 1/1, 1 bar, 2 bars, 4 bars | 1/4 |
| Start Bar | 1-256 | 1 |
| Loop | Off / On | On |
| Speak | trigger | |
| Tone | 1-12 kHz low-pass, top is open | 8000 Hz |
| Level | 0-1 | 0.70 |
| Voice (Spoken by) | SAM / Gecko | SAM |
| Current Word | read-only status: slot being spoken, 0 when idle | |
| MCP Port | read-only status: port of this instance's MCP server, 0 when off | |

The panel also has the six voices from the SAM manual (SAM, Elf, Robot, Stuffy, Old Lady, Alien) as
presets of Speed, Pitch, Throat and Mouth. With Gecko they are replaced by six voices of its own: Gecko (Geckospeach
as it is), Lady, Kid, Giant, Cartoon and Zombie. In Keys mode the key sets the pitch, so a preset changes the rest.

MIDI: note on/off (velocity scales level), pitch bend (+-2 semitones), CC 120 and 123 release
everything. Eight voices (Gecko: four), the oldest is stolen.

The text is saved with the project as the `text` state (up to 2000 characters, 512 words); every other
setting is a parameter.

## Remote control (MCP)

An embedded MCP server (loopback, port 7230 and up) lets an agent or script set the words or phonemes,
speak them now, and move the parameters while the host plays. From a shell:
`scripts/sam-say.sh hello world`. Disable with `DOWNSPOUT_SAM_MCP=0`. See `docs/mcp.md`.

## Things to know

- **Tuning.** SAM sets pitch as a whole number of ticks of 3.24 samples at 22.05 kHz, so the nearest
  pitch can be well off a key: up to about 0.7 semitone at C5 and about 2 semitones near B6. Each
  note is rendered at the nearest pitch and resampled the rest of the way; measured over C2 to B6
  the result is within 12 cents of the key. The resampling moves the voice's formants by the same
  ratio, so the top octave takes on a slightly smaller, brighter voice.
- **Sound.** SAM is 8-bit at 22.05 kHz. **Tone** softens the aliasing; set it to open for the raw sound.
- **CPU.** A word is rendered by SAM on the audio thread when it starts: about 30-50 us for a short
  word, roughly 1 ms per second of speech. A very long word (tens of characters) takes proportionally
  more. Nothing is allocated.
- **Limits.** One word is at most 48 characters. A word that runs past its step is cut by the next
  one, with a few milliseconds of fade.
- **Gecko.** Each word is played as its part of the whole sentence, so it keeps the sentence's timing
  and melody; keys and Monotone sing it at one pitch instead. Throat sets the size of the
  head (higher is smaller) and Mouth how open the mouth is, from the next word on. After a change of text, Speed, Pitch or Phonetic the sentence is planned again on a worker
  thread (tens of ms); words started meanwhile are silent, and Speak waits. One voice costs a few
  percent of a core. See `docs/gecko.md`.

## The Gecko library

`cmake/Gecko.cmake` builds the Gecko voice as a static library of its own, `downspout_gecko`, without SAM and without DPF. Another project can include
that file from a Downspout checkout, as [Valis](https://github.com/danja/valis) does. The library can also sing a whole lyric offline,
with each syllable on its own note or notes (`include/gecko_sing.hpp`): Valis makes guide vocals with it. The plugin does not use
that yet. See "Singing a tune" in `docs/gecko.md`.

## Build

Part of the root build (`DOWNSPOUT_BUILD_SAM`, default ON):

```
cmake --build build --target sam-vst3
cmake --build build --target downspout_gecko    # the voice alone
ctest --test-dir build -R sam
```

`tests/gecko_sing_tests.cpp` checks that sung syllables start on their notes, in tune and at an even level, over the whole range.

Run `scripts/capture-plugin-screenshots.sh sam` for the catalogue image.

The Gecko tests compare the port with the original JavaScript through `tests/gecko_golden.hpp`. After changing the
vendored JavaScript, regenerate it with `python3 plugins/sam/tools/gecko-golden.py` (needs Node 18 or later).
