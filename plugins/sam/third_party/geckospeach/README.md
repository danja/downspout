# Geckospeach

Geckospeach is a speech synthesiser by **Dan Brickley** ([danbri.org](https://danbri.org)): a physical model of the
vocal tract (a waveguide tube with a nose, soft walls and a model of the vocal folds), driven by small neural networks
trained on recordings of one speaker, with a pronouncing dictionary and rules for reading English.

Source: <https://github.com/danbri/glitchcan-minigam>, directory `geckopeach/`, commit
`29baa142a6ddbcc29919cee6db4dfb3ebe45929c` (2026-12-24).

| File | What it is |
|---|---|
| `geckospeach-core.js` | The sound: the tube, the vocal folds, the noise sources and the filters |
| `geckospeach.js` | From text to a score: words, timing and melody, the mouth plan, the network |
| `data/man3.json`, `data/man3.bin` | The voice: its tube, filters, networks and timing data |
| `data/words.txt` | The pronouncing dictionary |

## Licence

The source repository has no licence file. Downspout's maintainer confirmed that its use here is fine, and that it is
credited to Dan Brickley (danbri.org) wherever Sam's Gecko voice is described. On 2 January 2027 the maintainer also reported
that Dan Brickley is fine with its use in [Valis](https://github.com/danja/valis), for guide vocals. These files are unchanged copies: the
plugin does not run the JavaScript.

## How it is used

`plugins/sam/src/gecko_*.cpp` (but for `gecko_voices.cpp` and `gecko_sing.cpp`, which are Downspout's own) is a C++ port of both JavaScript files, and the three data files are built into the
plugin (`plugins/sam/cmake/EmbedFile.cmake`). The JavaScript is the reference for the port:
`plugins/sam/tools/gecko-reference.mjs` runs it on a text under Node, and `plugins/sam/tools/gecko-golden.py` writes
the expected values that `plugins/sam/tests/gecko_tests.cpp` checks the port against. See `plugins/sam/docs/gecko.md`.
