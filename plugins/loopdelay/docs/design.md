# Loopdelay design

The portable core owns all audio, transport, MIDI, and loop state. The DPF
wrapper only translates host buffers, BBT, parameters, MIDI events, and saved
text state. Buffers are allocated in `prepare()` and never resized or wiped by
the audio callback.

## Lengths

Free time covers 20 to 4000 ms. Sync has seven lengths: a sixteenth note
(shown as 1/4 beat), half a beat, one beat, two beats, one, two and four bars. A beat follows the
time-signature denominator and a bar the full meter. **Length feel** multiplies
by 1.5 (dotted) or 2/3 (triplet). It is a separate parameter so that saved
automation and CC 30 still select the same seven lengths.

Memory holds 32 s. A longer length is halved until it fits, so it stays musical.
While the host reports no position, the last tempo and meter are kept (120 BPM
and 4/4 at first).

## Delay mode

- The read tap uses double precision and rests on whole samples, so a steady echo
  is exact and loses no treble to interpolation. In between it uses a 16-point
  windowed sinc.
- The tone filter's own delay is subtracted from the tap.
- **Follow:** a history of the musical clock (one entry per 32 frames) gives the
  frame at which the song stood exactly one length earlier. An echo therefore
  lands on its beat even when the tempo moved in between, and its pitch bends.
- **Renew**, and any change of musical length: a 30 ms crossfade between two taps.
- Free time glides, as before.

Ping-pong (0 to 1, default 0.28) crossfades between two independent stereo delay
lines and a conventional ping-pong. At 1 a mono-ised copy of the input enters the
left line and the two returns swap sides, so a centred source repeats L, R, L, R.

## Loop mode

The loop's cells map to song position: `cell = fraction(song / length) x cells`.

- Within a sample per pass of the captured tempo, the loop plays whole samples and
  slips one when the averaged error reaches a sample. At other tempos it is
  resampled, up to four times faster or slower; beyond that a new loop is armed.
- An error above 3 ms is a jump: the reader moves at once and the step is hidden
  by a 3 ms decaying offset.
- Every cell carries a stamp. A cell not yet stamped for this loop is recorded at
  full level when the song reaches it. Capture can therefore start anywhere, and
  a host cycle shorter than the loop leaves the rest to be recorded later.
- The last 5 ms of the loop fade towards the sound that preceded its first cell.
  The wrap is continuous and the first attack is untouched. This replaces the
  zero-crossing trim, which shortened the loop by up to 3 ms and made it drift.
- Overdubs are written 16 cells behind the reader, so an interpolated read never
  mixes old and new content.
- Filtering the memory delays its content slightly on each pass. The reader
  accounts for that.
- Memory is exact below 0.8 of full scale, so at 100 % a loop keeps its level.

A new loop is armed by Clear, a new length or time source, or a tempo change in
Renew. The old loop plays on until recording starts, except after Clear. A
repeated CC 30 value, Release MIDI and a tempo change in Follow keep the loop.

## Host position

DPF's VST3 bridge uses a whole number of quarters per bar, so in 7/8 or 5/8 its
bar and beat run at the wrong rate. `correctVst3Meter()` recovers the song
position. The bridge also counts bars from the start of the project with the
current meter, so after a meter change within a project "next bar" can fall on a
different line than the host's. Beats and the loop's own repeat are unaffected
by that as long as the meter then stays the same.

## MIDI and state

CC 30 controls time and CC 31 feedback. In Free the time mapping is exponential;
in Sync it selects one of the seven lengths. MIDI takeover is transient and not
saved. CC 19 acquires or releases takeover, Control channel 0 is Omni, and
channels 1 to 16 isolate separate producer chains. Requiring CC 19 is optional.
The wrapper forwards incoming MIDI unchanged. Loop audio is not saved.

The panel's Clear and Release buttons use the request counters `clear_count` and
`release_count`. The older `clear` and `reset_midi` switches still work for
automation, but a 1-then-0 pulse on them can be merged by a VST3 host.

Saved text is version 3. Older projects load with the new settings at their
defaults, which means loops now wait for the next bar and follow the tempo.
