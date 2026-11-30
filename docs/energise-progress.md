# Energise progress

Exploratory first pass, built from `docs/drumloop-energise-overview.md` and
`docs/energise-plan.md`. This file is a phase-level checklist: tick items only
when a whole phase passes its exit criteria.

## Decisions on the open choices

- **Capture source:** arm 1–4 whole bars (default 2) from the next host bar line
  and record stereo inputs 1/2. No WAV import in this pass (would need a portable
  reader); a built-in synthetic Demo break provides a no-input path for review.
- **Tempo:** hard-locked to the host BPM/phase from the bar-line capture start;
  the independent FFT/tempo fit is no longer used by the processor.
- **Maximum capture length:** hard 8 s limit, enforced in the core and tests;
  slow tempos reduce the effective bar count.
- **Classifier baseline:** portable rule/feature classifier only.
- **ML runtime:** none. Classifier and voice interfaces stay swappable; no
  vendored model or training data.
- **MIDI output:** GM-drum note-on/note-off pairs on channel 10 only, toggled by
  MIDI Out, refreshed after edits, and repeated with the shared audio loop (host
  BBT when locked, free-running otherwise). No real-time playable event mode.
- **Audio output:** Off (default), Pass (monitor inputs) or Render (loop the
  captured/rendered buffer); A/B swaps the Render buffer. BBT Loop locks audio and
  MIDI loop phase to host bars.
- **Project state:** the versioned state blob also mirrors the 30 persistent
  control values, so a host that restores custom state but not ordinary parameters
  still reopens the same settings. Request counters are actions and are excluded;
  an empty/idle project is a valid save. A malformed blob is ignored rather than
  clearing a good patch.
- **Downbeat handling:** the capture/loop origin is a host bar line (never a
  whole bar late), onsets at sample 0 are detectable, hits quantised onto the loop
  boundary wrap to frame 0, and voice tails beyond the loop length fold back into
  the next pass. Re-anchoring happens on transport start and timeline wrap.
- **Timbre controls:** click tone, body tune and snap/body balance are wired as
  neutral-default parameters. The first batch changes only the transient noise
  filter, tuned partial frequencies and the snap/body gain split; residual tone,
  texture length, stereo width and per-event tone remain a future shortlist.
- **Live voice edits:** once a Render buffer exists, voice/level/mute changes mark
  it dirty and the wrapper rebuilds it once per host block, so a drag is heard
  without pressing Render again. Audio Out must be Render to monitor it; the
  first Render is still explicit.

## Implementation checklist

- [x] Phase 1 — data model, parameters, processor state machine, fixtures and core tests
- [x] Phase 2 — onset detection, tempo/grid fit and reviewable event list
- [x] Phase 3 — rule classifier, quantisation and MIDI export
- [x] Phase 4 — transient/body/residual renderer, deterministic and stable
- [ ] Phase 5 — versioned state, DPF wrapper, waveform/event UI and screenshot review
- [ ] Phase 6 — release wiring, docs/catalog and full validation

Phase 5 code and state are built and tested. The state round-trip now covers
control values, idle projects and restore order; the first-beat path is covered
by onset-at-zero, boundary-wrap and tail-fold tests. The three new timbre sliders
have deterministic effect tests and persistence assertions. The UI remains
1120x840; the rebuilt-voices panel is taller and the workflow panel moved for the
new sliders. A follow-up fix made those sliders hit-testable, added drag support
and gave the edit-strip Velocity slider a real track; an Xvfb click/drag probe
moved the expected pixels. The catalog `energise.png` predates that fix, and a
fresh capture at `/tmp/opencode/energise-slider-shots/energise.png` awaits visual
acceptance. Phase 6 wiring and docs are in place,
leaving host transport/listening and save/reopen validation (now including
settings persistence, the new timbre controls and the downbeat on every repeat)
before either phase is ticked.
