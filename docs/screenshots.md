# plugin screenshots

Plugin screenshots for GitHub Pages are generated from the real DPF UI code,
not from mockups.

## Script

Use:

```bash
scripts/capture-plugin-screenshots.sh
```

By default this:

- configures `build/screenshots` with `DOWNSPOUT_BUILD_SCREENSHOT_APPS=ON`;
- builds DPF standalone UI targets for all plugins;
- starts a temporary `jackd -d dummy` server when no JACK server is already
  running, so screenshots do not require an audio device;
- launches each UI under Xvfb when no `DISPLAY` is already available;
- captures each window with ImageMagick;
- writes PNGs to `docs/pages/assets/plugins/`.
- exports `DOWNSPOUT_SCREENSHOT_DEMO=1`. A standalone has no audio, so a panel that
  only means something with signal (currently `sinevox`, whose plot is the tracked
  formants) reads this and shows sample data. Hosts never set it.

To capture only selected plugins:

```bash
scripts/capture-plugin-screenshots.sh bassgen drumgen drumkit
```

To reuse an existing screenshot build:

```bash
scripts/capture-plugin-screenshots.sh --skip-build
```

The reused build must have been configured with
`DOWNSPOUT_BUILD_SCREENSHOT_APPS=ON`, because screenshot builds enable DPF's
standalone UI target.

## Linux dependencies

The script expects:

- CMake
- Xvfb when running headless
- JACK tools, usually `jackd2`
- either `xdotool` or the `xwininfo`/`xprop` tools from `x11-utils`
- ImageMagick `import`

On Debian/Ubuntu:

```bash
sudo apt install jackd2 xvfb xdotool x11-utils imagemagick
```

## Outputs

Current output filenames:

- `bassgen.png`
- `p-mix.png`
- `e-mix.png`
- `m-mix.png`
- `t-mix.png`
- `mixgen.png`
- `loopdelay.png`
- `lightverb.png`
- `melgen.png`
- `rift.png`
- `orchid.png`
- `drumgen.png`
- `drumkit.png`
- `xoxolo.png`
- `cadence.png`
- `arpgen.png`
- `counterpointer.png`
- `sidecar.png`
- `gremlin.png`
- `gremlin-driver.png`
- `ground.png`
- `ambo.png`
- `floozy.png`
- `fontana.png`
- `basilico.png`
- `canticle.png`
- `magneto.png`
- `beards.png`
- `trajectory.png`
- `bore.png`
- `box.png`
- `fathom.png`
- `qune.png`
- `polyscribe.png`
- `splay.png`
- `gate.png`
- `tilt.png`
- `prism.png`
- `mouth.png`
- `grist.png`
- `sam.png`
- `ladder.png`
- `glue.png`
- `octet.png`
- `trio.png`
- `infra.png`
- `spindown.png`
- `wheelhouse.png`
- `whirligig.png`
- `chorale.png`
- `silken.png`
- `fresco.png`
- `strata.png`
- `quartet.png`
- `monochord.png`
- `nam.png`
- `thumper.png`
- `snatch.png`
- `tops.png`
- `clatter.png`
- `gaspipe.png`
- `nodal.png`
- `spense.png`
- `heavyverb.png`
- `interleaver.png`
- `primefold.png`
- `quefrency.png`
- `keyframe.png`
- `moka.png`
- `luma.png`
- `paunchlad.png`
- `lifeform.png`
- `plank.png`
- `padseq.png`
- `energise.png`
- `genie.png`
- `dapple.png`
- `pratt.png`
- `retune.png`
- `sprout.png`
- `markov.png`
- `melevolve.png`
- `syrinx.png`
- `tuney-vst.png`
- `voxmod.png`
- `sinevox.png`
- `sieve.png`
- `zmorph.png`

This list is out of date in places: it predates several plugins, and
`docs/pages/_products/*.md` is the authoritative record of which catalog
entries carry a screenshot. Add new capture targets to
`scripts/capture-plugin-screenshots.sh` and the product page's `screenshot:`
front matter together, not just here.

The output path can be overridden:

```bash
DOWNSPOUT_SCREENSHOT_OUTPUT_DIR=docs/site/assets/plugins scripts/capture-plugin-screenshots.sh
```

## Pages site

The GitHub Pages source lives under `docs/pages/`. Plugin pages are Markdown
files in `docs/pages/_products/`, and each page references one of the generated
screenshots in `docs/pages/assets/plugins/`.

## Visual acceptance

The refreshed `melevolve.png` and `conductor.png` captures were accepted and
copied into `docs/pages/assets/plugins/` at the dimensions declared in each
plugin's `DistrhoPluginInfo.h`:

- `conductor` — 960x820, 16-block editor in two rows of eight.
- `melevolve` — 920x700, two-tab Melogen-style panel with a Favourite row.
- `padseq` — 980x720, catalog capture predates the LED Feedback default change.
- `fontana` — 1280x800, browser scroll gutter and lazy preview.
- `bassgen` and `drumgen` — accepted captures copied into the catalog.

`dapple.png` (1000x920, the default patch in preview) was captured 2026-12-25 and inspected at full resolution.

`genie.png` (1080x800, starters view) was captured 2026-12-01 and inspected at
full resolution; the breeding view (parent plus four variant cards with the genes
that moved) was also driven on Xvfb. Human visual acceptance is pending.

If `jackdbus` is already running, the script's own `jackd -d dummy` can fail to
start and every capture times out with "jack server is not running". Start a
named dummy server and point the script at it:
`jackd -n shots -r -d dummy -r 48000 -p 256 &` then
`JACK_DEFAULT_SERVER=shots DOWNSPOUT_SCREENSHOT_START_JACK=0 scripts/capture-plugin-screenshots.sh ...`.

Energise's BBT/output-switch revision changed the panel to 1120x840, and the
timbre batch added three sliders plus a taller REBUILT VOICES panel and a lower
WORKFLOW panel. That capture was accepted, but the subsequent slider input fix
made the timbre sliders hit-testable, added drag support and gave the edit-strip
Velocity slider a real track instead of a zero-width one. The catalog
`energise.png` therefore predates that fix; a fresh 1120x840 capture is at
`/tmp/opencode/energise-slider-shots/energise.png`, with human visual acceptance
pending. An Xvfb click/drag probe confirmed the expected pixels move.

PadSeq's LED Feedback default changed to On, gained an **LED Out** selector and
then defaulted that selector to `SysEx` after its catalog capture, so the catalog
`padseq.png` is stale. A fresh 980x720 capture is
`/tmp/opencode/padseq-ui-check/before.png`; pixel sampling confirmed `SysEx` is
selected, clicks move the selection to `N+CC`, `Off` and back, and the top Clear
button blacks out a clicked cell. Image inspection was unavailable, so the file
was not copied into the catalog and visual acceptance remains pending.

The Spliff panel was then changed again to make the analyser visible and to
remove the overlapping parameter-box footer. A fresh 720x680 capture is in
`/tmp/opencode/spliff-shots/spliff.png`; its analyser bars and slider rows were
pixel-checked, but this agent cannot view PNG pixels, so catalog acceptance is
pending. The catalog `spliff.png` is still the previous accepted capture.

MelGen v0.2 moved to the Magneto look (1000x780): a Melody piano roll with
a playhead and four action buttons, then Key-and-loop, Shape and
Phrases-and-input panels. The capture was inspected at full resolution and
copied into the catalog. v0.3 adds Harmony and Progression to the Phrases
panel (window 1000x800), and chord names along the roll when Harmony is on.

DrumGen v0.2 moved to the Magneto look (1000x880): a Pattern grid of all
eleven lanes with a playhead and four action buttons, then Groove, Mix and
Conductor-and-Automaton panels. The capture was inspected at full resolution
and copied into the catalog; the notes below describe the earlier panel.

DrumGen's Mix panel was renamed to **Pattern Mix** and gained a `UPDATED`/`LIVE`
pill plus a `Gen N` indicator. The left selectors were spread over the full
panel height and the Templates section now renders an empty state, removing the
blank bands reported in the first capture. A fresh 1024x940 capture is in
`/tmp/opencode/drumgen-shots-v4/drumgen.png`; its dimensions, pill pixels and
row-density distribution were checked, with both panels ending ~80 px above the
window bottom after a reported lower-edge crop. This agent cannot view PNG
pixels, so catalog acceptance is pending. The catalog `drumgen.png` is still the
previous accepted capture.
