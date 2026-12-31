# downspout

About a hundred VST3 plugins (MIT, C++/[DPF](https://github.com/DISTRHO/DPF)): mostly generative and algorithmic MIDI tools, instruments and audio effects.
There are screenshots, notes and a plugin finder on the [project site](https://danja.github.io/downspout/).

## Install All Plugins (from [Releases](https://github.com/danja/downspout/releases))

1. Download the zip for your platform from GitHub Releases:
   - `downspout-<version>-linux-x86_64-vst3.zip`
   - `downspout-<version>-macos-universal-vst3.zip` (Apple Silicon and Intel Mac)
   - `downspout-<version>-windows-x86_64-vst3.zip`
2. Unzip it. It contains one `.vst3` bundle per plugin.
3. Copy **all** the `.vst3` bundles into your VST3 folder:

**Linux** (`~/.vst3`):

```bash
mkdir -p ~/.vst3
cp -r *.vst3 ~/.vst3/
```

### Dependencies

The release zips are self-contained: using them needs only a VST3 host, no build
tools or extra libraries. The one optional runtime helper is `zenity`, which
gives Campione a multi-file WAV chooser; without it the button falls back to the
DPF built-in single-file browser.

See also : [docs/requirements.md](docs/requirements.md)

To build from source, run `./install.sh`, and/or see below.

Scripts where applicable assume the repo has been cloned into `$HOME/github/downspout`


Sometimes it gets stuck on the debug build, check with:

`grep '^CMAKE_BUILD_TYPE' "$HOME/github/downspout/build/CMakeCache.txt"`

if in doubt, run `./rebuild.sh`, which contains :

```bash
DOWNSPOUT_BUILD_DIR="$PWD/build-release" DOWNSPOUT_RUN_TESTS=0 ./install.sh
```

**macOS** (`~/Library/Audio/Plug-Ins/VST3`, or `/Library/Audio/Plug-Ins/VST3` for all users):

```bash
mkdir -p ~/Library/Audio/Plug-Ins/VST3
cp -r *.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

**Windows** (`C:\Program Files\Common Files\VST3`, run PowerShell as Administrator):

```powershell
Copy-Item -Recurse -Force *.vst3 "C:\Program Files\Common Files\VST3\"
```

4. Restart your DAW or force a VST3 rescan.

I haven't tested the macOS and Windows builds, and those packages leave out
`sidecar.vst3`. macOS may quarantine unsigned downloads. If a plugin gets
blocked, run `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/*.vst3`.

Details of local installs and release packaging are in [docs/install.md](docs/install.md) and [docs/release.md](docs/release.md).

## About

Each plugin is a portable C++ core with deterministic tests, a thin DPF wrapper and a custom NanoVG UI in a shared look. The VST3 creator is `danja` and the group is `Downspout`.
Some are ports or redesigns of LV2 and JSFX plugins, and the plugin docs say which.

Demos: [Jack's Dream](https://youtu.be/Rd-ACU0JUdo), [another example](https://www.youtube.com/watch?v=DrAHdaJolyc).
See also: [Transmission](https://danja.github.io/transmission/) (Generative Audio Workstation), [Valis](https://danja.github.io/valis) (Virtual Analog LLM Integrated System),
[Flues](https://github.com/danja/flues) (the earlier LV2 plugins and Web Audio toys).

## Build and Install on Linux

### Prerequisites

**Toolchain:** CMake 3.20+, a C++20 compiler (GCC or Clang) and `pkg-config`.
Ninja is optional. On Debian/Ubuntu:

```bash
sudo apt install -y cmake g++ pkg-config
```

All third-party libraries are vendored under [`third_party/`](third_party/): DPF
(the VST3 wrapper and NanoVG UI), stb_vorbis (Fontana's SF3 samples),
NeuralAmpModelerCore and Eigen (NAM), and nlohmann/json with cpp-httplib (the Sam
and Campione MCP servers). Nothing extra needs downloading to build.

**Linux UI headers** (DPF's OpenGL/X11/DBus backend):

```bash
sudo apt install -y \
  libdbus-1-dev libgl1-mesa-dev \
  libx11-dev libxcursor-dev libxext-dev libxrandr-dev libxrender-dev
```

**Optional:** `zenity` for Campione's multi-file WAV chooser (see above). A
VelociLoops checkout at `~/github/VelociLoops`, or
`-DDOWNSPOUT_VELOCILOOPS_DIR=<path>`, enables REX2 import in Campione.

**Development extras** — tests, screenshot capture and host checks:

```bash
sudo apt install -y \
  carla ninja-build libxfixes-dev libjack-jackd2-dev jackd2 \
  xvfb xdotool x11-utils imagemagick jq
```

To build and install locally:

```bash
./install.sh
```

That configures `./build`, builds the enabled plugins, runs `ctest` and
installs the bundles into `~/.vst3`. To change that:

```bash
DOWNSPOUT_VST3_DIR=/some/other/path ./install.sh
DOWNSPOUT_RUN_TESTS=0 ./install.sh
```

Restart your DAW or force a rescan afterwards. Some hosts cache plugin names, makers, categories and homepage metadata separately from the bundle.

## Plugins

The [plugin reference](docs/pages/plugins-summary.md) has the ports, MIDI roles and CC maps for every plugin.
[Composing with agents](docs/pages/composing.md) shows how an AI agent uses the generated plugin catalog
(`docs/catalog.json`) to load and set up the plugins in REAPER, through reaper-mcp and Valis.

| Plugin | Bundle | Type | Notes |
| --- | --- | --- | --- |
| [bassgen](plugins/bassgen/README.md) | `bassgen.vst3` | MIDI generator | Transport-aware bass generator with persistent pattern state, style modes, and MIDI follow/dodge controls. |
| [p-mix](plugins/p-mix/README.md) | `p_mix.vst3` | Audio effect | Transport-aware probabilistic stereo gate/mix effect. Oppose slider: inputs 3–4 sidechain reduces audible bias when busy. |
| [e-mix](plugins/e-mix/README.md) | `e_mix.vst3` | Audio effect | Transport-aware Euclidean stereo gate with redesigned UI. |
| [m-mix](plugins/m-mix/README.md) | `m_mix.vst3` | MIDI effect | Transport-aware MIDI gate combining `p-mix` transitions with `e-mix` Euclidean blocks. |
| [t-mix](plugins/t-mix/README.md) | `t_mix.vst3` | Audio mixer | Eight mono input strips with level, pan, mute, solo, metering, and stereo master output. |
| [Mixgen](plugins/mixgen/README.md) | `mixgen.vst3` | MIDI control generator | Random, quasi-random, and Euclidean producer lanes for T-Mix channel gains. |
| [Loopdelay](plugins/loopdelay/README.md) | `loopdelay.vst3` | Audio effect | Stereo delay/capture looper with free or BBT-locked time and MIDI-controlled time/feedback. |
| [Lightverb](plugins/lightverb/README.md) | `lightverb.vst3` | Audio effect | Fixed-cost stereo FDN reverb with insert/send operation and MIDI-controlled mix/space. |
| [melgen](plugins/melgen/README.md) | `melgen.vst3` | MIDI generator | Phrase-aware melody generator with contour, answer, structure, and follow controls. |
| [rift](plugins/rift/README.md) | `rift.vst3` | Audio effect | Transport-locked live/sample buffer disruptor with WAV loading, chop/stutter repeats, reverse, skip, smear, and pitch-slip actions. |
| [Orchid](plugins/orchid/README.md) | `orchid.vst3` | Audio effect | Transport-aware voiced freeze/hold effect with autocorrelation capture and grid-synced loop holds. |
| [Ambo](plugins/ambo/README.md) | `ambo.vst3` | Audio effect | Stereo ambient processor with rearrangeable time, spectral, tape, shimmer, delay, drive, and feedback modules. |
| [drumgen](plugins/drumgen/README.md) | `drumgen.vst3` | MIDI drum generator | Pattern generator with meter-aware styles, fills, Breakbeat/Amen/Jungle/Hip Hop genres, and clave-led Rumba/Samba/Township Jive grooves. |
| [drumkit](plugins/drumkit/README.md) | `drumkit.vst3` | Instrument | Port of the `flues` drum synth with stereo output, one MIDI input, and mixer-style UI. |
| [syrinx](plugins/syrinx/README.md) | `syrinx.vst3` | Instrument | Avian syrinx voice (Mindlin-Laje model, 10 bird presets): MIDI plays phrases of chirping syllables, or audio in is tracked for pitch and loudness and steers the bird. |
| [cadence](plugins/cadence/README.md) | `cadence.vst3` | MIDI effect | Transport-aware MIDI harmonizer and comping generator. |
| [arpgen](plugins/arpgen/README.md) | `arpgen.vst3` | MIDI effect | Transport-synced chord-capture and scale-derived arpeggiator. |
| [counterpointer](plugins/counterpointer/README.md) | `counterpointer.vst3` | MIDI generator/effect | Learns incoming MIDI and emits a monophonic counter-melody. |
| [Sidecar](plugins/sidecar/README.md) | `sidecar.vst3` | MIDI generator | MIDI phrase player for generated solo material with local deterministic and localhost coordinator modes. |
| [gremlin](plugins/gremlin/README.md) | `gremlin.vst3` | Instrument | Chaotic glitch instrument with scenes, macros, actions, and performance controls. |
| [gremlin-driver](plugins/gremlin-driver/README.md) | `gremlin_driver.vst3` | MIDI effect | MIDI modulation and action sequencer intended to drive `gremlin`. |
| [ground](plugins/ground/README.md) | `ground.vst3` | MIDI generator | Long-form bass generator with Dub/Jazz styles, phrase planning, and guarded bass-register output. |
| [floozy](plugins/floozy/README.md) | `floozy.vst3` | Instrument | Corrected 8-voice hybrid physical/modulation synth derived from `floozy-poly`. |
| [basilico](plugins/basilico/README.md) | `basilico.vst3` | Instrument | Monophonic bass synth with Dub/Acid wobble, tempo sync, squelch, and upright/electric/industrial models. |
| [Bore](plugins/bore/README.md) | `bore.vst3` | Instrument | Eight-voice lip-reed waveguide with turbulent instability and upper-mode capture. |
| [campione](plugins/campione/README.md) | `campione.vst3` | Instrument | Multi-zone sampler with WAV loading, REX2 slice import, wavetable auto-detection, recording, gap-fill pitch shift, and crossfade looping. |
| [fontana](docs/pages/_products/fontana.md) | `fontana.vst3` | Instrument | SF2/SF3 SoundFont player with WAV/Ogg sample loading, editable slices, persistent file state, and an auditioning file browser. |
| [canticle](plugins/canticle/README.md) | `canticle.vst3` | Instrument | 12-voice keys, reed, pad, pluck, and glass synth for melody, counterpoint, and chords. |
| [moka](plugins/moka/README.md) | `moka.vst3` | Instrument | Modal hit-object synth (xylophone, glockenspiel, woodblock, glass, metal, tube) with 10 controls, 10 presets, and selectable 1–12 voice polyphony. |
| [tuney-vst](plugins/tuney-vst/README.md) | `tuney_vst.vst3` | Instrument/MIDI generator | Turns focused typing or stored text into microtonal synthesized audio and ordinary MIDI notes. |
| [luma](plugins/luma/README.md) | `luma.vst3` | MIDI generator | Launchpad-oriented performance generator where lit pads become bass, chord, melody, and drum agents. |
| [paunchlad](plugins/paunchlad/README.md) | `paunchlad.vst3` | Audio effect/instrument | Launchpad dub performance effect with echo throws, sirens, spring splashes, dropouts, and chops. |
| [lifeform](plugins/lifeform/README.md) | `lifeform.vst3` | MIDI generator | Conway Game of Life sequencer for Launchpad, evolving one generation per beat into melodic or drum MIDI. |
| [plank](plugins/plank/README.md) | `plank.vst3` | Instrument | Eight-voice synthesizer derived from Plinky, played from a Launchpad grid with one voice per column. |
| [pratt](plugins/pratt/README.md) | `pratt.vst3` | Instrument/Audio effect | Number-theoretic synthesizer and filter built from Pratt polynomials: eleven GM voices, a stable all-pole Pratt filter with two cascading index controls, or both. |
| [retune](plugins/retune/README.md) | `retune.vst3` | MIDI effect | Retunes any note stream to a Scala `.scl` scale with one pitch bend and one output channel per note, for synths with per-channel bend (MPE-style). |
| [markov](plugins/markov/README.md) | `markov.vst3` | MIDI generator | Markov-chain melody generator: a random walk through a visible 12x12 transition matrix that you draw, fill from one of eight styles, or learn from a line you play; scale-masked, optional second order, repeatable from any position. |
| [melevolve](docs/pages/_products/melevolve.md) | `melevolve.vst3` | MIDI generator | Port of Melogen's evolutionary melody generator: five rows to play and vote on, More/Evolve/New population, a genetic algorithm over scale degrees, and live MIDI out with internal, incoming MIDI Clock, or host BBT timing. |
| [sprout](plugins/sprout/README.md) | `sprout.vst3` | MIDI generator | L-system melody generator: seven grammars (Plant, Koch, Dragon, Sierpinski, Cantor, Levy, Tree), or your own typed into the Custom editor, rewritten per generation and played as a scale-quantised line, optionally growing one generation every N bars. |
| [xoxolo](plugins/xoxolo/README.md) | `xoxolo.vst3` | MIDI generator | Simple x0x-style drum pattern editor with 11 drumkit lanes and a 32-step maximum. |
| [PadSeq](plugins/padseq/README.md) | `padseq.vst3` | MIDI generator | Paged 8x8 Launchpad step sequencer with note/time grid, 1-32 steps, canonical scales and GM drum mapping. |
| [Energise](plugins/energise/README.md) | `energise.vst3` | Audio effect / offline tool | Captures host-BBT-aligned bars of a drum break, detects and classifies hits, edits and quantises them on the DAW grid, then resynthesises and loops the result with Audio Out, MIDI Out and BBT Loop switches. |
| [Dapple](plugins/dapple/README.md) | `dapple.vst3` | Instrument | Eight-voice synthesiser whose waveforms grow, merge and move as Turing's reaction-diffusion patterns do, with a live view of the stripes. |
| [Genie](plugins/genie/README.md) | `genie.vst3` | Instrument | DDSP neural instrument breeder: choose one of eleven pretrained neural instruments (violin, flute, trumpet, sax, voice...), then breed it four variants at a time; `.genie` presets. |
| [Paddy](plugins/paddy/README.md) | `paddy.vst3` | Instrument | Reverse swells and forward rings from ten measured bell modes, with stereo ambience. |
| [Harmonic Atlas](plugins/harmonic-atlas/README.md) | `harmonic_atlas.vst3` | MIDI generator | Autonomous tonal, modal, chromatic-mediant, and neo-Riemannian-inspired harmony. |
| [Conductor](plugins/conductor/README.md) | `conductor.vst3` | MIDI generator | Long-form section and scene-command generator. |
| [Drift](plugins/drift/README.md) | `drift.vst3` | MIDI modulator | Four seeded CC lanes with LFO, sample-and-hold, walk, chaos, and follower modes. |
| [Mnemosyne](plugins/mnemosyne/README.md) | `mnemosyne.vst3` | MIDI effect | Fixed-capacity motif capture, memory, transformation, and recombination. |
| [Polymeter](plugins/polymeter/README.md) | `polymeter.vst3` | MIDI generator | Four Euclidean lanes with coprime lengths, ratchets, probability, and drift. |
| [Oracle](plugins/oracle/README.md) | `oracle.vst3` | Audio/MIDI effect | Bounded audio/MIDI analysis with CC and guarded note responses. |
| [Mosaic](plugins/mosaic/README.md) | `mosaic.vst3` | Sampler instrument | Four-slot WAV sampler with deterministic slicing and autonomous triggering. |
| [Resonance Garden](plugins/resonance-garden/README.md) | `resonance_garden.vst3` | Audio effect | MIDI-tuned damped resonator bank (up to 12 voices) with a 23-scale internal fallback. |
| [Orbit](plugins/orbit/README.md) | `orbit.vst3` | Audio effect | Seeded transport-aware stereo trajectories, distance filtering, and conservative Doppler. |
| [Guardian](plugins/guardian/README.md) | `guardian.vst3` | Safety effect | Clip interpolation, look-ahead limiting, auto drive, 4x true-peak guard and protection-density meter. |
| [Skream](plugins/skream/README.md) | `skream.vst3` | Audio effect | Scream filter: SVF lowpass/highpass with ADAA2 feedback saturation for dubstep growl. Ten presets, MIDI CC control via Drift. |
| [Chipper](plugins/chipper/README.md) | `chipper.vst3` | Audio effect | 1980s video game lo-fi processor: bitwise quantization, sample-rate reduction, and clock jitter. |
| [magneto](plugins/magneto/README.md) | `magneto.vst3` | Instrument | Physically informed combustion engine generator: four-stroke cycle, waveguide cylinders, intake runners, extractors, muffler and tailpipe. RPM follows notes (two octaves down), CC, automation or host tempo. |
| [Fathom](plugins/fathom/README.md) | `fathom.vst3` | Instrument | Four-voice drone synthesiser: five generator algorithms (analog, shaper, sines, wavetable, cluster) into a notch filter and a delay network with a frequency shifter in its feedback loop. CC 1-4 are Drift's default lane CCs. |
| [Trajectory](plugins/trajectory/README.md) | `trajectory.vst3` | Instrument | Eight-voice polygon-bounce synthesiser: a point bouncing inside a 3-12 sided polygon is the oscillator, with a full ADSR. CC 1-6 are the six oscillator controls, so Drift lanes (CC 1-4) drive it unconfigured. |
| [Beards](plugins/beards/README.md) | `beards.vst3` | Audio effect | Granular texture processor after Mutable Instruments Beads: a 4 second stereo buffer replayed by up to 32 grains, with feedback, freeze and reverb; controllable from Drift (CC 1-12) and Conductor (CC 21-24). |
| [Primefold](plugins/primefold/README.md) | `primefold.vst3` | Audio effect | Prime-harmonic feedback pitch shifter: direct 2x/3x/5x voices, composites via recirculation, bounded loop with explicit delay. |
| [Grist](plugins/grist/README.md) | `grist.vst3` | Audio effect | Granular grain delay: tempo-syncable windows, per-grain random start, reverse, pan, length and scale-quantised pitch, with a filtered feedback loop. |
| [Ladder](plugins/ladder/README.md) | `ladder.vst3` | Audio effect | Four-pole saturating low-pass ladder filter: logarithmic cutoff, self-oscillating resonance, bass compensation, drive, mix, output, and a live response plot. |
| [Monochord](plugins/monochord/README.md) | `monochord.vst3` | Instrument | Eight-voice waveguide string: pluck, bow or hammer, a loop tuned from its own phase delay, damping, stiffness, pickup comb and body, with a plot of the string and its harmonics. |
| [NAM](plugins/nam/README.md) | `nam.vst3` | Audio effect | Neural Amp Modeler player: loads `.nam` amp models and `.wav` cabinet IRs, with input gain, noise gate, three-band tone, IR cuts, dry/wet and level meters; models at other sample rates are resampled. |
| [Thumper](plugins/thumper/README.md) | `thumper.vst3` | Instrument | Kick drum generator: ten engines (virtual analog, modal, FM, 808, 909 and more), style presets, pitch/filter/amp envelopes, second-engine layer and distortion. Any note triggers a kick; channel 10 plays at fixed pitch. |
| [Snatch](plugins/snatch/README.md) | `snatch.vst3` | Instrument | Snare drum generator: five engines (tone+noise, metal, brush, electronic, acoustic), five presets, Pitch, Tone, Noise, Snap, Body, Decay and distortion. Any note triggers a hit. |
| [Tops](plugins/tops/README.md) | `tops.vst3` | Instrument | Hi-hat and cymbal generator: ten instruments, six engines, five presets; a closed or pedal hat chokes an open hat. Any note triggers the selected instrument. |
| [Interleaver](plugins/interleaver/README.md) | `interleaver.vst3` | Audio effect | Two stereo inputs (A on 1/2, B on 3/4) woven into one stereo output: time-domain slicing, free or locked to the tracked pitch of either input, with hard/linear/cosine edges and jitter; or phase-vocoder bin interleaving (Bins, Mag/Phase, Loudest) with drift. Pattern display. 2048 samples latency in both modes. |
| [HeavyVerb](plugins/heavyverb/README.md) | `heavyverb.vst3` | Audio effect | Master-bus reverb: one to six dimensions (wall pairs), each with a Distance in metres, Damping and feedback Filter; pre-delay, early reflections, modulation, wet cuts and width; Shimmer, Swell, Duck, Gate and Freeze; fifteen presets. No latency, dry path untouched. |
| [Spense](plugins/spense/README.md) | `spense.vst3` | Audio effect | Stereo phase disperser: up to eight cascades of eight all-pass filters (Stack, Frequency, Resonance, Drift, Pre/Post Gain, 0 dB clip) with a group-delay plot; reports 7 samples of latency per cascade. |
| [Clatter](plugins/clatter/README.md) | `clatter.vst3` | Instrument | General MIDI percussion: toms, bongos, congas, timbales, surdos, agogos, bells, claves, wood blocks, castanets, shakers, vibraslap, clap and guiros on their GM notes (31 sounds in five families), with per-family Tune, Decay and Tone, choke groups and stereo placement. |
| [GasPipe](plugins/gaspipe/README.md) | `gaspipe.vst3` | Instrument | Physical modelling: four coupled pipes per note with Steam, Flue, Reed and Lip mouths, laid out for an Akai MIDImix (three knob pages, LED feedback, printable overlay), with LFOs, morphing scenes, reverb and an audio input. |
| [Nodal](plugins/nodal/README.md) | `nodal.vst3` | Instrument | Physically modelled drum kit: five drums and four cymbals built from size, tension and thickness, sounding different wherever they are hit, with a level for each pattern, sympathetic ringing, a room and nine kits. Ideas from [Antinode](https://github.com/jackobailey/antinode). |
| [Quartet](plugins/quartet/README.md) | `quartet.vst3` | Instrument | Eight-voice four-operator FM synthesizer: eleven algorithms drawn as diagrams, band-limited operators, feedback, pitch envelope, filter and optional 2x oversampling. |
| [Strata](plugins/strata/README.md) | `strata.vst3` | Instrument | Eight-voice wavetable synthesizer: band-limited tables with Position, Bend/Sync/Fold warp, sine sub, unison, multimode filter, two envelopes and an LFO. |
| [Trio](plugins/trio/README.md) | `trio.vst3` | Audio effect | Three-band dynamics: adjustable flat-summing crossovers, per-band downward compression and upward lift, Time and Amount macros, and live per-band gain bars. |
| [Infra](plugins/infra/README.md) | `infra.vst3` | Audio effect | Stereo VCA driven by a beat-locked LFO: a whole multiple of the host beat rate within 1-20 Hz (Auto picks the nearest to 10 Hz), eight waveforms, 0/90/180/270 degree phase per channel, default range 0 to -3 dB. |
| [Spindown](plugins/spindown/README.md) | `spindown.vst3` | Audio effect | Tape stop and start: the tape slows to a standstill (pitch and time falling together) and spins back up. Trigger by hand, from held MIDI notes, or on a bar cycle locked to the host; Stop Time, Start Time and Curve shape it; CC 1-4 on a channel. |
| [Wheelhouse](plugins/wheelhouse/README.md) | `wheelhouse.vst3` | Instrument | Tonewheel organ: 91 tone wheels, nine drawbars per manual (upper and lower) and two for the pedals on their own MIDI channels, upper-manual percussion, scanner vibrato and chorus, key click, drive, tone, CC 11 swell. |
| [Whirligig](plugins/whirligig/README.md) | `whirligig.vst3` | Audio effect | Rotary speaker: drum and horn rotors, two microphones, Slow/Fast inertia, optional lock to the host tempo and bar position, CC 1/2 speed switch. |
| [Chorale](plugins/chorale/README.md) | `chorale.vst3` | Audio effect | Stereo chorus: Juno-style I / I+II / II voicings or a Custom 1-4 voice chorus, Tone, Width, Mix, CC 1-4. |
| [Silken](plugins/silken/README.md) | `silken.vst3` | Audio effect | Vocal strip: rumble filter, plosive guard, de-esser (band/wide, listen), warmth / presence / air EQ, sparkle, output. |
| [Fresco](plugins/fresco/README.md) | `fresco.vst3` | Audio effect | Spectrogram painter: loads a PNG, PGM/PPM or BMP picture and paints it into the audio's spectrogram (height = frequency, brightness = level, playhead sweeps the picture). |
| [Octet](plugins/octet/README.md) | `octet.vst3` | Audio effect | Eight-band parametric equalizer: bell, shelves, notch, 12 and 48 dB cuts, Stereo/Left-Right/Mid-Side with per-band channel assignment, and a draggable response plot. |
| [Glue](plugins/glue/README.md) | `glue.vst3` | Audio effect | Stereo-linked bus compressor: soft knee, sidechain high-pass, peak or RMS detector, auto release, soft clip, parallel mix, with a transfer-curve and gain-reduction display. |
| [Sam](plugins/sam/README.md) | `sam.vst3` | Instrument | Speech synthesiser: SAM (Software Automatic Mouth, 1982) as a MIDI instrument that speaks a word per note at the key's pitch, or as text-to-speech with the words locked to the host transport. Editable text, SAM's voice presets. A second voice, Gecko, is Geckospeach by Dan Brickley (danbri.org), a vocal-tract model that reads whole sentences. SAM's source is vendored without a licence: see plugins/sam/third_party/sam/SAM-LICENSE.md. |
| [Qune](plugins/qune/README.md) | `qune.vst3` | Audio effect | Pitch quantiser: tracks the pitch of a voice or instrument and moves it to the nearest note of one of 24 scales, or to held MIDI notes. **Harmony** sings a held chord with the same voice. Three quality tiers (splice delay line, PSOLA, phase vocoder), optional glide, formant preserve/shift. Latency is reported and shown. |
| [Polyscribe](plugins/polyscribe/README.md) | `polyscribe.vst3` | Audio/MIDI effect | Polyphonic audio-to-MIDI generator: listens for melody, bass, chords or drum onsets and writes note messages with range, polyphony, gate, release and velocity controls. |
| [Splay](plugins/splay/README.md) | `splay.vst3` | Audio effect | Stereo matrix and image shaper: four per-input routing gains, mid/side Width, a fractional right-channel Image Delay, Invert R, Output level and click-free Bypass. No MIDI, transport or state. |
| [Gate](plugins/gate/README.md) | `gate.vst3` | Audio effect | Linked stereo noise gate with internal or external sidechain, sidechain high-pass, hysteresis, hold, attack/release shaping, range, output trim and live detector, reduction and gate-status meters. |
| [Tilt](plugins/tilt/README.md) | `tilt.vst3` | Audio effect | Linked stereo master-bus tone control with a straight-line dB response against log frequency, a draggable Pivot Freq and Angle, selectable 6/12/24 dB per octave, switchable minimum-phase IIR or linear-phase FFT, and a live 64-band spectrum. |
| [Prism](plugins/prism/README.md) | `prism.vst3` | Audio effect | Banded spectral delay: 1-8 log-spaced bands, each with its own left/right delay (to 2 s) and feedback, per-band solo, low/high cut, four FFT sizes. Latency is reported and shown. |
| [Mouth](plugins/mouth/README.md) | `mouth.vst3` | Audio effect | Vowel filter: five formant band-passes morph between A, E, I, O and U on an x-y pad (bass, tenor, alto, soprano), with shift, resonance, stereo spread, drive and air. Drift CC 1-4. No latency. |
| [Quefrency](plugins/quefrency/README.md) | `quefrency.vst3` | Audio effect | Cepstral formant and harmonic shifter: envelope and excitation transformed independently; latency reported to the host. |
| [ToneWorm](plugins/worms/README.md) | `worms.vst3` | MIDI generator | Paterson's Worm Tonnetz melody generator with six directional rules, scale quantization, Conductor CC, and Randomize/Mutate actions. |
| [Ghost](plugins/ghost/README.md) | `ghost.vst3` | Audio/MIDI effect | Audio-triggered ghost-note generator: BBT-quantised ghost drums on ch 10 or notes on a selectable channel, driven by Drift CC 1–4. |
| [Spliff](plugins/spliff/README.md) | `spliff.vst3` | Audio effect | Adaptive transient processor in the Spiff manner: per-band dynamic cuts or boosts only where transient energy lives. |
| [HelterSkelter](plugins/helterskelter/README.md) | `helterskelter.vst3` | Audio effect | Automatic wah pedal: resonant lowpass driven by the input envelope and/or a BBT-synced ADSR cycle, with Drift CC control. |
| [Treatment](plugins/treatment/README.md) | `treatment.vst3` | Audio effect | Physically modelled acoustic treatment panel: a mass-air-mass absorber whose resonance and absorption come from real cavity, gap, facing mass and flow resistivity, with a seeded Randomise and five Drift CC lanes. |
| [Box](plugins/box/README.md) | `box.vst3` | Audio effect | Physical model of a wooden instrument structure: plate modes, soundhole and cavity driven through XY excitation/pickup positions; extreme geometry and drive ranges for naturalisation or special effects. CC 1–4. |
| [Voxmod](plugins/voxmod/README.md) | `voxmod.vst3` | Audio effect | Vocoder, ring modulator and live convolution cross-synthesis: inputs 1/2 are the source, inputs 3/4 the carrier/live IR; Mix balances ring and vocoder, Conv Mix fades them against sliding-window FFT convolution with source/IR feedback. |
| [Sinevox](plugins/sinevox/README.md) | `sinevox.vst3` | Audio effect | Formant tracker with two voices: speech on inputs 1/2 is analysed for up to eight formants (frequency, Q, amplitude) that drive a band-pass vocoder bank on 3/4 or a bank of sine oscillators (sine-wave speech). MIDI CC and note control, formants out as CCs or notes. |
| [Keyframe](plugins/keyframe/README.md) | `keyframe.vst3` | Audio effect | Extrema-sampling time stretch after DAFx26: the input reduces to timestamped local extrema whose spacing drives the overlap-add splice length. No transient detector. |
| [Sieve](plugins/sieve/README.md) | `sieve.vst3` | Audio effect | Spectral sieve: an STFT mask that keeps only partials near the notes of a chosen scale or held MIDI notes, in every octave. |
| [Zmorph](plugins/zmorph/README.md) | `zmorph.vst3` | Audio effect | Z-plane morph filter: morphs between two pole/zero sets (low-pass to high-pass) with cutoff, resonance and morph controls. |
| [Scope](plugins/scope/README.md) | `scope.vst3` | Audio effect | Spectrum analyser and level meter: 64 log-spaced bands from 20 Hz to 20 kHz with a labelled axis, peak/RMS/correlation, audio passes through. |

## Architecture

Mixgen, T-Mix, Loopdelay and Lightverb can form a loosely coupled automatic mix chain through [Producer Control Bus v1](docs/producer-control-bus.md).

Every plugin follows the same pattern. DSP, MIDI, transport and state live in a host-agnostic C++ core with deterministic tests. A thin DPF wrapper translates host timing, parameters, MIDI and state. The UI is plugin-specific and driven by the wrapper's parameters and status.

Shared code is in [include/downspout](include/downspout/) and [src/common](src/common/), and the plugins are under [plugins](plugins/).

There's a shared meter model, so transport-aware generators can tell simple, triple, compound and odd groupings apart. Musical style is still uneven: `bassgen` and `drumgen` have explicit style modes, while pickups, phrase endings and folk idioms are future work.

## Agent skills

Claude Code skills live in `skills/<name>/SKILL.md`, with relative symlinks in `.claude/skills/<name>` so Claude Code finds them. The plugin-authoring ones are `new-plugin`,
`drum-voice-plugin`, `magneto-ui`, `plugin-core-tests`, `extend-genre-or-scale` and `debug-reaper-scan`.
To add one, create `skills/<name>/SKILL.md` and run `ln -s ../../skills/<name> .claude/skills/<name>`.
The skills point at `CLAUDE.md` and `docs/` instead of copying them, so when a rule changes, edit those.

## Reference Docs

- [docs/pages/plugins-summary.md](docs/pages/plugins-summary.md): per-plugin ports, MIDI roles, CC maps and wiring, written for automated agents (also on the Pages site as "Reference")
- [docs/pages/composing.md](docs/pages/composing.md): using the catalog with reaper-mcp and Valis (on the Pages site as "Composing")
- [docs/catalog.md](docs/catalog.md): the generated plugin catalog, its fields and the profile vocabulary
- [docs/midi-velocity.md](docs/midi-velocity.md): what incoming note velocity actually controls in each plugin
- [docs/process.md](docs/process.md): the AI-assisted workflow, skills, testing, builds, publishing and definition of done
- [docs/architecture.md](docs/architecture.md): build graph, layering, state, transport, UI, install and release conventions
- [docs/install.md](docs/install.md) and [docs/release.md](docs/release.md): local installs, release artifacts and the GitHub Actions workflow
- [docs/screenshots.md](docs/screenshots.md): capturing UI screenshots for the Pages site
- [docs/meter.md](docs/meter.md): the shared meter model and its musical limits
- [docs/requirements.md](docs/requirements.md): engineering requirements
- [docs/plan.md](docs/plan.md): direction and remaining work

## Current Work

Everything builds as VST3. What's left is mostly host validation: most of the newer plugins have only had their core tests and a look at the screenshot, not a go in a DAW.
After that, release validation, keeping packaging in step with local installs, and the first tagged release. Open ideas are in [TODO.md](TODO.md) and [docs/plan.md](docs/plan.md).

## Documentation

`docs/` is working notes, a lot of them drafts. The **GitHub Pages** site is built from `docs/pages` only (Jekyll, `.github/workflows/pages.yml`).

- Each plugin has `docs/pages/_products/<plugin>.md`. The front matter (`summary`, `screenshot`, `group` and so on) makes the index card and the Markdown body is the plugin page.
- Screenshots come from `scripts/capture-plugin-screenshots.sh` (see [docs/screenshots.md](docs/screenshots.md)). The text is in the product files.
- To preview locally: `jekyll serve --source docs/pages --destination /tmp/downspout-pages-site`
