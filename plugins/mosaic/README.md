# Mosaic

Mosaic is a four-slot WAV sampler with MIDI and autonomous triggering. Seeded
slice selection, pitch variation, reverse probability, stereo spread, and
transient-safe envelopes produce repeatable variations.

## Samples

Each slot takes a WAV file up to 60 seconds long: PCM 8, 16, 24 or 32 bit, or
float 32 or 64 bit, including the `WAVE_FORMAT_EXTENSIBLE` header DAWs and
converters write for 24-bit, float and multichannel files. Files with more than
two channels keep the first two. A file that cannot be loaded leaves its slot
silent and the panel says why under its name (file not found, not a WAV file,
unsupported WAV format, longer than 60 s); the read-only `slot_status` output
carries that per slot (3 bits each, `LoadStatus` in `include/mosaic_core.hpp`).
One loaded sample is enough to play: trigger it with MIDI notes, or start the
transport for the autonomous triggers.

Until 2026-12, only 16-bit PCM loaded (and 32-bit float without the extensible
header); everything else failed silently while the slot still showed its file
name.

## Velocity

Incoming note velocity scales slice gain as `0.25 + 0.75 * vel/127`; velocity 0
is note-off. Autonomous triggers use a fixed velocity of 96.

## Pitch bend

Mosaic follows MIDI pitch bend **per channel**, so it can be driven by a per-channel
retuner such as Retune (one note per channel, each with its own bend). Each slice
voice follows the bend of the channel its note arrived on; bends on other channels
do not touch it. The range is the **Pitch bend range** control (1-24 semitones,
default 2, the same for every channel; set it to match Retune's Bend range). Bend is
applied at block resolution to slices already sounding.

The note only sets the pitch when **Pitch range** is 0. At any other setting each
slice gets a random transpose within that range and the note is ignored (the default
is 7), so set Pitch range to 0 to hear bend. The panel's **Reroll** button beside
**Variation seed** commits a fresh seed in 1-65535.
