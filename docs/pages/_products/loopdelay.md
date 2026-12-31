---
title: Loopdelay
order: 48
bundle: loopdelay.vst3
kind: Audio effect
category: processor
group: space
role: Transport-synced delay and capture looper
screenshot: /assets/plugins/loopdelay.png
capabilities: [stereo audio, MIDI CC input, host transport, capture loop]
summary: Producer-ready stereo delay and looper locked to song position, with CC 19 ownership, channel isolation, and MIDI-through.
---
## Opinion

I've hardly looked at this.

## Functionality

Loopdelay is intended to follow T-Mix and precede Guardian. Use it as a
filtered ping-pong delay or capture a transport-sized loop and continuously
overdub it. In Sync a loop stays on the host's song position through stops,
rewinds, host cycles and tempo changes, and recording can wait for the next beat,
bar or loop line. Lengths can be straight, dotted or triplet, and repeats can be
low-cut and ducked under the input. Fixed CC 30 controls time and CC 31 controls feedback without
overwriting the saved manual settings.
It participates in Producer Control Bus lifecycle and forwards the control
stream to Lightverb or another downstream effect.
