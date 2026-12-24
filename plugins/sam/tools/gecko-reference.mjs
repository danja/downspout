// Runs the original Geckospeach JavaScript (third_party/geckospeach) on a text and prints what each stage gives, so
// the C++ port can be compared with it. Node 18 or later:
//
//   node plugins/sam/tools/gecko-reference.mjs "Hello there." [--rate 1.3] [--pitch 0.8] [--fs 48000] [--full]
//
// Prints JSON: the words and phones, the phone times, the closings, the stops, the 27 tracks (one row per step), the
// pulse values, the filters and the audio. Without --full the audio and the tracks are summarised (see below).

import { readFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const base = join(here, '..', 'third_party', 'geckospeach')
const { Speaker, Tracks, readText } = await import(join(base, 'geckospeach.js'))
const { Voice, nextSample } = await import(join(base, 'geckospeach-core.js'))

const args = process.argv.slice(2)
const option = (name, fallback) => {
  const i = args.indexOf(name)
  if (i < 0) return fallback
  const v = args[i + 1]
  args.splice(i, 2)
  return v
}
const rate = +option('--rate', 1.3)
const pitch = +option('--pitch', 0.8)
const fs = +option('--fs', 48000)
const full = args.includes('--full')
const textOnly = args.includes('--text')
const text = args.filter((a) => !a.startsWith('--')).join(' ')

const data = join(base, 'data')
const bin = readFileSync(join(data, 'man3.bin'))
const weights = bin.buffer.slice(bin.byteOffset, bin.byteOffset + bin.byteLength)
const speaker = new Speaker(readFileSync(join(data, 'man3.json'), 'utf8'), weights, readFileSync(join(data, 'words.txt'), 'utf8'))

const out = {}
out.phrases = readText(text, speaker.dictionary).map((p) => ({
  end: p.end,
  words: p.words.map((w) => ({ text: w.text, func: w.func, phones: w.phones.map((q) => q.p + (q.stress ?? '')).join(' ') })),
}))
if (textOnly) {
  console.log(JSON.stringify(out))
  process.exit(0)
}

const score = speaker.score(text, rate, pitch)
out.duration = score.duration
out.steps = score.steps
out.segments = score.segments.map((s) => [s.p, s.t0, s.t1])
out.closings = score.closings
out.sentences = score.sentences.map((s) => ({ at: s.at, duration: s.duration, phones: s.phones.length }))

const tracks = new Tracks(speaker, score, fs)
const s = tracks.empty()
const piece = tracks.next(score.steps)
const { names } = tracks
names.forEach((name, j) => s.tracks[name].set(piece.rows.subarray(j * piece.count, (j + 1) * piece.count), piece.from))
s.pulses.slack.set(piece.slack, piece.firstPulse)
s.pulses.level.set(piece.level, piece.firstPulse)
s.pulses.weights.set(piece.weights, 5 * piece.firstPulse)
out.stops = s.stops
out.names = names
out.slices = s.slices

const voice = new Voice(fs, s)
const audio = []
while (voice.sample / fs < voice.end) audio.push(nextSample(voice))
out.samples = audio.length

if (full) {
  out.tracks = Object.fromEntries(names.map((n) => [n, Array.from(s.tracks[n])]))
  out.pulses = { slack: Array.from(s.pulses.slack), level: Array.from(s.pulses.level), weights: Array.from(s.pulses.weights) }
  out.filters = Object.fromEntries(Object.entries(s.filters).map(([k, v]) => [k, k === 'bands' ? v.map((b) => Array.from(b)) : Array.from(v)]))
  out.pulseShapes = s.pulseShapes.map((c) => Array.from(c))
  out.audio = audio
} else {
  // A summary small enough for a test: the sum of each track, and the RMS of each 10 ms of sound.
  out.trackSums = Object.fromEntries(names.map((n) => [n, s.tracks[n].reduce((a, b) => a + b, 0)]))
  const frame = Math.round(fs / 100)
  out.rms = []
  for (let i = 0; i < audio.length; i += frame) {
    let e = 0
    const end = Math.min(audio.length, i + frame)
    for (let j = i; j < end; j++) e += audio[j] * audio[j]
    out.rms.push(Math.sqrt(e / (end - i)))
  }
}
console.log(JSON.stringify(out))
