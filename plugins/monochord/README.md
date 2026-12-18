# Monochord

Eight-voice waveguide string: plucked, bowed or hammered. A redesign inspired by the Tension device in
`~/github/oxide-studio` (`oxide-dsp`, MIT/Apache-2.0), not a port: see `docs/design.md`.

Each voice is a delay line closed into a loop with a one-pole damping low-pass, a first-order all-pass for the fractional delay and a
cascade of four all-passes for stiffness. The loop is **tuned from its own phase delay**: the all-pass fraction is chosen so that the
whole loop has exactly one period of delay at the note, whatever the damping and stiffness, so every note is in tune. A pickup comb, two body
resonances and a damper on note-off complete it. The panel plots the string's initial shape with the pluck and pickup positions, and the
harmonics that follow, computed from the same shape and comb.

An **Amp** row adds **Drive** (tanh soft clipping of the strings together) and electric-guitar **Feedback**: the driven pickup signal reaches
every held string again after **Feedback delay** (the amp's distance, about 2.9 ms a metre) and through the amp's roll-off. The harmonic that
comes back in phase swells in as the pluck dies, and the rest, often the fundamental too, are pushed down, so the delay picks the feedback note:
moving it makes a held note jump from harmonic to harmonic, and a note can creep up to a higher one after a few seconds. At 0 ms the note itself is
held. A MIDI CC can set each of the three: CC 1, 2 and 3 by default, the CCs Drift's first three lanes send. A CC value holds until its control
moves, or until CC 121.

Instrument: MIDI in (notes with velocity, per-channel pitch bend over Bend range, sustain pedal CC 64, CC 120 and 123, CC 121, and the Drive and Feedback CCs on
any channel), mono voices to a stereo output (both channels equal), no audio input and no transport use. All 20 controls are ordinary automatable parameters, and
three read-only outputs report the Drive, Feedback and Feedback delay in use; there is no plugin state.

| Control | Range | Default | Notes |
|---|---|---|---|
| Exciter | Pluck / Bow / Hammer | Pluck | |
| Position | 0.05-0.5 | 0.2 | Where along the string it is plucked, struck or bowed |
| Hardness | 0-1 | 0.6 | A soft pluck or wide hammer at 0; no effect on the bow |
| Bow pressure | 0-1 | 0.5 | Bow only |
| Decay | 0.1-20 s (log) | 3 s | Time for the fundamental to fall 60 dB (with Damping 0; damping removes more on high notes) |
| Damping | 0-1 | 0.3 | How much faster the high partials die |
| Stiffness | 0-1 | 0.5 | Sharpens the upper partials: on a low note, partial 6 is +3 cents at 0.5, +20 at 0.7, +62 at 0.9 |
| Body size / level | 0.5-2 (log) / 0-1 | 1 / 0.3 | Two resonances at 120 and 280 Hz times the size |
| Pickup | 0-0.5 | 0 (off) | Comb along the string: a pickup at 1/n removes every n-th harmonic |
| Release | 5-2000 ms (log) | 250 ms | The damper after note-off |
| Master, Velocity, Bend range | | 0.6, 0.7, 2 st | |
| Drive | 0-1 | 0 (clean) | Up to 36 dB into tanh, after the body and a DC blocker; faded in over the first fifth, so 0 is exactly clean |
| Feedback | 0-1 | 0 (off) | The driven pickup signal (without the body) into each held string, ahead of its loop filters; it settles near a fresh pluck's level. Exponential: about a second's bloom at 0.5 with some drive, at once near 1 |
| Feedback delay | 0-20 ms | 4 ms (1.4 m) | The trip from the amp; picks the harmonic that sings. 0 = the note itself |
| Drive CC / Feedback CC / Feedback delay CC | 0-127 | 1 / 2 / 3 | The CC that sets each (0 = none); the delay CC spans 0-20 ms |

A plucked note with Damping 0 falls 60 dB in the Decay time (within 12 %). The bow oscillates at every pressure and velocity, and its level
follows the velocity. With no feedback delay, Feedback 1 holds a 0.3 s string at every note from 40 to 88, clean or driven, in tune within 7 cents and no louder than a pluck; a held
chord settles at about one string's level. With a delay, the winning harmonic is always one that returns less than a quarter cycle out of phase (18 of 18 cases), usually the one pushed
hardest (16 of 18). CPU (48 kHz, -O2): about 2.2 % of a core for eight notes, and 2.4 % with full Drive and Feedback (an earlier figure of 6 % was taken on a busy machine).
