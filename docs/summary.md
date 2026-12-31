# Downspout Plugin Capability Summary

Downspout is a collection of mostly generative and algorithmic VST3 plugins. The common architecture is a portable C++ musical/DSP core, thin DPF host wrapper, persistent text state where needed, deterministic tests, and a custom NanoVG interface. REAPER identifies the plugins below with maker `danja`.

To place and set a plugin once chosen, use the generated [catalog](catalog.md) (`docs/catalog.json`): REAPER name, VST3 class id, every parameter with its host index, range, units and value names, state keys, ports, CC maps, and what goes before and after it.

## MIDI generators and processors

### BassGen (`bassgen.vst3`)

Transport-aware bass MIDI generator with persistent patterns, meter-aware rhythm, loop-boundary variation, and Auto, Straight, Reel, Waltz, Jig, and Slip Jig styles. Incoming MIDI can guide or suppress generated notes through configurable Follow/Dodge, channel/note matching, and sensitivity controls. Set **Conductor Ch** to receive Conductor's section CCs, which then steer density, accent, variation rate, and pattern resets automatically. The **Descending** genre plays one line down the scale across the pattern, ending on the root; **Color** sets how far it wanders from a strict staircase. Best used before a bass instrument such as Basilico.

### DrumGen (`drumgen.vst3`)

Transport- and meter-aware MIDI drum generator with pattern variation and fills. Its genre vocabulary includes Breakbeat, Amen, Jungle, and Hip Hop, making it useful for rapidly establishing rhythmic structure before DrumKit or another percussion instrument. Set **Conductor Ch** to receive Conductor's section CCs, steering density, variation, mutation rate, and pattern resets without manual automation.

### MelGen (`melgen.vst3`)

Phrase-aware melody MIDI generator. It shapes contour, question/answer behavior, longer structure, and reactions to incoming musical context rather than emitting unrelated random notes.

### Ground (`ground.vst3`)

Long-form bass MIDI generator with Dub and Jazz orientations, phrase planning, and guarded bass-register output. It is suited to evolving foundational lines rather than short repeating loops.

### ArpGen (`arpgen.vst3`)

Transport-synced arpeggiator. Chord mode captures incoming chord slices; Scale mode derives scale runs, triads, or sevenths from held register anchors. Supports straight and triplet rates from quarter to thirty-second notes, one to four octaves, and up/down alternating orders.

### Cadence (`cadence.vst3`)

Transport-aware MIDI harmonizer and comping generator. It can turn incoming material into harmonic support, making it useful between a chord source and an instrument.

### Counterpointer (`counterpointer.vst3`)

Learns incoming MIDI and emits a monophonic counter-melody. Useful for generating a second melodic voice that relates to, but does not merely double, the source.

### Sidecar (`sidecar.vst3`)

MIDI phrase player for generated solo material. It supports deterministic local generation and an optional localhost coordinator mode for externally supplied phrases.

### M-Mix (`m_mix.vst3`)

Transport-aware MIDI gate that combines probabilistic P-Mix-style transitions with E-Mix-style Euclidean blocks. It rhythmically removes or passes notes before they reach an instrument.

### GremlinDriver (`gremlin_driver.vst3`)

MIDI modulation and action sequencer designed for Gremlin. Multiple lanes and triggers send controller changes, scene/action commands, randomization bursts, and optional input pass-through, synchronized either to transport or an internal clock.

### Luma (`luma.vst3`)

Launchpad-oriented performance generator. Lit grid cells become coordinated bass, chord, melody, and drum agents, with transport-clocked or free-running steps and visual LED feedback.

### Lifeform (`lifeform.vst3`)

Conway's Game of Life MIDI sequencer for Launchpad. Each beat advances a cellular generation and maps living/born cells to melodic or drum notes, with scale mapping, velocities, gates, randomization, pattern seeding, and LED feedback.

### Xoxolo (`xoxolo.vst3`)

Straightforward x0x-style drum sequencer with 11 DrumKit-oriented lanes and patterns up to 32 steps. Useful when explicit hand-programmed dance patterns are preferable to generative rhythm.

### Mixgen (`mixgen.vst3`)

Transport-synchronized automatic producer for T-Mix. Eight repeatable gain
lanes use random, low-discrepancy quasi-random, or Euclidean patterns. Route
its MIDI output to the T-Mix track; fixed CC 20-27 address strips 1-8.
T-Mix, FX-only, and Full-bus profiles can also route four configurable macros
to Loopdelay and Lightverb. CC 19 owns/releases the producer bus.

### Loopdelay (`loopdelay.vst3`)

Stereo delay and capture looper designed for `T-Mix → Loopdelay → Guardian`.
Time can run freely from 20–4000 ms or follow the host BBT from a quarter beat
through four bars, straight, dotted or triplet. Synchronized loops stay on the
song position and start recording on the next beat, bar or loop line. Route controller MIDI to its track to drive time with fixed
CC 30 and feedback with CC 31; either CC temporarily takes over its saved panel
value until **Release MIDI** is pressed.
It supports optional CC 19 gating, per-chain MIDI channel filtering, and MIDI
through to the next effect.

### ToneWorm (`worms.vst3`)

Transport-locked MIDI melody generator that navigates a Tonnetz pitch lattice using Paterson's Worm algorithm. Six directional rules (each choosing from L120, L60, Straight, R60, R120) determine how the worm moves through pitch space, producing melodic lines with scale quantization, configurable register, and loop-boundary variation. Set **Conductor Ch** to receive CC 21–24 (density, velocity, vary, mutate). Route MIDI output to MelGen or any instrument. Randomize and Mutate actions make new rule configurations quickly.

### Lightverb (`lightverb.vst3`)

Fixed-cost stereo feedback-delay-network reverb that favors low CPU use over
natural-room simulation. It works as an insert or a 100% wet send, normally in
`T-Mix → Loopdelay → Lightverb → Guardian`. Producer MIDI uses fixed CC 32 for
Wet mix and CC 33 for Space, continuing the suite's non-conflicting control
range.
It supports the same CC 19 lifecycle, channel isolation, and MIDI-through
behavior as Loopdelay.

### Ghost (`ghost.vst3`)

Audio-triggered ghost-note generator. It listens to incoming audio (output
silent unless Audio Thru is on) and inserts MIDI ghosts quantised to the transport 16th
grid: onset accents jump to the next slot while quieter fills land on
off-16th slots with probability Density, pushed late by Drag. Drums mode
voices kick 36 and ghost snare 38 on MIDI channel 10; Notes mode walks a
pentatonic-minor ladder from Base Note on a selectable channel. Sensitivity,
Density, Velocity and Drag read Drift CC 1-4 by default. Ghosts only fire
while the transport runs. Natural partner: a dry drum bus into Ghost, with
Ghost MIDI driving DrumKit layered under the original kit.

### Sprout (`sprout.vst3`)

L-system melody generator. Pick one of seven grammars (Plant, Koch, Dragon,
Sierpinski, Cantor, Levy, Tree) or choose **Custom** and type your own rules into the
Rules field (`F; F -> F[+F]F`: start string, then rules separated by `;`), a number of
generations, a scale and a root; it plays
the rewritten string as a monophonic line locked to the transport. With **Grow every**
set it starts at generation 1 and gains a generation every N bars, so a piece thickens
over time. Output is plain MIDI, so feed any instrument; Cantor gives rhythm on one
pitch, Koch and Tree give melodic contour, and Plant gives long self-similar phrases.
Optional MIDI input (off by default): set **Pitch source** to Held (or Latched, which keeps the chord
after release) to play the pattern over the chord on its input (put Harmonic Atlas, Cadence or ArpGen in front of it), or set a
**CC channel** so Drift (CC 1-4) or Conductor (**Conductor ch**, CC 21-24) steers probability,
gate, range, generations, velocity and seed.

### Markov (`markov.vst3`)

Markov-chain melody generator. The melody is a random walk over the twelve pitch classes through a
12 x 12 transition matrix that you can see: brightness is each move's real chance and the digit is the
weight you set, and clicking a cell changes it. Eight styles fill the matrix (Stepwise, Triadic, Fifths,
Pentatonic, Blues, Chromatic, Tonic pull, Uniform), or switch **Learn** on and play a single line into
its input and it counts which note follows which. **Scale** keeps any matrix in key, **Chaos** sharpens
or flattens the favourites, **Order** 2 uses the two previous notes where it has learned them, and each
phrase restarts from the tonic so loops and renders repeat exactly. Output is plain MIDI; pair it with
Retune for microtonal Markov melodies.

### Melevolve (`melevolve.vst3`)

Port of Melogen's evolutionary melody generator. It shows five melodies on a sixteenth-note grid;
press the round Play button, vote − / 0 / +, then choose **More** for the next five, **Evolve** to
breed a generation from the votes, or **New population** to start again. A **Fave** button chooses
which row the top Favourite bar follows and which row starts when the host transport plays. The
scale, key, line (melody or bass), bars, time signature and GA rates are host parameters, and the
population, ratings and RNG state are saved with the project. Output is live MIDI on the selected
channel (no `.mid` export): the clock can be internal, incoming 24 PPQ MIDI Clock with
Start/Continue/Stop, or host BBT. Route its MIDI to an instrument on another track. The editor keeps
Melogen's light two-tab layout; Interact carries a compact one-line status.

### Retune (`retune.vst3`)

MIDI effect that retunes a note stream to a Scala (`.scl`) scale. Each held note is sent
on its own channel (2-16) after a pitch bend that moves the nearest 12-TET key onto the
scale degree, so put it between a generator (melgen, arpgen, cadence, ...) and an
instrument that honours per-channel pitch bend at the same range (default 2 semitones,
MPE-style). CC and program change reach every channel; incoming pitch bend and channel
aftertouch are dropped. With no file loaded it passes 12-TET through unchanged. Use it with Canticle, Moka, Floozy, Syrinx or Pratt, which bend per channel; other
instruments ignore the bend and will play 12-TET.

## Instruments

### DrumKit (`drumkit.vst3`)

Stereo synthesized drum instrument with a single MIDI input and mixer-style interface. It is the natural sound source for DrumGen, Xoxolo, Luma drum output, or conventionally authored GM-style drum MIDI.

### Basilico (`basilico.vst3`)

Monophonic bass instrument with Upright, Electric, Dub, Acid, and Industrial models. It includes note priority, glide, velocity accent, model-specific filtering/drive, tempo-synced or free wobble, stereo phase/flange modulation, and an acid-style Squelch macro.

### Canticle (`canticle.vst3`)

Twelve-voice instrument covering keys, reed, pad, pluck, and glass timbres. Designed for melody, counterpoint, chords, and layered harmonic parts.

### Floozy (`floozy.vst3`)

Eight-voice hybrid physical/modulation synthesizer derived from `floozy-poly`. Suitable for expressive leads, plucks, and unusual synthetic textures.

### Beards (`beards.vst3`)

Granular texture processor, a port of the Mutable Instruments Beads grain engine.
Stereo audio in; Position, Size, Shape, Pitch and Density shape the grains, Feedback,
Freeze, Reverb and Dry/Wet shape the result. Use it on pads, drum loops or vocals as a
send-style texture. Drift lanes default to CC 1-4 (Position, Size, Density, Dry/Wet);
Conductor drives Density, Dry/Wet and scatter on its channel and fires a grain on Reset.
Density 48-52% is silent, and Feedback plus Reverb can build up, so trim output.

### Grist (`grist.vst3`)

Granular grain delay. Stereo audio in; one grain starts every Window / Density and plays a
windowed slice of the recent input, scattered in time (Blur), direction (Reverse), pitch
(Pitch, plus Range on a Scale), length (Variance) and stereo position (Spread). Window and the
feedback Delay can follow the host tempo. Feedback runs the grains back through a delay and an
optional filter for evolving clouds. It adds latency (shown on the panel, not reported to
the host). Follow it with Resonance Garden for tuned resonances, or use it as a send texture;
reach for Beards instead when you want a freeze, reverb or Drift/Conductor control.

### Ladder (`ladder.vst3`)

Four-pole saturating low-pass ladder filter, stereo, with no latency; Drift CC 1-4 on a channel drive Cutoff, Resonance, Drive and Mix. **Cutoff** is
logarithmic from 20 Hz to 18 kHz; **Resonance** feeds the output back and the filter rings on its
own from about 85 %; **Bass Comp** restores the low end the feedback removes (100 % puts the
passband back at 0 dB, the default 50 % leaves it a few dB down); **Drive** pushes the saturators;
**Mix** and **Output** finish it. The panel draws the filter's response curve as you move the
controls. Put it on a synth or bass and automate Cutoff; reach for Skream instead when you want a
scream-style feedback filter, and Damiano after it for distortion. Resonance with full Bass Comp is
loud, so trim Output. See `plugins/ladder/docs/design.md`.

### Interleaver (`interleaver.vst3`)

An unusual two-input effect: input A (channels 1/2) and input B (3/4) are woven into one stereo output, aiming for interesting rather than
musical. **Time** mode alternates segments of A and B; the cycle length is a free **Slice**, or locked to the fundamental period tracked on A
or B (**Sync**, **Periods**), so the splices follow the pitch. **Balance** sets A's share, **Edge shape** and **Crossfade** soften the joins
(or leave them hard), **Jitter** randomises the cycle, **Stereo split** makes the right channel's pattern lag the left. **Spectral** mode
trades groups of FFT bins: **Bins** (whole bins), **Mag/Phase** (size from one source, phase from the other) or **Loudest** (the louder source
wins each bin), with **Bin width** and a rotating mask (**Drift**). Route a second track to channels 3/4 (REAPER: send with a channel offset).
Latency 2048 samples in both modes. See `plugins/interleaver/docs/design.md`.

### HeavyVerb (`heavyverb.vst3`)

A high-quality stereo reverb meant for the master bus, with no latency and the dry signal left alone. The room is built from one to six
**dimensions** (three by default), each a pair of parallel walls: **Distance** in metres sets how far apart, **Damping** how fast the highs
die, and **Filter** makes each reflection darker or thinner as it goes round. **Decay** is shared, so the tail stays smooth however many
dimensions you use. Pre-delay, early reflections, modulation, wet low and high cuts and width shape it; **Shimmer** (an octave up or down
fed back through the room), **Swell**, **Duck**, **Gate** and **Freeze** are the special effects. Fifteen presets: Master Glue to Canyon for
ordinary spaces, Shimmer Pad to Frozen Cloud for effects. Put it on the master bus at a low Mix; reach for Lightverb when you want a minimal, fixed-cost reverb.
See `plugins/heavyverb/docs/design.md`.

### Spense (`spense.vst3`)

Stereo phase disperser: up to eight cascades of eight all-pass filters that delay frequencies around
**Frequency** by a few milliseconds without changing the level. **Stack** adds cascades (each reports 7
samples of latency to the host), **Resonance** sets how broad or narrow and long the smear is (low Q gentle,
high Q ringing), **Drift** fans the stages apart and differently on each side for a wider image, and **Pre
Gain**, **Post Gain** and the **0 dB clip** handle level. The panel plots the group delay as you move the
controls. Put it on kicks, snares and plucks to soften or sweep their transients, or on a bus to widen it; reach
for Ladder or Skream instead when you want to change the tone. See `plugins/spense/docs/design.md`.

### Monochord (`monochord.vst3`)

Eight-voice waveguide string that can be **plucked**, **bowed** or **struck**. The loop is tuned from its own phase delay, so notes are in tune whatever you do to the string. **Position** sets where
along it you pluck, strike or bow (a string plucked a fifth of the way along has no fifth harmonic), **Decay** and **Damping** set how long it rings and how fast the highs die, **Stiffness** gives the sharp upper
partials of a thick string, and **Pickup** puts a comb filter along it. Two body resonances and a damper on note-off finish it. The panel shows the shape the string starts in and the harmonics that gives. Use it for
guitar-like plucks, hammered strings, bowed drones, or any of the generators (bassgen for a plucked bass, harmonic-atlas for chords). See `plugins/monochord/docs/design.md`.

### Dapple (`dapple.vst3`)

An eight-voice synthesiser whose waveform is a living pattern: stripes grow on a ring as Turing described for animal coats, and the ring is read once per cycle. Start from a preset (**Bloom**, **Talker**, **Wobble**, **Swarm**,
**Shimmer**, **Merge**, **Pluck**), move the formant with **Harmonic**, and set how restless it is with **Unrest** (2 or more, with **Focus** above 1) and **Rate**. Keep Focus up, or the note is heard at a harmonic. **Env to Drive** with Drive below 0
makes the pattern itself grow and dissolve with the note. Mono output: follow it with chorale or a reverb. Use it for evolving pads, vocal-like leads and drones; prefer strata or quartet for a sound that must stay put. See `plugins/dapple/docs/design.md`.

### Genie (`genie.vst3`)

A neural instrument you breed: eleven pretrained DDSP instruments (violin, flute, trumpet, saxophone, sung vowels, bassoon, clarinet, trombone, tuba, melodica, sitar)
synthesised from pitch and loudness by small recurrent networks. Choose a starter, then **Choose** among four bred variants per round (**Distance** sets how far they stray),
**Back** to undo, **Save** a `.genie` preset. Playing is MIDI with an envelope into the network's loudness input, so soft notes change timbre; up to eight voices or mono legato with
**Glide**. Use it for solo lines and pads with an acoustic, breathing quality; its sounds are only as tuned as the networks (abrupt legato jumps can dip on violin and flute).
About 27 % of a core for eight voices. In a host project or a Transmission render, a saved preset is the plugin's `sound` state: a Valis song loads one with
`val:pluginSettingFile "sound=genie/lead.genie"` (Valis `docs/song-workflow.md`). See `plugins/genie/docs/design.md`.

### NAM (`nam.vst3`)

Plays Neural Amp Modeler captures: load a **`.nam`** model (an amp, pedal or whole rig) and a **`.wav`** cabinet impulse response from the panel. The signal runs **Input gain** (the drive control), a **Noise gate**
before the model, the model, **Bass / Mid / Treble**, the cabinet with **Low cut** and **High cut**, then **IR gain**, **Dry / wet** and **Output gain**. **Mono sum** folds the input to one chain; **Stereo** runs one model per side
at twice the CPU. A model trained at another sample rate is resampled and the latency reported to the host. A standard WaveNet capture is about a third of a core; Mix needs no help from you, the dry signal is delayed to match.
Put it first on a guitar or bass track, or on a synth to make a distortion that follows playing level; reach for Damiano or Skream when you want a synthetic distortion with no files. See `plugins/nam/docs/design.md`.

### Quartet (`quartet.vst3`)

Eight-voice four-operator FM synthesizer. Four operators, each a sine, saw or square with its own ratio (or fixed frequency) and envelope, are connected by one of eleven
**algorithms**: the panel draws the routing so you can see which operator modulates which and which you hear. **FM Depth** sets how hard modulators push, **Feedback** roughens operator D,
and **Quality** 2x oversamples the voice for cleaner bright patches. A pitch envelope gives the classic FM "pluck" or kick, and one multimode filter shapes the result. Use it for electric
pianos, bells, plucks and metallic basses. Play it from a keyboard or from any of the generators (bassgen for a bass, melgen or harmonic-atlas for chords). See `plugins/quartet/docs/design.md`.

### Strata (`strata.vst3`)

Eight-voice wavetable synthesizer. Two oscillators each read a table family (Basic, Harmonics, Formant, Digital or Vintage) whose eight frames
**Position** scrolls through, and **Warp** (Bend, Sync or Fold) shapes the cycle; the tables are band-limited at every pitch, so high notes stay clean. Add a
sine **Sub**, **Unison** (voices play in step at Amount 0, then spread in detune and width), one multimode **Filter**, amplitude and filter envelopes, and an
**LFO** that can move the table position, the pitch and the cutoff. The filter envelope can also scroll Position, which is where wavetable pads come from. The
panel plots the waveform each oscillator is producing. Play it from a keyboard or from any of the generators (bassgen for a bass, melgen or harmonic-atlas for a
pad). See `plugins/strata/docs/design.md`.

### Wheelhouse (`wheelhouse.vst3`)

Tonewheel organ. Ninety-one tone wheels turn all the time and a held key connects nine footages (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1') to the output through **drawbars** set 0-8 in 3 dB steps. The **upper** and **lower** manuals have nine drawbars each and the **pedals** two (16' and 8'); they answer MIDI channels 1, 2 and 3 by default (set each, 0 = off). Upper-manual **percussion** adds a decaying 2nd or 3rd harmonic on the first key of a phrase and silences the 1' drawbar. **Vibrato/Chorus** V1-V3 and C1-C3 swing a short delay at 4-9 Hz on the upper and/or lower manual; **Key Click**, **Drive**, **Tone**, **Width** and **Volume** finish it, and CC 11 is the swell pedal. Four registrations (Jazz, Full, Flute, Reed) set a manual's drawbars in one click. Play it from a keyboard or from any generator (harmonic-atlas, cadence, bassgen on the pedal channel); follow it with a rotary speaker effect for the full sound. No velocity, no Leslie, no reverb. See `plugins/wheelhouse/docs/design.md`.

### Whirligig (`whirligig.vst3`)

Rotary speaker. The input is summed to mono and split at the **Crossover** (800 Hz) into a drum and a horn rotor; each has Slow and Fast rates, an **Accel** inertia, **Depth** (swell) and **Doppler** (pitch), heard by two microphones **Mic Angle** apart. Speed is Stop, Slow or Fast (CC 1 and CC 2). **Sync: Beat** turns the rates into beats per turn and phase-locks the rotors to the host BBT position (**Sync Phase** offsets the turn). Use it after Wheelhouse or a guitar.

### Chorale (`chorale.vst3`)

Stereo chorus. Each side is read through short swept delays, opposite on left and right (**Input** Stereo keeps the image; Mono sum is the Juno original). **Mode** I, I+II and II are the fixed Juno-style voicings; **Custom** has **Rate**, **Depth**, **Delay** and one to four **Voices**. **Tone**, **Width** and **Mix** apply to all; CC 1-4 drive Rate, Depth, Width and Mix. Use it on pads, keys, guitars and Wheelhouse.

### Silken (`silken.vst3`)

Vocal strip, in signal order: **Rumble Filter**, **Plosive Guard**, **Gate**, **Harshness tamer**, **De-esser** (Band or Wide, **Listen** to find the frequency, **Range** to limit it), **Leveller** (compressor with parallel Mix), **Mud**, **Warmth**, **Presence**, **Air**, **Drive**, **Sparkle** and **Output**. No latency, no MIDI. Put it first on a vocal channel; Gate and Leveller are off by default.

### Fresco (`fresco.vst3`)

Spectrogram painter. Load a PNG, PGM/PPM or BMP picture (**Load picture**) and it is painted into the audio: height is frequency (**Bottom**/**Top**, Log or Linear **Axis**), brightness is level (**Range**, **Contrast**, **Pixels**), and a playhead crosses the picture in **Length** seconds, free-running or following the host. **Source** Input imposes the picture on the input's phase; Tone uses a clean sinusoid bank. **Follow input level** makes silence in silent out. Latency 2048 samples. JPEG and video are not supported. Feed it white noise or a pad and open a spectrum analyser.

### Trio (`trio.vst3`)

Three-band dynamics with no latency, in the OTT manner; Drift CC 1-4 on a channel drive Amount, Time, Input and Upward limit. The signal is split at two adjustable crossovers
(250 Hz and 2.5 kHz by default) into bands that sum back flat, and each band compresses what is loud (**Down threshold** and
**ratio**) and lifts (or, with an Up ratio below 1, expands downward) what is quiet (**Up threshold** and **ratio**) with its own **Attack**, **Release** and **Gain**. **Amount**
blends the dry signal, **Time** scales every attack and release at once, and **Input** drives the bands without changing the dry
path. The panel plots the three bands with draggable crossover lines and a live bar for what each band is doing. The defaults are
gentle (4:1 down and 2.5:1 up give the heavy "OTT" sound): lower Amount, or set every ratio to 1 for a plain three-band split. Upward lift raises the noise floor, so
use it on sources that are not already noisy. See `plugins/trio/docs/design.md`.

### Infra (`infra.vst3`)

A stereo VCA driven by an LFO locked to the host beat, for tremolo, auto-pan and rhythmic gating. The LFO runs at a whole multiple of the beat rate (**Multiple**, Auto = nearest to 10 Hz), kept
within 1-20 Hz, with eight waveforms and a 0, 90, 180 or 270 degree **Phase** for each channel; **Range** sets how far the gain falls from 0 dB (the default 3 dB swings 0 to -3 dB). It
uses the transport position, so it stays on the beat; put it anywhere in an effects chain. See `plugins/infra/docs/design.md`.

### Spindown (`spindown.vst3`)

Tape stop and start. The tape slows to a standstill, pitch and time falling together, then spins back up and rejoins the live signal. **Stop Time** and **Start Time** (20 ms to 4 s) set the ramps and **Curve** their shape. Trigger it three ways: **Manual** (automate the Stop switch), **MIDI** (hold any note to stop it, release to start) or **Cycle** (stopped for the last **Length** beats of every 1, 2, 4 or 8 bars, locked to the host transport). CC 1-4 on the CC channel drive Stop Time, Start Time, Curve and Stop, so Drift can play it. Idle it is transparent with no latency. Put it on a drum bus or the master for the classic end-of-phrase stop; use Cycle for an automatic fill every few bars. See `plugins/spindown/docs/design.md`.

### Octet (`octet.vst3`)

Eight-band parametric equalizer with no MIDI and no latency. Each band is one of: 12 or 48 dB high-pass, low shelf, bell,
notch, high shelf, 12 or 48 dB low-pass, with frequency, gain and Q where they apply. **Mode** switches between Stereo,
Left/Right and Mid/Side; in the last two each band can act on both channels or on just one (left or mid, right or side),
which is how you widen or tighten a mix with an EQ. The panel plots every band's curve and the total, and the band nodes can
be dragged (across for frequency, up and down for gain) with the scroll wheel setting Q. A fresh instance changes nothing.
Put it before Glue for corrective cuts, or after for tone. See `plugins/octet/docs/design.md`.

### Tilt (`tilt.vst3`)

Linked stereo master-bus tone control: **Angle** leans a straight line of gain in dB against log frequency around **Pivot Freq**. The **Slope** selector sets the full-scale tilt to 6, 12 or 24 dB/oct (default 6), and the response is clamped to +-24 dB at the ends so extreme settings stay usable. Drag the plot across for Pivot Freq and up or down for Angle, or scroll over it for fine angle; the response curve and a live 64-band spectrum are drawn together. **Mode** chooses zero-latency minimum-phase IIR or linear-phase FFT with 4096 samples of reported latency, and switches between them with a short aligned crossfade. No MIDI, transport or plugin state; the fresh default is transparent. Put it at the end of a mix bus, before Glue if the change needs compressing. See `plugins/tilt/docs/design.md`.

### Gate (`gate.vst3`)

Linked stereo noise gate with no MIDI, transport, latency or state. Main L/R pass through one gain; **SC Source** selects whether the detector listens to the main pair or to inputs 3/4 (an unconnected external sidechain stays closed). The sidechain-only **SC HPF** removes rumble from the level decision. **Threshold** opens the gate, **Hysteresis** sets the lower close point, and **Hold** delays closing only once the level is below it; **Attack** and **Release** fade the shared gain over 0-100 ms and 10-2000 ms. **Range** is the maximum closed attenuation (60 dB by default), **Output** is a post-gate trim and **Bypass** crossfades over 5 ms. The panel shows the detector against the open and close points, a gate-state history strip and live reduction. See `plugins/gate/docs/design.md`.

### Glue (`glue.vst3`)

Stereo-linked bus compressor with no latency, an optional sidechain input (inputs 3-4) and Drift CC 1-4 on a channel for Threshold, Ratio, Makeup and Mix. **Threshold**, **Ratio**, **Knee** (soft) and **Range** set the
curve; **Attack** and **Release** (or **Auto**, which is quick after a transient and slow once the compression has been
sustained) set the timing; the **Sidechain HPF** (60 Hz by default) keeps the bass from pumping the mix; **Detector**
chooses Peak or RMS; **Makeup**, **Soft clip** and **Mix** (parallel compression) finish it. The louder channel sets the
reduction, so the stereo image holds still. The panel draws the transfer curve with a live dot and a scrolling
gain-reduction history. Put it on a drum bus or the mix, and follow it with Guardian when you need a hard ceiling:
it has no look-ahead. See `plugins/glue/docs/design.md`.

### Sam (`sam.vst3`)

Speech synthesiser: Software Automatic Mouth, the 1982 Commodore 64 voice, played two ways. In
**Keys** mode each MIDI note speaks the next word of the text, sung at the pitch of the key
(**Key = word** instead speaks the word the key selects); in **Transport** mode the host timeline
reads the text aloud, one word per step from a start bar, so it stays in time with the song through
tempo changes, relocations and loops. Type the text into the panel (`_` is a rest) as English or as
SAM phoneme codes. **Speed**, **Pitch**, **Mouth** and **Throat** are SAM's own voice controls, with
its six manual voices as presets. Use it as a robot lead from a keyboard or sequencer, or as a spoken
part that follows the arrangement. No audio input. SAM's source has no licence; see
`plugins/sam/third_party/sam/SAM-LICENSE.md`.

### Trajectory (`trajectory.vst3`)

Eight-voice polygon-bounce synthesiser: a point bounces inside a regular 3-12 sided
polygon and its x/y position, mixed by **X Level** and **Y Level**, is the waveform.
**Sides**, **Start Position**, **Launch Angle** and **Bounce Jitter** reshape the orbit from
stable to quasi-chaotic; a full ADSR shapes each voice. Edgy, buzzy, metallic leads, basses
and drones; triangles are brightest, high side counts mellower. Pitch follows the note
but a shape sets how far from concert pitch it lands (a square at 45 degrees is in tune).
The six oscillator controls answer CC 1-6 in order and CC 7 is Level, so Drift's four lanes
modulate Sides, Start Position, Launch Angle and Bounce Jitter without configuration.

### Fathom (`fathom.vst3`)

Four-voice drone synthesiser: a generator (five algorithms: Analog, Shaper, Sines, Table,
Cluster), a per-voice notch filter, then a delay network (Metallic or Diffuse) with a
frequency shifter in its feedback loop, so every repeat climbs or falls in pitch. Long
attack and release, **Hold** on the sustain pedal and **Glide** make it a drone instrument;
the four voices are panned apart for a wide chord. CC 1-4 are Warp, Span, Morph and Seed
(Drift's default lanes), so Drift animates the timbre unconfigured; CC 5 Fuse, 6 Field,
7 Level, 8 Notch, 9 Mix, 10 Time, 11 Form, 12 Feed, 13 Shift, 14 Basis.

### Qune (`qune.vst3`)

Pitch quantiser for a voice or any single-note audio: it tracks the pitch and moves it to the
nearest note of a chosen scale (24 scales, any root) or to MIDI notes. Put it on a vocal, bass
or lead track as an insert; to make a voice follow a melody or chord, set **Target** to MIDI
note or MIDI chord and route a MIDI track (an arpeggiator, Melgen, Cadence) to it. **Glide** off
gives the stepped, hard-tuned sound; a longer glide and a lower **Amount** nudges a performance.
**Quality** trades latency (Fast about 4 ms, Good 16-61 ms, Best about 43 ms) for smoothness
and formant control; the host is told the latency, so it compensates. One pitch at a time:
not for chords or full mixes. With **Harmony** on (use Quality Good), route a chord track to its
MIDI input and the voice sings those notes as well, up to eight, whenever it is singing;
**Lead Level** at minimum leaves only the harmony.

### Polyscribe (`polyscribe.vst3`)

Polyphonic audio-to-MIDI generator. Put it on a soloed vocal, bass, guitar or drum bus and route
its MIDI output to a synth on another track; audio output is silent unless **Audio Thru** is on.
**Input Type** matters most: **Melody** writes the strongest pitch, **Bass** the lowest, **Chords**
up to **Max Notes** simultaneous notes, and **Drums** writes GM kick 36, snare 38 and hat 42 from
three frequency bands (conventionally on channel 10). **Low Note** / **High Note** narrow the
search; **Sensitivity**, **Gate**, **Release**, **Velocity** and **Dynamics** shape the messages.
Detection needs a full analysis window (about 93 ms at 44.1 kHz) and audio is not delayed, so note
timing follows detection rather than the exact attack. No MIDI input or CC map; no plugin state;
transport is ignored.

### Splay (`splay.vst3`)

Stereo matrix and image shaper. Use the four **L/R to L/R** gains to route each input
into either output at 0-200 %; the defaults pass each input straight to its own
channel. **Rotation** turns the routed pair, **Pan Law** applies conditional
constant-power compensation, **Mid** and **Width** trim the mid/side components,
and **M/S Solo** isolates one of them. **Spectral Width** can split the image at
**Crossover** and apply separate **Low Width** and **High Width** factors; it is
off by default. **Image Delay** adds up to 20 ms of fractional delay to the right
channel only, for a Haas-style image shift; it is an audible effect, not reported
latency. **Invert R** flips that channel after the delay, **Output** sets the final
level and **Bypass** crossfades to the untouched input over 5 ms. On the selected
MIDI channel (default 1, Off disables it), **CC 1** moves Rotation, **CC 2** Width,
**CC 3** Mid and **CC 4** Image Delay until the panel or host moves that control
again; read-only mirrors show the effective values. **Correlation** and **Mono
Fit** are read-only meters of the final outputs. Stereo in and out, one MIDI
input, no transport and no plugin state; eighteen writable settings are ordinary
parameters and six are output-only.

### Prism (`prism.vst3`)

Banded spectral delay. The sound is split into 1-8 bands, spaced evenly in log frequency from
31 Hz to 16 kHz, and each band has its own left and right delay (up to 2 s) and feedback; the
delay glides from one band centre to the next, so there are no steps. Put it on a pad, drums
or a full mix as an insert: low bands short and high bands long gives a rising, smeared echo;
long low bands and short high bands the reverse. Each side can be **ms** or **RATE**: note divisions of the host tempo, chosen per band. **Solo** (S) auditions one band, **Low cut**
and **High cut** leave the extremes undelayed, **Link** makes right follow left. A free-running
**LFO** (0.05-10 Hz) has separate depths for delay and feedback, so it can sweep the echo times,
the tail length or both; both depths default to zero. **Resolution** is the FFT size (512-4096):
small is tight and transient, large is smoother. The latency equals the FFT size and is reported
to the host.

### Mouth (`mouth.vst3`)

Vowel filter. Drag the pad to morph between A, E, I, O and U and the sound takes on that vowel:
five formant filters, with Bass, Tenor, Alto and Soprano voices. Good on saw pads, bass lines,
drum loops and noise; raise **Drive** or **Air** for dull or low sources. **Shift** changes the
size of the "mouth", **Resonance** how pitched it rings, **Spread** widens it. Drift CC 1-4
(channel set by **CC Channel**) move the vowel, shift and resonance, so Drift can make a source
"talk". No latency.

### Magneto (`magneto.vst3`)

Physically informed combustion engine generator. A four-stroke cycle drives
per-cylinder digital waveguides feeding intake runners, extractors, a straight
pipe, a four-element muffler and a tailpipe. Cylinders, displacement,
compression, ignition width and **Growl** (uneven firing) set the machine;
lengths in metres and **Silencing** set the pipework; **Backfire** fires only on
overrun. A MIDI note sets engine speed, transposed down two octaves, so it can
be played from a keyboard, with velocity as engine load; note-off is ignored and
the engine holds that speed.
Controllers cover the rest — CC 1 throttle, 2 RPM, 3 silencing, 4 growl, 5 pipe,
6 turbulence, 7 output — and the first four match Drift's default lane CCs, so
Drift modulates it without configuration. Alternatively **Speed source** locks
the engine cycle to host tempo and drops to idle when the transport stops. A
**Listening position** — Cabin, Front, Rear or Exterior — mixes intake,
engine-block vibration and exhaust to stereo.


### Drum generators (`thumper.vst3`, `snatch.vst3`, `tops.vst3`, `clatter.vst3`)

Four synthesised percussion instruments that together cover the General MIDI drum map, so a GM drum track
(DrumGen, a MIDI clip, a pad controller) can drive all four from the same MIDI. Each defaults to **Note Map**
General MIDI and plays only its own notes; set Note Map to Selected to play one sound from any note.
**Thumper** (kick: 35 and 36), **Snatch** (snare: 37 side stick, 38 snare, 40 electric snare), **Tops** (hats
and cymbals: 42, 44, 46, 49, 51-57, 59, 81) and **Clatter** (toms, hand drums, bells, wood, shakers and
clap: 39, 41, 43, 45, 47, 48, 50, 58, 60-70, 73-77, 80, 82-87). Whistles (71, 72) and cuicas (78, 79) are not
covered. Velocity sets level in all four. In Selected mode Thumper plays at the note's pitch (except channel
10), which makes an 808-style bass line from a keyboard.

### Moka (`moka.vst3`)

Stereo modal hit-object synth with eight damped modes per voice, six instrument tables (xylophone, glockenspiel, woodblock, glass bowl, metal sheet, tube), selectable 1–12 voice polyphony defaulting to 4, and eleven factory presets including a Kalimba. Notes ramp in over the mallet contact time rather than stepping to full amplitude, so there is no click at note onset. Natural sound source for struck percussion and bell parts from DrumGen, Xoxolo, or authored MIDI.

### Gremlin (`gremlin.vst3`)

Chaotic glitch instrument with performance scenes, live and hidden parameters, macros, momentary controls, randomization actions, delay-oriented behaviors, controller feedback, and a master trim. GremlinDriver is its intended automation companion.

### GasPipe (`gaspipe.vst3`)

Physical modelling instrument with four coupled pipes per note. Each pipe has a Steam, Flue, Reed or Lip mouth and its own 24 controls, so it covers flutes, reeds, brass, bells, plucks and drones. Laid out for an Akai MIDImix with light feedback, and playable without a keyboard through Drone and Strike. Route its MIDI output only to the MIDImix, and keep Conductor CCs off its MIDImix channel.

### Nodal (`nodal.vst3`)

Physically modelled drum kit in one instrument: kick, snare, three toms, hat, crash, ride and a spare cymbal or gong. Follows the General MIDI drum notes, so DrumGen or any drum clip can drive it alone, in place of the four drum generators. Velocity changes tone as well as level, repeated hits build up, and nine kits include timpani, hand drums and gongs. Kits are loaded from the panel, not by a parameter. It has its own room, so add reverb sparingly.

### Tuney VST (`tuney_vst.vst3`)

Text-to-music instrument and MIDI generator derived from Tuney 0.3.39. Focused Unicode typing or stored text is mapped through configurable alphabets, scales, and microtonal tunings, then played with seeded free-time phrasing through a simple polyphonic synth and ordinary MIDI output.

### Plank (`plank.vst3`)

Eight-voice synthesizer derived from the Plinky touch synth, played from a Launchpad grid (one voice per column). A polyBLEP oscillator pair morphs into seventeen synthesised band-limited wavetables, feeding Plinky's resonant two-pole filter, two envelopes, tape delay, shimmer reverb and mid/side width. Each Launchpad grid column is one string and each row a scale degree, so the eight-voice polyphony is held rather than allocated.

### Pratt (`pratt.vst3`)

Number-theoretic synthesizer and filter built from Pratt polynomials. **Synth** mode
plays eleven General MIDI voice families (piano, electric piano, organ, pluck, bass,
strings, brass, reed, flute, pad, timpani) whose spectra come from the stable
all-pole filter `H_n` at `n = (note + 1) x base`; sustain pedal, volume, expression,
pan, pitch bend and channel-10 drums are handled. **Filter** mode runs audio through
the Pratt filter, with two cascading **Index** controls (`n = A x B`), **Cutoff** and
**Filter Mix**; **Synth + Filter** does both. It has an audio input, so route a track
into it for Filter mode; in Synth mode the input is ignored.

## Audio effects

### T-Mix (`t_mix.vst3`)

Eight-input mono-to-stereo mixer with level, pan, mute, solo, meters, and a
master fader. Its producer layer accepts Mixgen CC 20-27 as click-smoothed
transient gain multipliers while preserving manual faders as the saved balance.

### P-Mix (`p_mix.vst3`)

Transport-aware probabilistic stereo gate/mix processor. It creates evolving channel switching and rhythmic dropouts, useful for motion in loops, percussion, or textures. The **Oppose** slider uses a sidechain signal on inputs 3–4: when those inputs are loud, P-Mix tends to go quieter, and vice versa.

### E-Mix (`e_mix.vst3`)

Transport-aware Euclidean stereo gate. It applies deterministic Euclidean block rhythms to audio, creating repeatable rhythmic stereo patterns.

### Bassops (`bassops.vst3`)

Four-input sidechain ducker with mid/side EQ. Inputs 3-4 are an aux sidechain bus carrying a control signal (typically a dry kick-drum send) that drives an envelope follower; the inverted envelope ducks the main stereo signal on inputs 1-2. After ducking, the signal is summed to mono; a waveshaper's added harmonics, high-passed at the cutoff (linear-phase FIR), form the side, so bass stays clean mono and highs gain width. **Bass 90** (Off/Left/Right, default off and idle) shifts the bass below the cutoff 90 degrees between the channels for low-end width. Setting **Attack and Release both to 0** turns the ducker into a ring mod: the main signal is multiplied by the signed sidechain, blended by Duck Depth. Introduces 64-sample FIR latency reported to the host. Use after bass and kick tracks to tighten low-end separation.

### Guardian (`guardian.vst3`)

Output safety processor intended for the end of autonomous signal chains. Its
default-on input interpolater passes non-clipped samples untouched and rebuilds
a run of samples above the ceiling as a ramp between the clean samples entering
and exiting the run. Input gain (±24 dB) can be trimmed automatically to hold a
target reduction; look-ahead limiting with attack, optional program-dependent
release and a 4x inter-sample peak guard catches what remains. A clipper shape
parameter sweeps from no saturation through gentle tanh coloring to a near-hard
clip, with the transfer curve displayed in real time. DC removal, bypass and a
live protection-density meter complete the panel. Reported latency includes the
fixed 5 ms interpolation window. No MIDI; place last.

### Rift (`rift.vst3`)

Transport-locked live/sample buffer disruptor with WAV loading, chop/stutter repeats, reverse, skip, smear, and pitch-slip actions. Best for fills, transitions, breakdown edits, and controlled glitching.

### Orchid (`orchid.vst3`)

Transport-aware voiced freeze/hold effect. It uses autocorrelation capture and grid-synchronized loop holds to turn incoming notes or textures into sustained rhythmic freezes.

### Ambo (`ambo.vst3`)

Stereo ambient processor with four rearrangeable module chains. Its Time, Spectral, Tape, Shimmer, Delay, Drive, Feedback, Mix, and Output controls cover granular smear, frozen-band motion, tape color, bright diffusion, ping-pong echoes, saturation, and dense regenerative ambience.

### PaunchLad (`paunchlad.vst3`)

Launchpad dub performance effect/instrument. Pads trigger echo throws, spring splashes, sirens, alarms, synthetic snare/crash/sub hits, lasers, thunder, rewind, bubbles, risers, horn effects, dropouts, chops, and freezes, with LED feedback and audio pass-through processing.

### HelterSkelter (`helterskelter.vst3`)

Automatic wah pedal. A resonant lowpass (Q 0.5–12) whose cutoff follows the
input envelope like a touch-wah and/or a BBT-synced ADSR cycle (1, 2, 4 or 8
beats, Gate Beats high, Invert for low-then-high); Blend takes whichever opens
further. Sensitivity, Depth, Resonance and Mix read Drift CC 1-4 by default.

### Spliff (`spliff.vst3`)

Adaptive transient processor. **Cut** and **Boost** use a 3-band Spiff-style
detector to find transient energy and apply dynamic gain only there; Cut tames
clicks, mouth noise and harsh sticks (last in the chain), Boost lifts drums and
piano attacks (early, before compression). Depth, Sensitivity, Decay and Mix
read Drift CC 1-4 by default; Sharpness, Decay LF/HF tilt, band splits, Trim,
Delta monitoring and Bypass complete that workflow. A third **Designer** mode
uses a threshold-free ratio of fast and slow envelopes for level-independent
Attack (±15 dB) and Sustain (±24 dB); both default to 0 dB. Mix, Trim, Delta
and Bypass apply in every mode, and the shared mono detector never shifts the
stereo image.

### Treatment (`treatment.vst3`)

Physically modelled acoustic treatment panel. A facing sheet of surface mass in
front of a porous fill with an air gap to the wall, which is a mass-air-mass
resonator: the resonance and the absorption come from `w0 = c*sqrt(rho0/(m*D))`
and the impedance match at `r = rho0*c`, so the panel absorbs least when the
fill is too open or too dense. Cavity and Air Gap are in mm, Facing Mass in
kg/m2 and Flow Resist in Rayl/m; Amount scales the absorption itself, so 0 % is
transparent rather than a mix. Read-only readouts report the derived resonance,
Q, peak absorption and diffusion corner. A seeded Randomise builds a new panel
while preserving Amount and Bypass, and CC 1-5 read Amount, Cavity, Air Gap,
Facing Mass and Flow Resist by default (they drive panel 1). Up to four panels run in
series; a Ring mode boosts where Absorb cuts, and a Sweep LFO flexes each panel's
facing mass (+/-1 octave), with stereo offset and optional lock to host tempo and
song position. Good as a moving notch comb (Absorb) or a pitched phaser (Ring).

### Box (`box.vst3`)

Physical model of a wooden instrument structure, not its strings. A rectangular
plate bank is derived from Body, Size, Thickness, Stiffness and Density using
`f_mn = (pi/2) sqrt(D/(rho h)) (m^2/a^2 + n^2/b^2)`; Damping sets each mode's T60
and Q. Guitar and Cabinet add a Helmholtz soundhole, an air volume and two cavity
modes; Piano and Free Plate remove the air path. Excitation and Pickup XY pads
weight each mode at the drive and read points, so moving either pad changes the
timbre. Drive soft-clips the excitation, and Wood Nonlinearity stiffens the panel
with level. Deliberately extreme ranges (0.05-4x size, 0.5-40 GPa stiffness,
36 dB drive) cover both naturalisation and special effects. CC 1-4 drive Body
Size, Damping, Soundhole and Drive on the selected CC channel. Read-only readouts
show randomise count, body mode, air mode, decay and mode Q; the panel plots the
relative modal response. Physical dimensions glide before each fresh filter
design, so Size sweeps stay stable. No extra host state.

## Practical combinations

- Techno rhythm: Xoxolo or DrumGen -> DrumKit -> E-Mix/P-Mix -> Rift for fills.
- Acid bass: BassGen or Ground -> Basilico, using Acid model, glide, wobble, and Squelch.
- Anthem harmony: authored chords or Cadence -> Canticle; duplicate into ArpGen -> Canticle/Floozy for motion.
- Glitch lead: GremlinDriver -> Gremlin, optionally followed by Rift or Ambo.
- Breakdown atmosphere: Canticle/Floozy -> Orchid -> Ambo.
- Live dub transitions: a drum or full-mix bus -> PaunchLad.
- Wooden colouration: a bare synth, pluck or drum bus -> Box; set Body to Guitar
  or Piano and keep Mix low for naturalisation, then raise Drive and Soundhole
  for a resonant special effect. Drift -> Box drives size, damping, hole and drive.
- Vehicle and machine texture: Magneto -> Lightverb or Ambo for exterior space,
  automating RPM and Throttle together; Guardian at the end of the chain.
- Number-theoretic colour: any synth or loop -> Pratt in Filter mode; try Index A 3 or 5
  with Index B 1 for a gentle slope, then raise B to cascade more poles. Or play it
  directly from a keyboard or generator with Voice set to GM Program.
- Hands-off texture: Drift -> Beards (CC 1-4 are Position, Size, Density, Dry/Wet) on a
  pad or drum loop; Conductor on its own channel thins and thickens it by section.
- Hands-off engine modulation: Drift -> Magneto. Drift's four lanes default to
  CC 1-4, which Magneto reads as Throttle, RPM, Silencing and Growl.
- Hands-off oscillator morphing: Drift -> Trajectory. Drift's lanes default to CC 1-4,
  which Trajectory reads as Sides, Start Position, Launch Angle and Bounce Jitter; point a
  lane at CC 5 or 6 to move X Level or Y Level.
- Hands-off drone timbre: Drift -> Fathom. Drift's lanes default to CC 1-4, which Fathom
  reads as Warp, Span, Morph and Seed; hold a chord with the sustain pedal and let it move.
- Living drums: dry drum bus -> Ghost, Ghost MIDI -> DrumKit for the ghost
  layer; Drift -> Ghost modulates Sensitivity, Density, Velocity and Drag.
- De-click and lift: Spliff in Cut after vocals, in Boost before drums
  compression; audition with Delta, compare with Bypass.
- Wah duties: HelterSkelter in Envelope after funk guitar, in BBT Blend on
  pads; Drift -> HelterSkelter plays Sensitivity, Depth, Resonance and Mix.
- Bus that sounds like the wrong room: Treatment on the mix or drum bus. Sweep
  Air Gap to move the resonance down, then find the Flow Resist sweet spot by
  ear; Drift -> Treatment drives the geometry on CC 1-5.
- Automatic arrangement: route instruments into T-Mix, then route Mixgen MIDI
  to T-Mix and tune Density, Depth, Variation, and Lane Spread.
- Full producer bus: set Mixgen to Full bus and route one MIDI send to a chain
  of T-Mix, Loopdelay, and Lightverb. Match their Control channel and optionally
  require CC 19 ownership. See [Producer Control Bus v1](producer-control-bus.md).
- Conductor-led arrangement: place Conductor on a control track and route its
  MIDI output to both BassGen and DrumGen. Set **Conductor Ch** on each generator
  to match Conductor's output channel (default 16). Conductor then reshapes
  density, variation, and pattern resets on every section boundary automatically.
  See [MIDI Mapping](midi-mapping.md).

## Host notes

Generators and MIDI effects must precede their receiving instrument in the track FX chain or route MIDI to another instrument track. Mixgen normally belongs on a control track whose MIDI send targets the T-Mix track. Transport-aware plugins need valid host tempo/play-state information. Launchpad-focused plugins remain usable without hardware where their UI exposes equivalent controls, but their intended performance feedback depends on Launchpad MIDI I/O. High Ambo feedback, stacked delay/shimmer, Rift repeats, and Gremlin randomization can become dense quickly, so conservative output trims are advisable.
