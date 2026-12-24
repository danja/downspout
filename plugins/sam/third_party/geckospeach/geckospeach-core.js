// Geckospeach, the audio thread. This file makes the sound, one sample at a time (48,000 samples in a second).
//
//   vocal folds --> [ throat ....... tongue ....... lips ] --> sound
//                              \--> [ nose ............. ] --> sound
//
// The mouth is a tube of 48 slices, each 3.6 mm long. Two sound waves run through it: one to the lips, one back to the
// throat. Where the width changes, a part of a wave goes through and a part turns round. That is all that makes an "ee"
// different from an "ah". The page (geckospeach.js) sends how the mouth moves: a new shape each 10 ms.
//
// Read nextSample() first, then tubeStep(). The other parts set up what these two use.
// Hear it: https://danbri.github.io/glitchcan-minigam/geckopeach/

// THE CORE LOOP: one sample of sound.
export function nextSample(voice) {
  const { tube, folds, gain, random } = voice

  // 0. The mouth moves: a new aim each 32 samples (0.7 ms), and a small part of the way at each sample.
  const inBlock = voice.sample % BLOCK
  if (inBlock === 0) voice.nextShape()
  tube.glide((inBlock + 1) / BLOCK)

  // 1. The vocal folds open and close, about 100 times in a second. Each time, one pulse of pressure.
  const pulse = foldPulse(folds, voice.sample / voice.fs)
  const { flow, voiced } = folds // both 0 to 1. flow: air between the folds. voiced: 0 = no voice (S, F), 1 = voice

  // 2. Breath: noise from the folds. It is stronger while they are open.
  const open = 1 - voiced + voiced * (0.3 + 0.7 * flow)
  const low = voice.breathLow.run(random() * open) * gain.breathLow
  const high = voice.breathHigh.run(random() * open) * gain.breathHigh
  const throat = pulse + voice.breathColour.run(low + high) + voice.breathBands.run(random()) * open

  // 3. Hiss: air that rushes through a narrow place, for S, F, T and similar sounds. Noise, without its lowest and its
  // highest part, and a little weaker while the folds are closed. Then its change from sample to sample: a listener hears
  // the change of an air flow, not the flow. peak gives it the colour of the place, hissColour that of this man.
  voice.belowTop += (random() * (1 - 0.25 * voiced * (1 - flow)) - voice.belowTop) * gain.hissCorner
  voice.below500Hz += (voice.belowTop - voice.below500Hz) * voice.speed500Hz
  const rush = voice.belowTop - voice.below500Hz
  const rough = voice.peak.run((rush - voice.lastRush) * gain.hissLevel)
  const hiss = voice.hissColour.run(voice.top2.run(voice.top1.run(rough)))
  voice.lastRush = rush

  // 4. The tube. A wave needs half a sample for one slice, so there are two steps.
  let mouth = tubeStep(tube, throat, hiss * gain.hissInside, gain.hissPlace)
  mouth += tubeStep(tube, throat, 0, 0)

  // 5. A part of the pulse goes through the skin, as a dull hum. You hear it when the mouth is shut (B, D, G).
  let hum = pulse
  for (let i = 0; i < voice.skin.length; i++) hum = voice.skin[i] += (hum - voice.skin[i]) * voice.skinSpeed

  // 6. What leaves the head (0.6 and 0.5 are only levels; valve() shuts the mouth for P, T, K, B, D, G). Then the
  // colour of the microphone and the quiet noise of a room.
  const sound = 0.6 * ((mouth * 0.5 + hiss * gain.hissOutside) * voice.valve() + hum * voice.humLevel)
  voice.room += (random() - voice.room) * 0.15
  voice.sample++
  return voice.microphone.run(sound) + voice.roomColour.run(voice.room) * voice.roomLevel
}

// The pulse at time t. Each period has its own shape: slack (breathy) or tight (sharp).
// It is not the air flow through the folds but the change of this flow. A listener hears the change of the flow that
// leaves the lips. To take the change here, at the start of the tube, gives almost the same sound.
function foldPulse(folds, t) {
  const { times, slack, level } = folds.score.pulses
  const last = times.length - 1
  while (folds.period < last - 1 && times[folds.period + 1] <= t) folds.period++
  const k = folds.period
  const f = (t - times[k]) / (times[k + 1] - times[k]) // place between two closings, 0 to 1
  const part = Math.max(0, Math.min(1, f))

  const near = Math.max(0, Math.min(last, Math.floor(k + f + 0.65))) // a pulse starts before its closing
  if (near !== folds.shapeOf) {
    folds.shapeOf = near
    folds.shape = pulseShape(slack[near], folds.score.returnPhase)
    folds.size = Math.exp(Math.max(-12, Math.min(3, level[near])))
  }
  const { opens, closes } = folds.shape // the largest flow, and the closing, as parts of the period
  const u = Math.max(0, Math.min(1, k + f - near + closes))
  folds.flow = 0
  if (u < opens) folds.flow = Math.sin((0.5 * Math.PI * u) / opens) ** 2
  else if (u < closes) folds.flow = Math.cos((0.5 * Math.PI * (u - opens)) / (closes - opens)) ** 2

  const voiced = (i) => Math.min(1, 5 * Math.exp(level[i]))
  folds.voiced = voiced(k) * (1 - part) + voiced(k + 1) * part
  return pulseAt(folds.shape, u) * folds.size + ownPulse(folds.score, k, part)
}

// The two waves in slice i are right[i] and left[i]. They are pressure times the square root of the area: then their
// squares are the energy, and no change of shape can add energy.
//
// Every wave moves by one slice (3.6 mm). throat: pressure from the folds. hiss: noise at a place in the tube.
//   toRight, toLeft   the two waves after this step
//   turned, passed    at the border before slice i: the part of a wave that turns round, and the part that goes through
//   root, loss        of slice i: the square root of its area, and what friction leaves of a wave
function tubeStep(tube, throat, hiss, place) {
  const { n, right, left, toRight, toLeft, turned, passed, root, loss } = tube

  // The hiss pushes forward and pulls back, at a place between two slices.
  const at = Math.floor(place)
  const part = place - at
  const push = root[at] * 0.5 * hiss * (1 - part)
  const push2 = part > 0 ? root[at + 1] * 0.5 * hiss * part : 0
  if (hiss) left[at] -= push
  if (push2) left[at + 1] -= push2

  // The two ends: the vocal folds send 90 % back, the lips send back their echo of the last step.
  toRight[0] = left[0] * 0.9 + throat * root[0]
  toLeft[n] = tube.lipEcho

  // Each border of two slices: a part of the wave passes and a part turns round. This loop makes the vowels.
  for (let i = 1; i < n; i++) {
    toRight[i] = passed[i] * right[i - 1] - turned[i] * left[i]
    toLeft[i] = turned[i] * right[i - 1] + passed[i] * left[i]
  }

  // At some borders there is a third way. The soft walls of the mouth take a part of the low sounds:
  const half = (tube.half ^= 1) // filters look two steps back: their memory has one place for each half sample
  const { walls, wallRoot, wallLeft, wallRight, wallShare, wallIn, wallOut } = tube
  for (let j = 0; j < walls.length; j++) {
    const m = 2 * j + half
    const wave = branch(tube, walls[j], wallLeft[j], wallRight[j], wallRoot[j], wallShare[j], wallOut[m])
    wallOut[m] = tube.wall0 * wave + tube.wall1 * wallIn[m] - tube.wall2 * wallOut[m]
    wallIn[m] = wave
  }
  // the nose (open for M, N and NG), a small pocket beside the larynx, and the pocket beside the tongue in an L.
  let intoNose = -tube.noseLeft[0] // the nose is shut: all of its wave turns round
  if (tube.noseArea > 1e-9) intoNose = joint(tube, tube.nose, tube.noseLeft[0])
  tube.larynxPocket.turn(joint(tube, tube.larynxPocket, tube.larynxPocket.back()))
  tube.tonguePocket.turn(joint(tube, tube.tonguePocket, tube.tonguePocket.back()))

  if (hiss) toRight[at] += push
  if (push2) toRight[at + 1] += push2

  // Move, and lose a little to friction: more in a narrow slice.
  for (let i = 0; i < n; i++) {
    right[i] = toRight[i] * loss[i]
    left[i] = toLeft[i + 1] * loss[i]
  }

  // The lips: low sounds turn back, high sounds leave. What leaves is what we hear (its change is taken in foldPulse).
  const out = right[n - 1]
  tube.lipEcho = tube.lip0 * out + tube.lip1 * tube.lipIn[half] - tube.lip2 * tube.lipOut[half]
  tube.lipIn[half] = out
  tube.lipOut[half] = tube.lipEcho
  const fromLips = (out - tube.lipEcho) * root[n - 1] * 0.33 // 0.33 and 3.85 are only levels
  return (fromLips + noseStep(tube, intoNose)) * 3.85
}

// The nose: a second tube. Only its first slice, the way in, changes its shape. The nostrils send 90 % back.
function noseStep(tube, first) {
  const { noseRight, noseLeft, noseTurned, nosePassed, noseLoss } = tube
  const n = noseRight.length
  let coming = first // the wave that goes into slice i from the left
  for (let i = 0; i < n; i++) {
    const here = noseRight[i]
    const back = i + 1 < n ? noseTurned[i + 1] * here + nosePassed[i + 1] * noseLeft[i + 1] : here * -0.9
    const next = i + 1 < n ? nosePassed[i + 1] * here - noseTurned[i + 1] * noseLeft[i + 1] : 0
    noseRight[i] = coming * noseLoss[i]
    noseLeft[i] = back * noseLoss[i]
    coming = next
  }
  return noseRight[n - 1] * 1.9 * tube.nostril * 0.33 * 0.944273 // 0.944273: level of the nose
}

// A third way at border i: the pressure is equal in all three, so each gets back what makes that true.
// a, b, c: roots of the areas before the border, after it and of the branch. Gives the wave into the branch.
function branch(tube, i, a, b, c, share, back) {
  const before = tube.right[i - 1]
  const after = tube.left[i]
  const pressure = (a * before + b * after + c * back) * share
  tube.toRight[i] = b * pressure - after
  tube.toLeft[i] = a * pressure - before
  return c * pressure - back
}
function joint(tube, j, back) {
  return branch(tube, j.at, j.a, j.b, j.c, j.share, back)
}

// ==== The rest: set-up and slow changes ====

export class Voice {
  // fs: samples in a second. score = {
  //   slices, returnPhase, humLevel, roomLevel (ln), burst: [size without voice, size with voice] (ln),
  //   filters: { microphone, breath, hiss, room, bands: 5 filters }, pulseShapes: 5 curves of 257 points,
  //   tracks: { name: one value for each 10 ms }, pulses: { times (s), slack, level (ln), weights: 5 for each pulse },
  //   stops: [{ from, open (s), voiced (0 or 1), depth (dB) }] }
  constructor(fs, score) {
    const { slices, filters, tracks } = score
    this.fs = fs
    this.score = score
    this.sample = 0 // samples made until now
    this.end = (tracks.velum.length - 1) * STEP // s
    this.random = noise(7)
    this.tube = new Tube(slices, fs)
    this.mouth = new Mouth(slices, tracks)
    this.folds = new Folds(score)
    this.gain = {}
    this.stop = 0 // the present one of score.stops

    this.breathLow = new Filter(bandFilter(2500, 3000, fs))
    this.breathHigh = new Filter(passFilter(true, 2000, fs))
    this.breathColour = new LongFilter(filters.breath)
    this.breathBands = new LongFilter(filters.bands[0])
    this.speed500Hz = 1 - Math.exp((-2 * Math.PI * 500) / fs)
    this.peak = new Filter([1, 0, 0, 0, 0])
    this.top1 = new Filter(passFilter(false, 8312.352, fs))
    this.top2 = new Filter(passFilter(false, 8312.352, fs))
    this.hissColour = new LongFilter(filters.hiss)
    this.microphone = new LongFilter(filters.microphone)
    this.roomColour = new LongFilter(filters.room)
    this.belowTop = this.below500Hz = this.lastRush = this.room = 0
    this.skin = new Float64Array(6)
    this.skinSpeed = 1 - Math.exp((-2 * Math.PI * 401.628) / fs) // six times: at 200 Hz half of the power is left
    this.humLevel = 0.251638 * Math.exp(score.humLevel)
    this.roomLevel = 0.002105 * Math.exp(score.roomLevel)
  }

  // Each 0.7 ms: the shape of the mouth at the end of the next block, and the loudness of the noises at its middle.
  nextShape() {
    const { fs, gain, score } = this
    const { slices, tracks, filters } = score
    const end = (this.sample + BLOCK) / fs
    const nose = valueAt(tracks.velum, end)
    this.tube.setShape(this.mouth.areasAt(end), nose < 1e-4 ? 0 : nose, valueAt(tracks.lat, end))

    const at = (name) => valueAt(tracks[name], (this.sample + BLOCK / 2) / fs)
    gain.breathLow = Math.exp(at('asp'))
    gain.breathHigh = Math.exp(at('hf'))
    gain.hissInside = Math.exp(at('fr'))
    gain.hissOutside = Math.exp(at('fout'))
    gain.hissPlace = Math.max(1, Math.min(slices - 1, at('place') * slices - 0.5))
    const corner = at('fc') // Hz
    gain.hissCorner = 1 - Math.exp((-2 * Math.PI * Math.min(corner, fs * 0.45)) / fs)
    gain.hissLevel = (1e4 / corner) ** 0.85
    this.peak.set(peakFilter(at('pk'), at('db'), fs))

    const taps = this.breathBands.taps.fill(0)
    filters.bands.forEach((band, k) => {
      const size = 0.5 * Math.exp(at('n' + k))
      for (let i = 0; i < taps.length; i++) taps[i] += size * band[i]
    })
  }

  // P, T, K, B, D, G, CH, JH: the mouth is shut for up to 40 ms, then opens in 1.5 ms. The first few ms are louder without
  // voice (P: the burst), a little weaker with voice (B). 1 = open.
  valve() {
    const t = this.sample / this.fs
    const { stops, burst } = this.score
    while (this.stop < stops.length - 1 && t >= stops[this.stop + 1].from) this.stop++
    let size = 1
    for (let k = Math.max(0, this.stop - 1); k <= this.stop && k < stops.length; k++) {
      const { from, open, voiced, depth } = stops[k]
      const release = open - 0.00125
      const shut = Math.max(from, release - 0.04)
      if (t < shut) continue
      if (t < release + 0.00075) {
        const down = halfWave((t - shut) / Math.min(0.008, 0.5 * (release - shut)))
        const up = halfWave((t - release + 0.00075) / 0.0015)
        size *= 1 - (1 - 10 ** (-depth / 20)) * down * (1 - up)
      } else size *= 1 + (Math.exp(burst[voiced]) - 1) * Math.exp(-Math.max(t - release, 0) / 0.004)
    }
    return size
  }
}

const SPEED_OF_SOUND = 35000 // cm/s, in warm wet air
const LOSS = 0.999 // what stays of a wave after one slice, without the friction of narrow places
const BLOCK = 32 // samples (0.7 ms) between two shapes of the mouth
const STEP = 0.01 // s between two values of a track

// From 0 to 1 with a soft start and a soft end.
const halfWave = (u) => 0.5 - 0.5 * Math.cos(Math.PI * Math.max(0, Math.min(1, u)))

// The value of a track at time t (s): on a straight line between two steps.
function valueAt(track, t) {
  const u = Math.max(0, t / STEP)
  const i = Math.min(track.length - 2, Math.floor(u))
  const f = Math.min(1, u - i)
  return track[i] * (1 - f) + track[i + 1] * f
}

// The tube of the mouth and the nose.
class Tube {
  // Between two shapes the borders, the losses and the walls move in straight lines: f = 0 to 1.
  glide(f) {
    const { n, turned, passed, loss, turnedFrom, passedFrom, lossFrom, turnedBy, passedBy, lossBy } = this
    for (let i = 0; i < n; i++) {
      turned[i] = turnedFrom[i] + turnedBy[i] * f
      passed[i] = passedFrom[i] + passedBy[i] * f
      loss[i] = lossFrom[i] + lossBy[i] * f
    }
    const { wallArea, wallLeft, wallRight, wallRoot, wallShare, wallFrom, wallBy } = this
    for (let j = 0, m = 0; j < wallArea.length; j++, m += 3) {
      const area = (wallArea[j] = wallFrom[m] + wallBy[m] * f)
      const a = (wallLeft[j] = wallFrom[m + 1] + wallBy[m + 1] * f)
      const b = (wallRight[j] = wallFrom[m + 2] + wallBy[m + 2] * f)
      wallRoot[j] = Math.sqrt(area)
      wallShare[j] = 2 / (a * a + b * b + area)
    }
  }

  constructor(n, fs) {
    const row = (size = n + 1) => new Float64Array(size)
    this.n = n
    this.slice = SPEED_OF_SOUND / (2 * fs) // length of a slice, cm
    this.fs = fs
    this.half = 0
    this.lipEcho = 0
    for (const k of ['right', 'left', 'toRight', 'toLeft', 'root']) this[k] = row()
    for (const k of ['turned', 'passed', 'loss']) this[k] = row() // now
    for (const k of ['turnedFrom', 'passedFrom', 'lossFrom', 'turnedBy', 'passedBy', 'lossBy']) this[k] = row()
    this.passed.fill(1)
    this.loss.fill(LOSS)
    this.lipIn = row(2)
    this.lipOut = row(2)

    const share = (x) => Math.round(n * x)
    this.nose = { at: share(0.4) }
    this.larynxPocket = new Pocket(share(0.14), share(0.13))
    this.tonguePocket = new Pocket(share(0.762035), share(0.238891))
    // A soft wall at each third border that has no other branch.
    this.walls = []
    for (let i = 3; i < n; i += 3) if (i !== this.nose.at && i !== this.larynxPocket.at) this.walls.push(i)
    while (this.walls.includes(this.tonguePocket.at) || this.tonguePocket.at === this.nose.at) this.tonguePocket.at++
    const w = this.walls.length
    for (const k of ['wallArea', 'wallRoot', 'wallLeft', 'wallRight', 'wallShare']) this[k] = row(w)
    for (const k of ['wallFrom', 'wallBy']) this[k] = row(3 * w)
    for (const k of ['wallIn', 'wallOut']) this[k] = row(2 * w)
    // The wall is a mass (1.5 g/cm2) with friction (1000 dyn s/cm3): stiff for high sounds, soft for low ones.
    const c = (fs * 1.5) / 1000
    this.wall0 = c / (1 + c)
    this.wall1 = -c / (1 + c)
    this.wall2 = (1 - c) / (1 + c)

    // The nose: 0.64 of the length of the mouth, wide in the middle (areas in cm2).
    const m = share(0.64)
    this.noseAreas = Float64Array.from({ length: m }, (_, i) => {
      const x = i / m
      return Math.min(1.9, x < 0.5 ? 0.4 + 1.6 * 2 * x : 0.5 + 1.5 * 2 * (1 - x)) ** 2
    })
    this.nostril = Math.sqrt(this.noseAreas[m - 1])
    for (const k of ['noseRight', 'noseLeft', 'noseTurned', 'nosePassed']) this[k] = row(m)
    this.noseLoss = this.noseAreas.map((a) => this.lossOf(a))
    for (let i = 2; i < m; i++) this.noseBorder(i)
    this.noseArea = 0
  }
  noseBorder(i) {
    const k = (this.noseTurned[i] = border(this.noseAreas[i - 1], this.noseAreas[i]))
    this.nosePassed[i] = Math.sqrt(1 - k * k)
  }
  // What stays of a wave after one slice: friction at the walls is larger in a narrow tube.
  lossOf(area) {
    const radius = Math.max(0.05, Math.sqrt(area / Math.PI))
    return LOSS * Math.exp((-0.003 * this.slice) / radius)
  }

  // A new shape: areas of the slices, of the way into the nose and of the pocket beside the tongue, all in cm2.
  // The borders, the losses and the walls get there during the next block (glide). The way into the nose, the side
  // pockets, the lips and the levels (root) change at once: these steps are small.
  setShape(areas, noseArea, tongueArea) {
    const { n, root } = this
    const aim = (now, from, by, i, to) => {
      from[i] = now
      by[i] = to - now
    }
    for (let i = 0; i < n; i++) {
      root[i] = Math.sqrt(areas[i])
      aim(this.loss[i], this.lossFrom, this.lossBy, i, this.lossOf(areas[i]))
      if (!i) continue
      const k = border(areas[i - 1], areas[i])
      aim(this.turned[i], this.turnedFrom, this.turnedBy, i, k)
      aim(this.passed[i], this.passedFrom, this.passedBy, i, Math.sqrt(1 - k * k))
    }
    this.walls.forEach((at, j) => {
      const m = 3 * j
      const around = 2 * Math.sqrt(Math.PI * Math.max(1, (areas[at - 1] + areas[at]) / 2)) // cm round the tube
      const area = (0.7 * 1.14e-3 * SPEED_OF_SOUND * around * 3 * this.slice) / 1000 // of the wall, as if it was a tube
      aim(this.wallArea[j], this.wallFrom, this.wallBy, m, area)
      aim(this.wallLeft[j], this.wallFrom, this.wallBy, m + 1, root[at - 1])
      aim(this.wallRight[j], this.wallFrom, this.wallBy, m + 2, root[at])
    })
    const join = (j, area) => {
      j.a = root[j.at - 1]
      j.b = root[j.at]
      j.c = Math.sqrt(area)
      j.share = 2 / (areas[j.at - 1] + areas[j.at] + area)
    }
    join(this.nose, noseArea)
    join(this.larynxPocket, 0.6)
    join(this.tonguePocket, tongueArea)
    this.noseArea = this.noseAreas[0] = noseArea
    this.noseBorder(1)
    this.noseLoss[0] = this.lossOf(Math.max(noseArea, 0.05))

    // The air in front of the lips: a mass and a resistance side by side (Flanagan 1972).
    const mass = (8 * Math.sqrt(Math.max(1e-4, areas[n - 1]))) / (3 * Math.PI ** 1.5 * SPEED_OF_SOUND)
    const resistance = 128 / (9 * Math.PI * Math.PI)
    const k = 2 * this.fs * mass
    const d = k * (resistance + 1) + resistance
    this.lip0 = (k * (resistance - 1) - resistance) / d
    this.lip1 = (-k * (resistance - 1) - resistance) / d
    this.lip2 = (-k * (resistance + 1) + resistance) / d
  }
}
// Between slices with areas a and b: the part k of a wave that turns round. The root of 1 - k * k is the part
// that passes.
const border = (a, b) => (a - b) / (a + b)

// A side tube with a closed end: what goes in comes back later, a little weaker.
class Pocket {
  constructor(at, length) {
    this.at = at
    this.waves = new Float64Array(2 * length)
    this.i = 0
    this.loss = LOSS ** (2 * length)
  }
  back() {
    return this.waves[this.i]
  }
  turn(wave) {
    this.waves[this.i] = wave * this.loss
    if (++this.i === this.waves.length) this.i = 0
  }
}

// ---- The vocal folds

// score.pulses gives each closing of the folds: its time, how slack the folds are, and the size of the pulse.
class Folds {
  constructor(score) {
    this.score = score
    this.period = 0
    this.shapeOf = -1 // the pulse that this.shape belongs to
  }
}

// The model of Liljencrants and Fant, with one number: Rd = slackness, 0.3 (tight) to 2.7 (slack).
function pulseShape(slack, returnPhase) {
  const Rd = Math.min(2.7, Math.max(0.3, slack))
  const Rk = 0.224 + 0.118 * Rd
  const Ra = Math.max(0.002, (-0.01 + 0.048 * Rd) * returnPhase) // how long the folds need to close, part of the period
  const Rg = ((Rk / 4) * (0.5 + 1.2 * Rk)) / (0.11 * Rd - Ra * (0.5 + 1.2 * Rk))
  const opens = 1 / (2 * Rg)
  const closes = opens + opens * Rk
  const fall = 1 / Ra
  const shift = Math.exp(-fall * (1 - closes))
  // The growth of the open part, so that the sum over the period is zero.
  const rest = ((1 / fall) * (shift - 1) + (1 - closes) * shift) / (1 - shift)
  const turn = Math.PI / opens
  const sine = Math.sin(turn * closes)
  const area = (-Math.PI * sine * ((closes - opens) / 2 - rest)) / (opens * 2)
  const growth = Math.log(area > 0.02 ? area : 0.02) / (opens / 2 - closes)
  return { opens, closes, fall, shift, growth, turn, size: -1 / (sine * Math.exp(growth * closes)) }
}
function pulseAt({ closes, fall, shift, growth, turn, size }, t) {
  if (t > closes) return (-Math.exp(-fall * (t - closes)) + shift) / (1 - shift)
  return size * Math.exp(growth * t) * Math.sin(turn * t)
}

// What the pulse of this voice has more than the model: five curves over one period, mixed anew for each pulse.
function ownPulse({ pulseShapes, pulses }, k, part) {
  const place = Math.min(0.9999, part) * 256
  const i = Math.floor(place)
  const u = place - i
  let sum = 0
  for (let j = 0; j < 5; j++) {
    const size = pulses.weights[5 * k + j] * (1 - part) + pulses.weights[5 * k + j + 5] * part
    sum += size * (pulseShapes[j][i] * (1 - u) + pulseShapes[j][i + 1] * u)
  }
  return sum
}

// ---- Filters

// Two samples of memory: a low, high, band or peak filter.
class Filter {
  constructor(c) {
    this.x1 = this.x2 = this.y1 = this.y2 = 0
    this.set(c)
  }
  set([b0, b1, b2, a1, a2]) {
    Object.assign(this, { b0, b1, b2, a1, a2 })
  }
  run(x) {
    const y = this.b0 * x + this.b1 * this.x1 + this.b2 * this.x2 - this.a1 * this.y1 - this.a2 * this.y2
    this.x2 = this.x1
    this.x1 = x
    this.y2 = this.y1
    this.y1 = y
    return y
  }
}
const angle = (hz, fs) => (2 * Math.PI * Math.min(hz, fs * 0.45)) / fs
function passFilter(high, hz, fs) {
  const c = Math.cos(angle(hz, fs))
  const a = Math.sin(angle(hz, fs)) / (2 * Math.SQRT1_2)
  const b = high ? (1 + c) / 2 / (1 + a) : (1 - c) / 2 / (1 + a)
  return [b, (high ? -(1 + c) : 1 - c) / (1 + a), b, (-2 * c) / (1 + a), (1 - a) / (1 + a)]
}
function bandFilter(hz, width, fs) {
  const r = Math.exp((-Math.PI * width) / fs)
  return [(1 - r * r) * 0.5, 0, 0, -2 * r * Math.cos(angle(hz, fs)), r * r]
}
function peakFilter(hz, dB, fs) {
  const g = 10 ** (dB / 40)
  const a = Math.sin(angle(hz, fs)) / (2 * 1.57998) // 1.57998: how sharp the peak is (Q)
  const c = (-2 * Math.cos(angle(hz, fs))) / (1 + a / g)
  return [(1 + a * g) / (1 + a / g), c, (1 - a * g) / (1 + a / g), c, (1 - a / g) / (1 + a / g)]
}

// A filter by a list of numbers (its answer to one click). The memory is written twice, so the sum runs over one piece.
class LongFilter {
  constructor(taps) {
    this.taps = Float64Array.from(taps) // a multiple of 4
    this.memory = new Float64Array(2 * taps.length)
    this.i = 0
  }
  run(x) {
    const { taps: h, memory: z } = this
    const n = h.length
    const i = (this.i = (this.i || n) - 1)
    z[i] = z[i + n] = x
    let s = 0
    for (let j = 0, k = i; j < n; j += 4, k += 4) {
      s += h[j] * z[k] + h[j + 1] * z[k + 1] + h[j + 2] * z[k + 2] + h[j + 3] * z[k + 3]
    }
    return s
  }
}

// Noise from -1 to 1. The same start gives the same noise, so a text always sounds the same.
function noise(s) {
  return () => {
    s ^= s << 13
    s ^= s >>> 17
    s ^= s << 5
    return ((s >>> 0) / 4294967296) * 2 - 1
  }
}

// ---- The mouth: from the places of the tongue and the lips to the width of each slice

const TONGUE_AND_LIPS = 'q0 q1 q2 q3 q4 q5 lipAp lipLen tipPlace tipDeg bodyPlace bodyDeg'.split(' ')

class Mouth {
  constructor(slices, tracks) {
    this.widths = new Float64Array(slices) // cm; the page draws them
    this.areas = new Float64Array(slices) // cm2: width times width, as if the tube was square
    this.tracks = TONGUE_AND_LIPS.map((name) => tracks[name])
    // The tongue bends the tube in six waves (q0 to q5, cm), less near the two ends.
    this.waves = Array.from({ length: slices }, (_, i) => {
      const u = ((i + 0.5) / slices - 0.08) / (0.99 - 0.08)
      const taper = u > 0 && u < 1 ? Math.min(1, 4 * u, 6 * (1 - u)) : 0
      return { taper, w: [1, 2, 3, 4, 5, 6].map((k) => Math.cos(k * Math.PI * u)) }
    })
  }
  // At time t. Places go from 0 (vocal folds) to 1 (lips). tip and body: how near the tongue is, 1 = it touches.
  areasAt(t) {
    const { widths, areas } = this
    const n = widths.length
    const now = this.tracks.map((track) => valueAt(track, t))
    const [q0, q1, q2, q3, q4, q5, lips, lipLength, tipPlace, tip, bodyPlace, body] = now
    for (let i = 0; i < n; i++) {
      const x = (i + 0.5) / n
      let d = 1.7 // cm, at rest
      if (x < 0.13) d = 0.5 + (x / 0.13) * 0.1 // the larynx is narrow
      else if (x < 0.18) d = 0.6 + ((x - 0.13) / 0.05) * 1.1
      const { taper, w } = this.waves[i]
      d += (q0 * w[0] + q1 * w[1] + q2 * w[2] + q3 * w[3] + q4 * w[4] + q5 * w[5]) * taper
      d = Math.max(0.08, d)
      if (body > 0) d *= Math.max(0, 1 - body * near(x, bodyPlace, 0.11))
      if (tip > 0) d *= Math.max(0, 1 - tip * near(x, tipPlace, 0.06))
      const inLips = Math.min(1, Math.max(0, (i + 1) / n - (1 - lipLength)) * n) // the part of this slice in the lips
      d = d * (1 - inLips) + Math.min(d, Math.max(0, lips)) * inLips
      widths[i] = d
      areas[i] = d * d + 2.5e-5
    }
    return areas
  }
}
// 1 at the place, 0 from `width` away.
const near = (x, place, width) => 1 - halfWave(Math.abs(x - place) / width)

// ---- The audio thread of the browser: it asks for 128 samples each 2.7 ms.
//
// Messages in:  { type: 'play', id, score, names, steps } with empty tracks; { type: 'piece', id, ... } to fill them;
//               { type: 'stop' }
// Messages out: { type: 'state', id, t, diam, velum, voicing }, { type: 'load', ms: time for one second of sound },
//               { type: 'ended', id }

const AHEAD = 5 // steps of 10 ms that must be here after the present one (the next pulse can be 25 ms away)

export class VoiceThread extends (globalThis.AudioWorkletProcessor || Object) {
  constructor() {
    super()
    this.now = null // { id, score, names, steps, ready: steps that are here, voice, stop }
    this.next = null
    this.loudness = 0 // 0 to 1: each sound fades in and out in 10 ms, so there is no click
    this.busy = this.made = this.sincePost = 0
    this.port.onmessage = ({ data }) => this[data.type](data)
  }
  play(message) {
    this.next = { ...message, ready: 0 }
    if (this.now) this.now.stop = true
  }
  stop() {
    this.next = null
    if (this.now) this.now.stop = true
  }
  piece({ id, from, count, rows, firstPulse, slack, level, weights }) {
    const p = [this.next, this.now].find((q) => q && q.id === id)
    if (!p) return
    const { tracks, pulses } = p.score
    p.names.forEach((name, j) => tracks[name].set(rows.subarray(j * count, (j + 1) * count), from))
    pulses.slack.set(slack, firstPulse)
    pulses.level.set(level, firstPulse)
    pulses.weights.set(weights, 5 * firstPulse)
    p.ready = from + count
  }

  process(_, [[out]]) {
    if (!out) return true
    if (!this.now && this.next && this.next.ready >= Math.min(this.next.steps, 2 * AHEAD)) {
      this.now = this.next
      this.next = null
      this.loudness = 0
    }
    if (this.now) this.render(this.now, out)
    return true
  }
  render(p, out) {
    const began = clock()
    const voice = (p.voice ||= new Voice(sampleRate, p.score))
    const t = voice.sample / sampleRate
    const ended = t >= voice.end
    // When the page is too slow, the voice waits in silence.
    const late = !ended && p.ready < p.steps && t + out.length / sampleRate + AHEAD * STEP > p.ready * STEP
    if (late && !p.stop) return
    if (!ended && !late) for (let i = 0; i < out.length; i++) out[i] = nextSample(voice)
    const fade = (p.stop || voice.end - voice.sample / sampleRate < 0.012 ? -1 : 1) / (0.01 * sampleRate)
    for (let i = 0; i < out.length; i++) {
      this.loudness = Math.max(0, Math.min(1, this.loudness + fade))
      out[i] *= this.loudness
    }
    if (ended || (p.stop && (late || this.loudness === 0))) {
      this.port.postMessage({ type: 'ended', id: p.id })
      this.now = null
    }
    this.report(p.id, voice, clock() - began, out.length)
  }
  // What the page shows: the shape of the mouth 30 times in a second, the work of this thread each second.
  report(id, voice, ms, samples) {
    this.busy += ms
    this.made += samples
    if (this.made >= sampleRate) {
      this.port.postMessage({ type: 'load', ms: this.busy })
      this.busy = this.made = 0
    }
    this.sincePost += samples
    if (this.sincePost < sampleRate / 30) return
    this.sincePost = 0
    const t = voice.sample / sampleRate
    const velum = Math.sqrt(valueAt(voice.score.tracks.velum, t) / 1.2) // 0 = the nose is shut, 1 = open
    const diam = Float32Array.from(voice.mouth.widths)
    this.port.postMessage({ type: 'state', id, t, diam, velum, voicing: voice.folds.voiced })
  }
}
const clock = () => (globalThis.performance || Date).now()

if (globalThis.registerProcessor) registerProcessor('geckospeach', VoiceThread)
