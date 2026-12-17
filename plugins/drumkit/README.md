# drumkit port

`drumkit` is the Downspout VST3/DPF port of `flues/lv2/drumkit`.

The port keeps the LV2 synth behavior in a portable core and exposes it through a thin DPF instrument wrapper:

- stereo audio output;
- one MIDI input, responding to the original note map;
- 43 inherited synthesis and master parameters with the LV2 ranges/defaults preserved;
- 11 added per-instrument mute parameters plus appended kick transient and
  per-voice metal amount controls;
- v0.2: 50 more appended controls so that every voice has eight (see
  [docs/voice-controls.md](docs/voice-controls.md)): modal resonator banks (membrane, bar, bell, gong, cymbal),
  tuned feedback combs, wavefolders, decimators, ring modulation, pitch bends, ratchets and feedback. Every new
  control defaults to the v0.1 sound;
- a new custom NanoVG UI built around instrument strips, focused voice editing, and master bus controls.

UI notes:

- instrument strips provide selection, level, note reference, solo (S) and mute (M);
- the selected instrument is edited in a focused voice panel of two columns of
  four controls: the drum's shape on the left, character and extra resonators on
  the right;
- kick pitch is shown in Hz in the voice panel, while the stored parameter
  remains the normalized inherited LV2 value;
- master bus controls are grouped separately from per-voice controls.

Solo behavior (v0.3):

- 11 appended on/off parameters (`kick_solo` ... `clave_solo`), default off;
- while any solo is on, only soloed instruments sound; several can be soloed together;
- mute wins: an instrument that is both soloed and muted stays silent;
- an instrument left out by a solo behaves exactly like a muted one (below), and its strip is dimmed.

Mute behavior:

- muted instruments ignore incoming note-ons;
- enabling a mute resets that instrument voice immediately;
- muted instruments are skipped in the per-sample voice loop, reducing CPU for disabled voices;
- closed-hat note-ons still choke the open hat, even when the closed hat itself is muted.

Current MIDI map:

- Kick 36
- Clap 39
- Snare 40
- Crash 41
- Closed HH 42
- Low Tom 45
- Open HH 46
- High Tom 50
- Bash 51
- Cowbell 52
- Clave 53

All eleven voices scale with note velocity; velocity 0 is note-off.
