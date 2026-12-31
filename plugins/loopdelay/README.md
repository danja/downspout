# Loopdelay

Loopdelay is a stereo delay and capture looper designed to sit directly after
`t_mix.vst3`. Time is free (20 to 4000 ms) or synchronized to the host, from a
quarter beat to four bars, straight, dotted or triplet.

**Delay** gives filtered feedback with stereo or alternating ping-pong repeats.
**Loop** records one length and repeats it, with adjustable memory and overdub.

In Sync the timing follows the song itself, not just the tempo:

- A loop plays at the host's song position. It does not drift, and it returns to
  the right place after a stop, a rewind, a jump or a host cycle.
- **Start recording a loop** picks when capture begins: now, or on the next beat,
  bar or loop line. The last three also wait for the host to play.
- **When the tempo changes**: *Follow* keeps the loop and every echo on the beat,
  bending pitch as tape would. *Renew* keeps pitch: echoes fade to the new time
  and a new loop is recorded.
- **When the host stops**: let the repeats ring on, or silence them.

**Low cut** keeps bass out of the repeats, and **Duck** holds them down while the
input plays.

For automatic production, route MIDI from a controller generator to the
Loopdelay track. CC 30 controls time and CC 31 controls feedback on any MIDI
channel. Incoming CC temporarily takes over the saved panel value; **Release
MIDI** returns both controls to their saved defaults.
CC 19 can acquire/release the complete producer bus. Control channel filtering
and an optional required gate isolate multiple chains, while MIDI-through keeps
downstream Lightverb or other controllers reachable.

Recommended effect order: `T-Mix → Loopdelay → Lightverb → Guardian`.
