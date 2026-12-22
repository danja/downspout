Can you assess the viability of creating DSP that would physically model a bell in reverse. The desired effect would be a long attack with an abrupt hit at the end

**Verdict:** It's viable if you build it as a modal bell model driven in a time-reversed way. A literal physical model run backwards isn't viable. The result is a "reverse-bell" synth, and it's a modest project.

## Why true reversal fails

A struck bell is a dissipative system, so its time-reversed behavior would need negative damping. The partials would have to grow exponentially, and the system would have to be driven by energy that arrives in exactly the right phase. Running a finite-difference or waveguide model with the sign of the loss flipped is unstable. It also needs a precisely tuned excitation, which is an inverse problem and isn't practical in real time.

## What does work

A bell's decay is well described as a sum of exponentially decaying modes. Karjalainen, Välimäki and Esquef model it as an excitation convolved with a modal resonator system, where each eigenmode is a complex-conjugate pole pair [](https://www.dafx.de/papers/DAFX02_Karjalainen_Valimaki_Esquef_bell-like_sounds.pdf). That structure is easy to invert, because each mode is just a decaying sinusoid with a known frequency, damping and amplitude.[1]

**Approach A: additive or modal synthesis with reversed envelopes (best)**
- Use a bank of N damped sinusoids, typically 20–100 modes. Take their frequencies, T60 times and amplitudes from analysis of a real bell, or from a physical model such as FEM-computed modes [](https://www.nature.com/articles/s40494-021-00620-2.pdf).[2]
- Replace each mode's decaying envelope \( e^{-t/\tau_k} \) with a rising one \( e^{-(T-t)/\tau_k} \), so every mode peaks at the hit time T. The mode phases should all align at T, as they would in a real strike.
- Keep each mode's own \( \tau_k \). High partials have short decay times, so they only bloom near the end. The low hum comes first and the glassy upper partials arrive late. That is the character of a reversed bell [](https://reverseaudioapp.com/blog/reversed-bell-and-chime-effect).[3]
- At T, add a short strike transient, such as a clapper click or noise burst. A reversed real bell would end on a backwards-sounding hit, so you can choose whether to end on a forward-sounding click and cut the swell abruptly.
- Because you know T in advance, this is a non-real-time or look-ahead design. Pre-trigger the swell, or use a "hit time" parameter. For live playing, the note-on starts the swell and the hit lands after a set delay.

**Approach B: record and reverse a bell model's output**
- Render a physical bell offline with Faust's `pm.englishBell` or a modal filterbank and reverse the buffer [](https://faust.grame.fr/community/powered-by-faust/).[4]
- This is trivial, but the length is fixed and there is no per-hit control. It's fine for a sample-based "reverse" patch.

**Approach C: a modal bank with time-varying gain**
- Run the normal resonator bank, which is stable and efficient, with a gain envelope that rises to T. Feed it a long, shaped excitation. This is cheap, but it doesn't give true reversal of the phases.

## Practical issues

- **Latency:** The hit lands at a time you set, so triggering should be scheduled. Tempo-synced or "time-to-hit" parameters work well in a DAW.
- **Pre-echo and transient shape:** A reversed strike has a soft onset and a hard stop. You will probably want a few milliseconds of fade or a forward-sounding click so the end doesn't just cut off.
- **Phase alignment:** The mode phases at T decide how sharp the hit sounds. Aligned phases give a crisp impact. Randomized phases give a smeared swell.
- **Inharmonicity:** Don't use harmonic partials. Bells need inharmonic ratios, and the hum, prime, tierce and nominal modes define the timbre.
- **Cost:** 50–100 oscillators is trivial on a modern CPU, so polyphony isn't a concern.

## Suggested stack

Prototype in Faust, using its modal-model tools, or in Csound or SuperCollider with additive banks. Move to a JUCE plugin if you want a VST or AU. Sound On Sound's bell-synthesis article discusses additive synthesis for bells and dual-stage decay envelopes, which suits the strike-plus-ring structure [](https://www.soundonsound.com/techniques/synthesizing-bells).[5]

The main risk is perceptual rather than technical. A model that is reversed but physically plausible can still sound like a plain reversed sample, so the value of the project lies in controlling the modes, damping and hit time independently.

Citations:
[1] Efficient Modeling and Synthesis of Bell-like Sounds https://www.dafx.de/papers/DAFX02_Karjalainen_Valimaki_Esquef_bell-like_sounds.pdf
[2] Physical modelling techniques for the dynamical characterization and sound synthesis of historical bells https://www.nature.com/articles/s40494-021-00620-2.pdf
[3] Reversed Bell Sound: Turn a Chime Into a Shimmering Swell https://reverseaudioapp.com/blog/reversed-bell-and-chime-effect
[4] Powered By Faust - Faust Programming Language https://faust.grame.fr/community/powered-by-faust/
[5] Synthesizing Bells - Sound On Sound https://www.soundonsound.com/techniques/synthesizing-bells
[6] Virtual Musical Instruments | Physical Audio Signal Processing https://www.dsprelated.com/freebooks/pasp/Virtual_Musical_Instruments.html
[7] Physical Modeling and Digital Signal Processing https://ccrma.stanford.edu/CCRMA/newOverview/dsp.html
[8] Carillon - LNCC https://www.lncc.br/~pesquef/publications/int_conferences/smac03_karjalainen_carillon.pdf
[9] Introduction to Physical Signal Models https://www.dsprelated.com/freebooks/pasp/Introduction_Physical_Signal_Models.html
[10] 04 g. physical modelling https://flossmanual.csound.com/sound-synthesis/physical-modelling
