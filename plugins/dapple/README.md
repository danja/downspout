# Dapple

An eight-voice synthesiser whose waveforms are reaction-diffusion patterns. One cycle of the sound is a ring of cells; stripes grow on it as Turing described for animal
coats, and an oscillator reads round it at the pitch of the note.

- Bundle: `dapple.vst3`. MIDI in, stereo out (mono, both channels equal). No plugin state: every setting is a host parameter.
- [How it works, with figures](../../docs/pages/_products/dapple.md), also the reference for the controls and presets.
- [Design notes](docs/design.md): the equation, the solver, measurements and decisions.
- Prototype: `scripts/turing-wave-prototype.py`.

## Build and test

```sh
cmake -S . -B build
cmake --build build --target dapple-vst3 downspout_dapple_core_tests
ctest --test-dir build -R dapple
```

The test program takes `k n` to run every n-th test from the k-th, for spreading a sanitised run over several processes.

After changing the equation, change the prototype too and run `tools/dapple-golden.py` (needs numpy), which rewrites `tests/dapple_golden.hpp`.
`tools/dapple-figures.py` (numpy and matplotlib) redraws the figures of the web page.
