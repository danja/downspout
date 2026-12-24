// Geckospeach: text to speech in the browser, without recordings and without a library. This file runs on the page.
//
//   import { Geckospeach } from './geckospeach.js'
//   button.onclick = async () => {
//     const context = new AudioContext({ sampleRate: 48000 }) // inside the tap: else the phone stays silent
//     const voice = await Geckospeach.create({ context })
//     await voice.play(voice.score('Hello there. How are you?'))
//   }
//
// The way of a text through this file:
//   1. The voice        play and stop; it sends the numbers to the audio thread
//   2. Words            "$5" -> five dollars -> F AY V  D AA L ER Z
//   3. Times and pitch  how long each sound is, and the melody
//   4. The plan         by rules: where the lips and the tongue go
//   5. The network      corrects the plan: 29 values for each 10 ms
//   6. Filters          the fixed colours of this voice
// The sound itself comes from geckospeach-core.js: a tube with two waves in it. Start to read there.
//
// The voice is one man, "man 3". data/man3.json and man3.bin hold his numbers. The network learned from recordings of
// four speakers of CMU ARCTIC (free licence); he is a mix of them. Rhythm and melody come from one of the four (bdl),
// the ends of questions from measurements of many readers (LibriTTS, CC BY 4.0).
// data/words.txt is the CMU Pronouncing Dictionary. Tests: tools/compact-check.mjs. Older voices: src/.

const STEP = 0.01 // s, one step of the network
const FIRST = 30 // steps in the first piece
const PIECE = 10 // steps in each other piece
const SPARE = 20 // pieces that a slow page must have ready before the sound starts
const BUFFER = 4 // s of numbers ahead of the sound

export class Geckospeach {
  // The files, before the first tap. base: address of the folder data/.
  static preload(base = new URL('data/', import.meta.url)) {
    const key = String(base)
    if (!files[key]) {
      const get = async (name, as) => {
        const answer = await fetch(new URL(name + version, new URL(base, location.href)))
        if (!answer.ok) throw new Error(name + ': ' + answer.status)
        return answer[as]()
      }
      files[key] = Promise.all([get('man3.json', 'text'), get('man3.bin', 'arrayBuffer'), get('words.txt', 'text')])
        .then(([json, weights, dictionary]) => new Speaker(json, weights, dictionary))
      files[key].catch(() => delete files[key]) // the next call tries again
      fetch(CORE).catch(() => {}) // so that the browser has it; create() gives it to the audio thread
    }
    return files[key]
  }

  // context: an AudioContext that the caller made and started in a tap. rate 1.3 and pitch 0.8 are the voice of the
  // page. Rate 1 is the speed of the man of the recordings; pitch 1 is this voice's own, 11 % lower than his.
  static async create({ context, rate = 1.3, pitch = 0.8, base, destination = context.destination }) {
    const [speaker] = await Promise.all([Geckospeach.preload(base), context.audioWorklet.addModule(CORE)])
    return new Geckospeach(speaker, context, destination, rate, pitch)
  }
  constructor(speaker, ctx, destination, rate, pitch) {
    Object.assign(this, { speaker, ctx, rate, pitch })
    // 30 times in a second: (state) => {}, state = { t, diam (cm, throat to lips), velum, voicing, f0 (Hz), label }
    this.onstate = null
    this.load = 0 // work of the audio thread: 1 = all of its time
    this.playing = null
    this.count = 0
    this.node = new AudioWorkletNode(ctx, 'geckospeach', { numberOfInputs: 0, outputChannelCount: [1] })
    this.node.port.onmessage = ({ data }) => this.message(data)
    this.node.onprocessorerror = () => {
      this.fault = new Error('the audio thread stopped')
      this.finish(this.fault)
    }
    this.output = new GainNode(ctx, { gain: 1.12 })
    const limiter = new DynamicsCompressorNode(ctx, { threshold: -3, knee: 0, ratio: 20, attack: 0.002, release: 0.1 })
    this.node.connect(this.output).connect(limiter).connect(destination)
  }

  // Text -> { duration (s), segments: [{ p: the sound, t0, t1 (s) }], ... } for play().
  // The same text always gives the same score.
  score(text, { rate = this.rate, pitch = this.pitch } = {}) {
    return this.speaker.score(text, rate, pitch)
  }

  // Ends with the sound, or at stop(). An error if the audio thread stops: then a new Geckospeach is necessary.
  play(score) {
    if (this.fault) return Promise.reject(this.fault)
    if (this.ctx.state !== 'running') this.ctx.resume()
    this.stop()
    if (!score.sentences?.length) return Promise.resolve()
    const tracks = new Tracks(this.speaker, score, this.ctx.sampleRate)
    const p = (this.playing = { id: ++this.count, score, t: 0, period: 0 })
    const ended = new Promise((done, fail) => Object.assign(p, { done, fail }))
    const send = (piece) => {
      if (!piece) return
      const buffers = [piece.rows, piece.slack, piece.level, piece.weights].map((a) => a.buffer)
      this.node.port.postMessage({ type: 'piece', id: p.id, ...piece }, buffers)
    }
    const { names } = tracks
    this.node.port.postMessage({ type: 'play', id: p.id, score: tracks.empty(), names, steps: score.steps })
    // The sound starts after the first two pieces. The second one is longer on a slow page.
    const began = performance.now()
    const first = tracks.next(FIRST)
    const work = ((performance.now() - began) * PIECE) / FIRST // ms for one piece
    const second = tracks.next(Math.min(200, Math.ceil((SPARE * work) / 10)))
    send(first)
    send(second)
    // The other pieces with a rest between them, so the page stays quick. By messages, because the timers of a hidden
    // page are slow.
    const { port1, port2 } = new MessageChannel()
    port1.onmessage = () => {
      if (this.playing !== p) return port1.close()
      if (tracks.done * STEP > p.t + BUFFER) return void (this.wake = () => port2.postMessage(0))
      const piece = tracks.next(PIECE)
      send(piece)
      if (piece) port2.postMessage(0)
      else port1.close()
    }
    port2.postMessage(0)
    return ended
  }
  stop() {
    this.node.port.postMessage({ type: 'stop' })
    this.finish()
  }
  finish(fault) {
    const p = this.playing
    this.playing = null
    this.goOn()
    if (fault) p?.fail(fault)
    else p?.done()
  }
  goOn() {
    const wake = this.wake
    this.wake = null
    wake?.()
  }
  message(m) {
    const p = this.playing
    if (m.type === 'load') this.load = m.ms / 1000
    if (!p || m.id !== p.id) return
    if (m.type === 'ended') return this.finish()
    p.t = m.t
    this.goOn()
    const { closings, segments } = p.score
    while (p.period + 2 < closings.length && closings[p.period + 1] <= m.t) p.period++
    const f0 = 1 / (closings[p.period + 1] - closings[p.period])
    const label = segments.find((s) => m.t >= s.t0 && m.t < s.t1)?.p || ''
    this.onstate?.({ ...m, f0, label })
  }
}
const version = new URL(import.meta.url).search // geckospeach.js?v=2 also loads the other files with ?v=2
const CORE = new URL('geckospeach-core.js' + version, import.meta.url)
const files = {}

// All that the voice knows: the numbers of the man and the dictionary. Text -> score. It needs no browser.
export class Speaker {
  constructor(json, weights, dictionary) {
    // In the JSON file a matrix is { from, rows, cols, scale }; its values are signed bytes in the other file.
    const numbers = JSON.parse(json, (key, v) => {
      if (v?.from === undefined) return v
      const { from, rows, cols, scale } = v
      const q = new Int8Array(weights, from, rows * cols)
      const scaleOf = (i) => (!scale ? 1 : scale.length === rows ? scale[(i / cols) | 0] : scale[i % cols])
      return { ...v, values: Float64Array.from(q, (x, i) => x * scaleOf(i)) }
    })
    Object.assign(this, numbers) // voice, mouth, vowels, timing, releases
    this.dictionary = new Dictionary(dictionary)
    this.timer = new Timer(numbers.timing)
    this.filters = {}
  }
  score(text, rate, pitch) {
    const phrases = readText(text, this.dictionary)
    const sentences = []
    const segments = []
    const closings = [] // of the vocal folds, s
    let duration = 0
    let at = 0 // start of the sentence, in steps
    while (phrases.length) {
      const last = phrases.findIndex((p) => p.end !== ',')
      const part = phrases.splice(0, last < 0 ? phrases.length : last + 1)
      const words = part.flatMap((p) => p.words.map((w, i) => ({ ...w, end: i === p.words.length - 1 ? p.end : '' })))
      const said = this.timer.say(words, 1 / rate, 12 * Math.log2(pitch * this.mouth.pitch))
      const start = at * STEP
      // Between two sentences the pulses go on; the voice is silent there.
      const next = closings.length ? start + said.closings[0] - 0.004 : 0
      for (let t = closings.at(-1) + 0.01; t < next; t += 0.01) closings.push(t)
      for (const t of said.closings) if (start + t > (closings.at(-1) ?? -1) + 0.002) closings.push(start + t)
      sentences.push({ at, ...said, plan: planned(this.vowels, said.phrases, said.phones) })
      for (const s of said.phones) segments.push({ ...s, t0: start + s.t0, t1: start + s.t1 })
      duration = start + said.duration
      at += Math.round((said.phones.at(-1).t1 + 0.45 - said.phones[0].t0) / STEP) // 0.45 s between two sentences
    }
    return { duration, segments, closings, sentences, steps: sentences.length && Math.ceil(duration * 100) + 2 }
  }
}

const clip = (x, low, high) => Math.min(high, Math.max(low, x))
const sum = (list) => list.reduce((a, b) => a + b, 0)
const setOf = (text) => new Set(text.split(' '))
const VOWELS = setOf('AA AE AH AO AW AY EH ER EY IH IY OW OY UH UW')

// ==== 2. Words ====

// The dictionary is one long text in the order of the alphabet: "cat K AE1 T +s". A number after a vowel is its stress.
export class Dictionary {
  constructor(text) {
    this.text = text
  }
  line(word) {
    let from = 0
    let to = this.text.length
    while (from < to) {
      const start = this.text.lastIndexOf('\n', ((from + to) >> 1) - 1) + 1 // a line near the middle
      const stop = this.text.indexOf('\n', start)
      const line = this.text.slice(start, stop)
      const found = line.slice(0, line.indexOf(' '))
      if (found === word) return line.slice(found.length + 1)
      if (found < word) from = stop + 1
      else to = start
    }
    return ''
  }
  // The sounds of a word, or '' for a word that is not here. "a / b": the noun and the verb.
  sounds(word) {
    const own = this.line(word)
    if (own) return own.split(' +')[0]
    for (const e of ENDINGS) {
      const [base, ...endings] = word.endsWith(e) ? this.line(word.slice(0, -e.length)).split(' +') : []
      if (endings?.includes(e)) return addEnding(base, e)
    }
    return ''
  }
}
export const ENDINGS = ["er's", 'ness', 'ers', 'ing', 'man', "'s", "s'", 'es', 'ed', 'er', 'rs', 'ly', 's', 'd', 'r']
export function addEnding(sounds, ending) {
  const last = sounds.split(' ').pop().replace(/\d/, '')
  const quiet = /^(P|T|K|F|TH|S|SH|CH|HH)$/.test(last) // no voice: "cats" ends with S, "dogs" with Z
  if (/^('s|s'|es|s)$/.test(ending)) return sounds + (/^(S|Z|SH|ZH|CH|JH)$/.test(last) ? ' IH Z' : quiet ? ' S' : ' Z')
  if (/^e?d$/.test(ending)) return sounds + (/^[TD]$/.test(last) ? ' IH D' : quiet ? ' T' : ' D')
  const others = { ing: ' IH NG', ly: ' L IY', ness: ' N AH S', man: ' M AH N', er: ' ER', r: ' ER' }
  return sounds + (others[ending] || ' ER Z')
}
const phonesOf = (sounds) => sounds.split(' ').map((s) => {
  const p = s.replace(/\d/, '')
  return { p, stress: VOWELS.has(p) ? +s.slice(p.length) : null }
})

// Text -> [{ words: [{ text, phones: [{ p, stress }], func }], end: ',' or '.' or '?' or '!' }]. func: a small word.
export function readText(text, dictionary) {
  const phrases = []
  let words = []
  const close = (mark) => {
    if (words.length) phrases.push({ words: inContext(words), end: /[;:]/.test(mark) ? ',' : mark })
    words = []
  }
  for (const piece of spoken(text, dictionary).match(/[A-Za-z']+|[.,;:!?]/g) || []) {
    if (/[.,;:!?]/.test(piece)) close(piece)
    const word = piece.replace(/^'+|'+$/g, '')
    const lower = word.toLowerCase()
    if (!/[a-z]/.test(lower)) continue
    const known = dictionary.sounds(lower)
    const sounds = known || byLetters(lower)
    if (sounds) words.push({ text: word, lower, sounds, known: !!known, func: SMALL_WORDS.has(lower) })
  }
  close('.')
  return phrases
}
const SMALL_WORDS = setOf('a an the and or but if of to in on at by for with from as is am are was were be been being it ' +
  'its this that these those he she they we you i me him her them us my your his our their not no do does did have has ' +
  'had will would can could shall should may might must so than then there here what which who whom whose when where why ' +
  'how some all any each up out over into')

// A word that is not in the dictionary: by its letters, the longest group first. The first vowel gets the stress.
const LETTERS = Object.entries({
  tion: 'SH AH0 N', sion: 'ZH AH0 N', ough: 'AO', augh: 'AO', igh: 'AY', tch: 'CH', dge: 'JH', sh: 'SH', th: 'TH',
  ph: 'F', wh: 'W', ng: 'NG', qu: 'K W', kn: 'N', wr: 'R', ee: 'IY', ea: 'IY', oo: 'UW', ou: 'AW', ow: 'OW', ai: 'EY',
  ay: 'EY', oi: 'OY', oy: 'OY', au: 'AO', aw: 'AO', ie: 'IY', ei: 'EY', ey: 'IY', ue: 'UW', ew: 'UW', oa: 'OW',
  ar: 'AA R', er: 'ER', ir: 'ER', ur: 'ER', or: 'AO R', b: 'B', d: 'D', f: 'F', h: 'HH', j: 'JH', k: 'K', l: 'L',
  m: 'M', n: 'N', p: 'P', r: 'R', s: 'S', t: 'T', v: 'V', w: 'W', x: 'K S', z: 'Z',
})
const SHORT_VOWEL = { a: 'AE', e: 'EH', i: 'IH', o: 'AA', u: 'AH', y: 'IH' }
const LONG_VOWEL = { a: 'EY', e: 'IY', i: 'AY', o: 'OW', u: 'UW', y: 'AY' }
function byLetters(word) {
  const w = word.replace(/[^a-z]/g, '')
  const silentE = w.length > 2 && /[^aeiouy]e$/.test(w)
  const end = w.length - silentE
  const out = []
  for (let i = 0; i < end; ) {
    const c = w[i]
    const next = w[i + 1] || ''
    const [group, sounds] = LETTERS.find(([g]) => w.startsWith(g, i) && i + g.length <= end) || [c]
    if (c === 'c') out.push(/^[eiy]?$/.test(next) ? 'S' : 'K')
    else if (c === 'g') out.push(/^[ei]?$/.test(next) ? 'JH' : 'G')
    else if (sounds) out.push(...sounds.split(' '))
    else if (c === 'y' && i === 0) out.push('Y')
    else if (c === 'y' && i === end - 1) out.push('IY')
    else if (c !== 'q') out.push((silentE && i === end - 2 ? LONG_VOWEL : SHORT_VOWEL)[c]) // "made", "mad"
    i += group.length
    if (group.length === 1 && w[i] === c && (c === 'g' || sounds)) i++ // "tt" is one sound
  }
  const first = out.findIndex((p) => VOWELS.has(p))
  if (first >= 0) out[first] += '1'
  return out.join(' ')
}

// Some words change with the words beside them. By simple rules, so it is not always right.
const BEFORE_VERB = setOf("to will would can could shall should may might must do does did don't doesn't didn't won't " +
  "can't couldn't wouldn't shouldn't i we you they please let's i'll we'll you'll they'll he'll she'll")
const BEFORE_NOUN = setOf('a an the this that these those my your his her its our their some any no every each of in on ' +
  'at by for with from into about without under over is was are were be been being am very so too more most quite')
const OBJECT = setOf('the a an it them him her me us this that these those my your his our their')
const HAVE_OR_BE = setOf("have has had having was were been be is are being am i've we've you've they've widely well")
const LIVE_THING = setOf('music show broadcast wire coverage stream audience bait ammunition')
const LEAD_THING = setOf('pipe pipes paint pencil pencils poisoning weight weights shot')
const TEAR_WAY = setOf('up down apart off open into out through it them')

// The same letters, two words: (word before, word after, first word of the phrase) -> sounds
const verbHere = (before, first) => BEFORE_VERB.has(before) || first
const TWO_WORDS = new Map(Object.entries({
  read: (before, after, first) => (verbHere(before, first) ? 'R IY1 D' : 'R EH1 D'), // "Read this", "I read it"
  live: (before, after) =>
    /^(a|an|the|is|are|was|were|be|very)$/.test(before) || LIVE_THING.has(after) ? 'L AY1 V' : 'L IH1 V',
  lead: (before, after) => (before === 'of' || LEAD_THING.has(after) ? 'L EH1 D' : 'L IY1 D'),
  wind: (before, after, first) =>
    verbHere(before, first) && (OBJECT.has(after) || after === 'up') ? 'W AY1 N D' : 'W IH1 N D',
  tear: (before, after, first) => (verbHere(before, first) || TEAR_WAY.has(after) ? 'T EH1 R' : 'T IH1 R'),
  close: (before, after, first) => {
    if (/^(to|by)$/.test(after) || /^(is|are|was|were|be|very|so|too|quite|more|most)$/.test(before)) return 'K L OW1 S'
    return verbHere(before, first) || OBJECT.has(after) || before === 'the' ? 'K L OW1 Z' : 'K L OW1 S'
  },
  use: (before) => (BEFORE_NOUN.has(before) && !HAVE_OR_BE.has(before) ? 'Y UW1 S' : 'Y UW1 Z'),
}))

// Small words get weak in running speech (Roach, English Phonetics and Phonology, 2009, chapter 12):
// [sounds, or [before a consonant, before a vowel], optional: only when this is true for (word after, place)]
const isPerfect = (after) => /(ed|en|wn|ne)$/.test(after) || PERFECT.has(after)
const PERFECT = setOf('been got made said come become run put had left lost found heard kept told sent brought bought ' +
  'thought taught caught sold built held won read cut set let hit not never just already always also ever')
const isSubject = (after) => /^(i|you|we|they|he|she|not)$/.test(after)
const CLAUSE = setOf('the a an he she it they we i you there his her my our their this these those some no')
const EXISTS = setOf('is are was were will would can could may might must should has have had seems seem be')
const WEAK = new Map(Object.entries({
  a: ['AH'], an: ['AH N'], the: [['DH AH', 'DH IY']], but: ['B AH T'], than: ['DH AH N'], his: ['HH IH Z'],
  him: ['HH IH M'], them: ['DH AH M'], us: ['AH S'], at: ['AH T'], from: ['F R AH M'], of: ['AH V'], as: ['AH Z'],
  can: ['K AH N'], could: ['K AH D'], shall: ['SH AH L'], should: ['SH AH D'], must: [['M AH S', 'M AH S T']],
  am: ['AH M'], was: ['W AH Z'],
  that: ['DH AH T', (after, i) => i > 0 && CLAUSE.has(after)],
  there: ['DH ER', (after) => EXISTS.has(after)],
  some: ['S AH M', (after, i) => i > 0 && !/^(of|one|more|other|others)$/.test(after)],
  have: ['HH AH V', isPerfect], has: ['HH AH Z', isPerfect], had: ['HH AH D', isPerfect],
  do: [['D AH', 'D UW'], isSubject], does: ['D AH Z', isSubject],
}))

// The words of one phrase with their final sounds.
function inContext(words) {
  words.forEach((w, i) => {
    if (!w.known) return
    const before = words[i - 1]?.lower || ''
    const after = words[i + 1]?.lower || ''
    const [noun, verb] = w.sounds.split(' / ')
    if (TWO_WORDS.has(w.lower)) w.sounds = TWO_WORDS.get(w.lower)(before, after, i === 0)
    else if (verb) {
      let isVerb = OBJECT.has(after) && i > 0
      if (BEFORE_NOUN.has(before)) isVerb = w.lower === 'content' && HAVE_OR_BE.has(before) // "I am content"
      if (BEFORE_VERB.has(before)) isVerb = true
      w.sounds = isVerb ? verb : noun
    }
  })
  words.forEach((w, i) => {
    const after = words[i + 1]
    if (!WEAK.has(w.lower) || !after) return // the last word of a phrase is strong
    const [sounds, only] = WEAK.get(w.lower)
    if (w.text.length > 1 && w.text === w.text.toUpperCase()) return // "it WAS"
    if (/^(a|an|the)$/.test(words[i - 1]?.lower) || /^(and|or)$/.test(after.lower)) return // "a can", "to and from"
    if (only && !only(after.lower, i)) return
    w.sounds = Array.isArray(sounds) ? sounds[+VOWELS.has(after.sounds.split(' ')[0].replace(/\d/, ''))] : sounds
  })
  return words.map(({ text, sounds, func }) => ({ text, phones: phonesOf(sounds), func }))
}

// Written text -> the words that a person says: "Dr. Lee paid $2.50." -> "Doctor Lee paid two dollars and fifty cents."
export function spoken(text, dictionary) {
  let t = ' ' + text.normalize('NFD').replace(/[\u0300-\u036f]/g, '') + ' ' // no accents
  t = t.replace(/ß/g, 'ss').replace(/[æÆ]/g, 'ae').replace(/[øØ]/g, 'o').replace(/[‘’`]/g, "'")
  t = sayNumbers(t).replace(/[“”«»"]/g, ' ').replace(/…/g, '. ')
  // An empty line ends a sentence; brackets and dashes make a short pause.
  t = t.replace(/\r/g, '').replace(/([^\s.,;:!?])[ \t]*\n[ \t]*\n/g, '$1. ').replace(/\s+/g, ' ')
  t = t.replace(/\s*[()[\]{}]\s*/g, ', ').replace(/\s*[–—]+\s*|\s-+\s/g, ', ')
  // The point of a short form is not the end of a sentence.
  for (const [short, long] of Object.entries(SHORT_FORMS)) {
    const form = new RegExp(`(?<![A-Za-z])${short.replace(/\./g, '\\.')}(?=(\\s+[A-Z]|\\s*$)?)`, 'gi')
    t = t.replace(form, (m, end) => long + (end !== undefined && short === 'etc.' ? '.' : ''))
  }
  t = t.replace(/\b([A-Z][A-Za-z]*)\.(?=\s+[A-Z])/g, (m, a) => TITLES.get(a.toLowerCase()) || m)
  t = t.replace(/\b(Dr|Mr|Mrs|Ms|Prof)(?=\s+[A-Z])/g, (m) => TITLES.get(m.toLowerCase()))
  t = t.replace(/([a-z]\s+)St\./g, '$1Street')
  // The first letter of a name, "J. Smith"; not the M of "seven P M." from a time.
  const letter = (c) => (c === 'A' ? 'ay' : c)
  t = t.replace(/\b([A-HJ-Z])\.(?=\s+[A-Z](?:\.|[a-z]))/g, (m, a, i, all) =>
    /\d/.test(text) && /\b(P|ay) $/.test(all.slice(0, i)) ? m : letter(a))
  t = t.replace(/&/g, ' and ').replace(/\s\+\s/g, ' plus ').replace(/\s=\s/g, ' equals ')
  t = t.replace(/(\S)@(\S)/g, '$1 at $2')
  // U.S., BBC: letter by letter, if it is not a word in capitals.
  const spell = (s) => [...s.toUpperCase()].map(letter).join(' ')
  t = t.replace(/\b(?:[A-Za-z]\.){2,}(?=(\s+[A-Z]|\s*$)?)/g, (m, end) =>
    spell(m.replace(/\./g, '')) + (end !== undefined && !/^\s+[A-Z]/.test(end) ? '.' : ''))
  t = t.replace(/\b[A-Z]{2,5}\b/g, (m) =>
    dictionary.sounds(m.toLowerCase()) && !/^(US|UK|EU|TV|PC|ID|AI|GP|MP)$/.test(m) ? m : spell(m))
  return t.replace(/\s+([.,;:!?])/g, '$1').replace(/([,;:])(?:\s*,)+/g, '$1').replace(/,(\s*[.!?])/g, '$1').trim()
}
const TITLES = new Map(Object.entries({
  dr: 'Doctor', mr: 'Mister', mrs: 'Missus', ms: 'Miz', prof: 'Professor', sr: 'Senior', jr: 'Junior', st: 'Saint',
  capt: 'Captain', lt: 'Lieutenant', sgt: 'Sergeant', rev: 'Reverend', gen: 'General', hon: 'Honourable',
}))
const SHORT_FORMS = {
  'e.g.': 'for example', 'i.e.': 'that is', 'etc.': 'etcetera', 'vs.': 'versus', 'approx.': 'approximately',
  'dept.': 'department', 'ave.': 'avenue', 'blvd.': 'boulevard', 'rd.': 'road',
}

// ---- Numbers

const ONES = ('zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen ' +
  'seventeen eighteen nineteen').split(' ')
const TENS = '- - twenty thirty forty fifty sixty seventy eighty ninety'.split(' ')
const digits = (s) => [...s].map((d) => ONES[d]).join(' ')

// "1,234" -> one thousand two hundred and thirty four. A very long number: digit by digit.
function whole(s) {
  const n = String(s).replace(/,/g, '')
  if (n.length > (n === String(s) ? 9 : 15)) return digits(n)
  const under100 = (x) => (x < 20 ? ONES[x] : TENS[(x / 10) | 0] + (x % 10 ? ' ' + ONES[x % 10] : ''))
  const under1000 = (x) =>
    x < 100 ? under100(x) : `${ONES[(x / 100) | 0]} hundred${x % 100 ? ' and ' + under100(x % 100) : ''}`
  let rest = +n
  const out = []
  for (const [size, name] of [[1e12, 'trillion'], [1e9, 'billion'], [1e6, 'million'], [1e3, 'thousand']]) {
    if (rest >= size) out.push(under1000(Math.floor(rest / size)), name)
    rest %= size
  }
  if (rest || !out.length) out.push(under1000(rest))
  return out.join(' ')
}
function decimal(s) {
  const [a, b] = s.split('.')
  return (a ? whole(a) : 'zero') + (b ? ' point ' + digits(b) : '')
}
const plural = (s) => (s + 's').replace(/ys$/, 'ies').replace(/xs$/, 'xes')
const ORDINAL = {
  one: 'first', two: 'second', three: 'third', five: 'fifth', eight: 'eighth', nine: 'ninth', twelve: 'twelfth',
}
const ordinal = (n) =>
  whole(n).replace(/[a-z]+$/, (last) => ORDINAL[last] || last.replace(/y$/, 'ie').replace(/t$/, '') + 'th')
function year(s) {
  const a = +s.slice(0, 2)
  const b = +s.slice(2)
  if ((a === 20 || a === 10) && b < 10) return whole(s)
  return whole(a) + ' ' + (b === 0 ? 'hundred' : b < 10 ? 'oh ' + ONES[b] : whole(b))
}

const MONTHS = 'January February March April May June July August September October November December'.split(' ')
const MONTH = MONTHS.join('|')
const SHORT_MONTH = 'Jan|Feb|Mar|Apr|Jun|Jul|Aug|Sept|Sep|Oct|Nov|Dec'
const month = (short) => MONTHS.find((m) => m.startsWith(short))
const isDay = (d) => +d >= 1 && +d <= 31
const MONEY = {
  $: ['dollar', 'dollars', 'cent', 'cents'], '£': ['pound', 'pounds', 'penny', 'pence'],
  '€': ['euro', 'euros', 'cent', 'cents'], '¥': ['yen', 'yen', 'sen', 'sen'],
}
const TIMES = { k: 'thousand', m: 'million', bn: 'billion', b: 'billion', tn: 'trillion' }
// "$2.50" is c = $, a = 2, b = .50; times: k, million ...; one: "a $5 note" has no plural.
function money(c, a = '0', b = '', times, one) {
  const [unit, units, part, parts] = MONEY[c]
  if (times) return `${decimal(a + b)} ${TIMES[times.toLowerCase()] || times.toLowerCase()} ${one ? unit : units}`
  if (b && b.length !== 3) return `${decimal(a + b)} ${units}`
  const cents = +b.slice(1)
  const small = cents ? `${whole(cents)} ${cents === 1 ? part : parts}` : ''
  const n = +a.replace(/,/g, '')
  if (!n && cents) return small
  return `${whole(a)} ${n === 1 || one ? unit : units}${small ? ' and ' + small : ''}`
}
const UNITS = {
  km: 'kilometre', cm: 'centimetre', mm: 'millimetre', m: 'metre', kg: 'kilogram', g: 'gram', mg: 'milligram',
  ml: 'millilitre', l: 'litre', lb: 'pound', lbs: 'pound', oz: 'ounce', mb: 'megabyte', gb: 'gigabyte', kb: 'kilobyte',
  hr: 'hour', hrs: 'hour', min: 'minute', mins: 'minute', sec: 'second', secs: 'second',
}
const UNITS_WITHOUT_S = {
  'km/h': 'kilometres per hour', 'm/s': 'metres per second', mph: 'miles per hour', ft: 'feet',
  khz: 'kilohertz', hz: 'hertz',
}
const FRACTIONS = { '½': '1/2', '¼': '1/4', '¾': '3/4', '⅓': '1/3', '⅔': '2/3' }
const NUMBER = '\\d+(?:,\\d{3})*(?!\\d)'
// What makes a number of four digits a year, or not.
const BEFORE_YEAR = new RegExp('\\b(?:in|since|by|until|till|from|before|after|around|circa|of|during|year|years|early|' +
  `late|spring|summer|autumn|fall|winter|between|${MONTH})[\\s,(]*$`, 'i')
const COUNTED = new RegExp('^\\s?(?:percent|degrees|(?:kilo|centi|milli)?(?:metres?|grams?|litres?|hertz)|' +
  '(?:mega|giga|kilo)bytes?|miles|feet|pounds?|ounces?|hours?|minutes?|seconds?|people|men|women|children|dollars?|' +
  'euros?|yen|times|hundred|thousand|million|billion)\\b')
const NOT_PLURAL = setOf('was has his this its does goes says yes always perhaps sometimes besides across towards ' +
  'afterwards marks sees looks seems makes begins comes remains')

// Dates, times, money, ranges, fractions, units, years: the special forms first, then all other numbers.
export function sayNumbers(text) {
  if (!/[\d½¼¾⅓⅔]/.test(text)) return text
  let t = text
  const change = (form, to) => (t = t.replace(form, to))
  // The same, but the new words never touch a letter or a digit. undefined = no change.
  const say = (form, f) => change(form, (...m) => {
    const words = f(...m)
    if (words === undefined) return m[0]
    const [i, all] = m.slice(-2)
    const left = /[A-Za-z\d]/.test(all[i - 1] || '') && /^[A-Za-z\d]/.test(words)
    const right = /[A-Za-z\d]$/.test(words) && /[A-Za-z\d]/.test(all[i + m[0].length] || '')
    return (left ? ' ' : '') + words + (right ? ' ' : '')
  })
  const re = (source, flags = 'g') => new RegExp(source, flags)

  // 10 000, No. 5, #5, 3 Jan., ½, 5'10", between 5-6
  change(/(\d)[\u00a0\u2009\u202f](?=\d{3}(?!\d))/g, '$1,')
  change(/−/g, '-')
  change(/(?<![\d.,-])([1-9]\d{0,2})((?: \d{3})* 000)(?![\d,-]|[.]\d| \d)/g, (m, a, b) => a + b.replace(/ /g, ','))
  change(/\bNo\.\s*(?=\d)/g, 'number ')
  change(/#\s*(?=\d)/g, 'number ')
  change(re(`\\b(${SHORT_MONTH})\\b\\.?(?=\\s+\\d)`), (m, a) => month(a))
  change(re(`(\\d)\\s+(${SHORT_MONTH})\\b(?:\\.(?=\\s+[a-z\\d]))?`), (m, d, a) => `${d} ${month(a)}`)
  say(/(?:(\d)\s?)?([½¼¾⅓⅔])/g, (m, d, a) => (d ? d + ' ' : '') + FRACTIONS[a])
  say(/(?<![\d'])(\d)'\s?(\d{1,2})(?:"|''|”)/g, (m, a, b) => `${ONES[a]} foot ${whole(b)}`)
  change(/\b(between\s+[$£€]?\d[\d,.]*%?)\s?[-–—]\s?(?=[$£€]?\d[\d,.]*(?![\d-]))/gi, '$1 and ')

  // 2026-12-23, 7:05 p.m., 7-8 pm, 3:1
  say(/(?<![\d-])(1\d{3}|20\d\d)-(\d\d)-(\d\d)(?![\d-])/g, (m, y, a, d) =>
    MONTHS[a - 1] && isDay(d) ? `${MONTHS[a - 1]} ${ordinal(+d)}, ${year(y)}` : undefined)
  change(/(?<![\d.,:])(\d{1,2})\.([0-5]\d)(?=\s?[ap](?:\.m\.|m\b))/gi, '$1:$2')
  change(/(\d\s?[ap](?:\.m\.|m\b)|:\d\d)\s?[-–—]\s?(?=\d)/gi, '$1 to ')
  change(/(\d)\s?[-–—]\s?(?=\d{1,2}:\d\d)/g, '$1 to ')
  const HALF = '(?:\\s?([ap])(?:\\.m\\.|m\\b))'
  const half = (x, m, i, all) => {
    if (!x) return ''
    const ends = m.endsWith('.') && /^\s*($|[A-Z])/.test(all.slice(i + m.length)) // this point also ends the sentence
    return ` ${/a/i.test(x) ? 'ay' : 'P'} M${ends ? '.' : ''}`
  }
  const CLOCK = `(?<![\\d:.,])(\\d{1,2}):(\\d\\d)(?::(\\d\\d))?(?![\\d:])(?:${HALF}|\\s?o'clock\\b)?`
  say(re(CLOCK, 'gi'), (m, h, min, sec, x, i, all) => {
    let past = ' ' + (+min < 10 ? 'oh ' + ONES[+min] : whole(min))
    if (min === '00') past = x ? '' : sec || +h > 12 || +h === 0 ? ' hundred' : " o'clock"
    return whole(h) + past + (sec ? ` and ${whole(sec)} seconds` : '') + half(x, m, i, all)
  })
  say(re(`(\\d)${HALF}`, 'gi'), (m, d, x, i, all) => d + half(x, m, i, all))
  change(/(?<![\d:.,])(\d+):(?=\d+(?:,\d{3})*(?![\d:]))/g, '$1 to ')

  // US$5, 5$, $5-6, $2.5 million, 50p
  change(/(?<![\d.])\b(?:US|A|C|NZ)(?=\$\s?\d)/g, '')
  change(re(`(?<![$£€¥\\d.,])(${NUMBER}(?:\\.\\d+)?)\\s?([$£€¥])(?!\\s?\\d)`), '$2$1')
  change(/(\d(?:k|m|bn|b|tn)?)\s?[-–—]\s?(?=[$£€¥]\s?\.?\d)/gi, '$1 to ')
  change(/(^|[\s(])[-–]\s?(?=[$£€¥]\s?\.?\d)/g, '$1minus ')
  const TIMES_OR_NOT = '(?:(k|m|bn|b|tn)(?![a-z])|\\s+(thousand|million|billion|trillion)\\b)?'
  const FROM_TO = `([$£€¥])\\s?(${NUMBER}(?:\\.\\d+)?)\\s?[-–—]\\s?(${NUMBER})(\\.\\d+)?${TIMES_OR_NOT}`
  say(re(FROM_TO, 'gi'), (m, c, a, b, part, k, word) =>
    `${decimal(a)} to ${money(c, b, part, k || word)}`)
  const NOTE = '(?=([\\s-](?:bills?|notes?|coins?|tickets?|a)\\b)?)'
  say(re(`([$£€¥])\\s?(${NUMBER})?(\\.\\d+)?${TIMES_OR_NOT}${NOTE}`, 'gi'), (m, c, a, b, k, word, one) =>
    a || b ? money(c, a, b, k || word, one && !/^\sa/.test(one)) : undefined)
  say(/(?<![\d.,])(\d{1,2})p(?![a-z\d])/g, (m, a) => `${whole(a)} ${+a === 1 ? 'penny' : 'pence'}`)

  // 5%, 20 °C, telephone numbers, sums, ranges, signs
  change(/(\d)\s?%/g, '$1 percent')
  change(/\bpercent(?=[A-Za-z\d])/g, 'percent ')
  change(/(\d)\s?°\s?C\b/g, '$1 degrees celsius')
  change(/(\d)\s?°\s?F\b/g, '$1 degrees fahrenheit')
  change(/(\d)\s?°/g, '$1 degrees')
  say(/(?<![\d.,])\+?\d+(?:[ -]\d+)+(?![\d,]|\.\d)/g, (m) => {
    const isCode = /(^|[ -])0\d|^\+\d+[ -]|\d-\d+-\d/.test(m) || (/^\d{3}-\d{4}$/.test(m) && !/00$/.test(m))
    return isCode ? m.replace('+', '').split(/[ -]/).map(digits).join(', ') : undefined
  })
  change(/(\d)\s?[-–]\s?(?=\d+(?:\.\d+)?\s?=)/g, '$1 minus ')
  say(re(`\\b(${MONTH})\\s+(\\d{1,2})\\s?[-–—]\\s?(\\d{1,2})(?![\\d:.]\\d|\\d)`), (m, a, d, e) =>
    isDay(d) && isDay(e) ? `${a} ${ordinal(+d)} to ${ordinal(+e)}` : undefined)
  say(re(`(?<![\\d.,:])(\\d{1,2})\\s?[-–—]\\s?(\\d{1,2})\\s+(${MONTH})\\b`), (m, d, e, a) =>
    isDay(d) && isDay(e) ? `the ${ordinal(+d)} to ${ordinal(+e)} of ${a}` : undefined)
  say(/(?<![\d.,])(1\d{3}|20\d\d)\s?[-–—]\s?(\d{4}|\d\d)(?![\d,]|\.\d|s\b)/g, (m, a, b) => {
    if (b.length === 2) return +b > +a.slice(2) ? `${year(a)} to ${whole(b)}` : undefined
    return +b > +a && +b < 2100 ? `${year(a)} to ${year(b)}` : undefined
  })
  change(/(\d(?:st|nd|rd|th|s| percent)?)\s?[-–—]\s?(?=[\d.])/gi, '$1 to ')
  change(/(^|[\s(=])-(?=\.?\d)/g, '$1minus ')
  change(/(^|[\s(])\+(?=\.?\d)/g, '$1plus ')
  change(/[~≈]\s?(?=\d)/g, 'about ')
  change(/±\s?(?=\d)/g, ' plus or minus ')
  change(/(\d)\+(?![\d+])/g, '$1 plus')
  change(/\bplus(?=[A-Za-z])/g, 'plus ')
  change(/(\d)\s?&\s?(?=\d)/g, '$1 and ')
  change(/(\d)\s?\+\s?(?=\d)/g, '$1 plus ')
  change(/(\d)\s?=\s?(?=\d|minus)/g, '$1 equals ')
  change(/(\d)\s?×\s?(?=\d)/g, '$1 times ')
  change(/(\d)\s?÷\s?(?=\d)/g, '$1 divided by ')
  change(/(\d)\s?x\s?(?=\d)/g, '$1 by ')

  // 3/4, 1 1/2 (not 9/11 and 24/7), 007, 21st, May 5, 5 May
  say(/(?<![\d/.,])(?:(\d+)\s+)?(\d{1,2})\/(\d{1,2})(?![\d/]|[.,]\d)/g, (m, w, a, b) => {
    if (+a < 1 || +a >= +b || +b > 10) return undefined
    const part = +b === 2 ? 'half' : +b === 4 ? 'quarter' : ordinal(+b)
    return (w ? w + ' and ' : '') + (+a > 1 ? `${ONES[+a]} ${plural(part)}` : (w ? 'a ' : 'one ') + part)
  })
  change(/(\d)\/(?=\d)/g, '$1 ')
  say(/(?<![\d.,])0\d+(?!\d|[.,]\d)/g, digits)
  say(re(`(${NUMBER})(st|nd|rd|th)(?![A-Za-z])`, 'gi'), (m, n) => ordinal(n))
  const COUNTS = '\\s+(?:people|to|percent|degrees|[a-z]+s)\\b'
  say(re(`\\b(${MONTH})\\s+(\\d{1,2})(?![\\d:.,]\\d|\\d|${COUNTS})`), (m, a, d) =>
    isDay(d) ? `${a} ${ordinal(+d)}` : undefined)
  say(re(`(\\bthe\\s+)?(?<![\\d:.,])(\\d{1,2})\\s+(${MONTH})\\b`, 'gi'), (m, the, d, a) =>
    isDay(d) && /^[A-Z]/.test(a) ? `${the || 'the '}${ordinal(+d)} of ${a}` : undefined)

  // 5 m², 5 kg, 1990s, in 1984
  change(/(\d)\s?(km|cm|mm|m|ft)(?:²|\^2)/g, (m, d, u) => `${d} square ${u === 'ft' ? 'feet' : UNITS[u] + 's'}`)
  const ALL_UNITS = 'km\\/h|m\\/s|km|cm|mm|kg|mg|ml|mph|ft|lbs?|oz|khz|hz|mb|gb|kb|hrs?|mins?|secs?|m|g|l'
  say(re(`(${NUMBER}(?:\\.\\d+)?)\\s?(${ALL_UNITS})(?![A-Za-z\\d'])`, 'gi'), (m, n, u) => {
    if (/^[A-Z]$/.test(u)) return undefined // "5 M"
    const [unit, fixed] = [UNITS[u.toLowerCase()], UNITS_WITHOUT_S[u.toLowerCase()]]
    return `${n} ${fixed ? (n === '1' ? fixed.replace(/^feet$/, 'foot') : fixed) : unit + (n === '1' ? '' : 's')}`
  })
  say(/(?<![\d.,])(1\d{3}|20\d\d)'?s(?![A-Za-z])/g, (m, y) => plural(year(y)))
  say(/(?<![\d.,])(1\d{3}|20\d\d)(?!\d|[.,]\d)/g, (m, y, i, all) => {
    const after = all.slice(i + 4)
    const known = BEFORE_YEAR.test(all.slice(Math.max(0, i - 24), i))
    if (COUNTED.test(after) || (y < 1100 && !known)) return undefined
    const things = /^\s([a-z]{3,}s)\b/.exec(after) // "1984 trees"
    return !known && things && !NOT_PLURAL.has(things[1]) ? undefined : year(y)
  })

  // All other numbers
  change(/(^|[^\d.,])\.(?=\d)/g, '$1 point ')
  change(/\bpoint (\d+)/g, (m, d) => 'point ' + digits(d))
  say(re(`${NUMBER}\\.\\d+(?:\\.\\d+)*`), (m) => {
    const parts = m.split('.') // 1.2.3
    return parts.length > 2 ? parts.map(whole).join(' point ') : decimal(m)
  })
  say(/(?<!\d)(\d{1,3}(?:,\d{3})+|\d+)'?s(?![A-Za-z])/g, (m, n) => plural(whole(n)))
  say(/\d{1,3}(?:,\d{3})+(?!\d)/g, (m) => whole(m))
  say(/\d+/g, (m) => whole(m))
  return t
}

// ==== 3. Times and pitch ====
//
// Small networks give the usual pauses, lengths and pitch for a text. But the usual is flat. So the melody also takes
// the small deviations of a real sentence of this man with the same pattern of stress (the examples), and each consonant
// takes the small dip of the pitch of a real one.

const GROUPS = [
  'AA AE AO AW AY EY IY OW OY UW ER', 'AW AY EY OW OY', 'AA AE AO AW AY', 'IY IH UW UH', 'P B T D K G DX',
  'F V TH DH S Z SH ZH HH', 'CH JH', 'M N NG', 'W Y L R', 'B D G DX V DH Z ZH JH M N NG L R W Y', 'S Z SH ZH CH JH',
  'P T K', 'T D S Z N L DX',
].map(setOf)
const LONG_VOWELS = GROUPS[0]
const PHONES = [...VOWELS, ...'B CH D DH DX F G HH JH K L M N NG P R S SH T TH V W Y Z ZH'.split(' ')]
const VOICED = new Set([...VOWELS, ...GROUPS[9]])
// Sounds that can start a syllable together.
const ONSETS = new Set(('P L,P R,P Y,B L,B R,B Y,T R,T W,D R,D W,K L,K R,K W,K Y,G L,G R,G W,F L,F R,F Y,V Y,TH R,TH W,' +
  'SH R,S L,S W,S P,S T,S K,S M,S N,S P L,S P R,S T R,S K R,S K W,S K Y,M Y,N Y,HH Y,HH W,S F,D Y,T Y').split(','))
const KINDS_OF_WORDS = [
  'the a an this that these those my your his her its our their no every some any each all another',
  'of in on at to for with from by into over under through about after before between upon against without toward ' +
    'towards along across behind beyond among down up out off',
  'i you he she it we they me him us them himself herself itself myself themselves one there',
  'is was are were be been being am have has had do does did will would can could shall should may might must',
  'and or but nor',
  'if when that as than because while though where which who what how until since so',
  'not never no nothing',
].map(setOf)

// The pitch has four points in a syllable, from the start of its vowel to the end of a L, R, M or N after it.
const RIME = [0.04, 0.35, 0.65, 0.96]
const LONGEST = 18 // syllables between two pauses; longer: a pause at the best place
const LONGEST_WITHOUT_MARK = 24

const one = (test) => (test ? 1 : 0)
const cap = (v, most) => Math.min(v, most) / most
const isStrong = (word) => !word.func
const wordKind = (word) => {
  const t = word.text.toLowerCase()
  const o = KINDS_OF_WORDS.map((set) => one(set.has(t)))
  if (/n't$/.test(t)) o[6] = 1
  const strong = isStrong(word)
  return [...o, one(/'(s|re|m|ll|ve|d)$/.test(t)), one(strong && /ly$/.test(t)), one(strong && /ing$/.test(t)),
    one(strong && /ed$/.test(t)), one(strong)]
}
const NO_WORD = new Array(12).fill(0)
const groupsOf = (p) => [one(!p), ...GROUPS.map((g) => one(g.has(p)))]
const phoneCode = (p) => PHONES.map((q) => one(q === p))
const syllableCount = (word) => Math.max(1, word.phones.filter((q) => VOWELS.has(q.p)).length)

// One layer of a network: each output is the sum of all inputs with their weights.
function layer({ rows, cols, values, bias }, inputs) {
  const x = Float64Array.from(inputs) // much faster than a plain list
  const out = new Float64Array(rows)
  for (let r = 0, k = 0; r < rows; r++) {
    let s = 0
    for (let c = 0; c < cols; c++, k++) s += x[c] * values[k]
    out[r] = s + bias[r]
  }
  return out
}
// The small networks of this part: two or more together, their mean counts.
function answer(nets, x) {
  const all = nets.map((net) => {
    const h = layer(net.first, x).map(Math.tanh)
    const more = layer(net.second, h).map(Math.tanh)
    const direct = layer(net.direct, x)
    return layer(net.last, h.map((v, i) => v + more[i])).map((v, i) => v + direct[i])
  })
  return Array.from(all[0], (_, i) => sum(all.map((y) => y[i])) / nets.length)
}

class Timer {
  constructor(data) {
    Object.assign(this, data) // the networks and the examples
    const { sentences, pitch, signature } = data.examples
    this.sentenceOf = sentences.flatMap((n, i) => new Array(n).fill(i))
    this.examplePitch = pitch.values // four for each syllable
    // The pattern of each example syllable: twelve small numbers, packed in 14 bits.
    this.patterns = Uint8Array.from(this.sentenceOf.flatMap((_, j) => {
      let bits = signature.values[2 * j] | (signature.values[2 * j + 1] << 7)
      return PATTERN_BITS.map((n) => {
        const v = bits & ((1 << n) - 1)
        bits >>= n
        return v
      })
    }))
  }

  // One sentence: words [{ text, phones, func, end }] -> { phones: [{ p, t0, t1 }], closings (s), duration (s),
  // phrases }.
  // slow: 1 = the speed of the man, less is faster; shift: semitones.
  say(words, slow, shift) {
    const text = words.map((w) => w.text).join(' ')
    const random = randomFrom(text)
    const pauses = this.pausesOf(words)
    const s = new Sentence(words, pauses)
    const examples = this.findExamples(s.patterns(), random)

    // Lengths, s. A consonant takes half of a change of the speed.
    const lengths = s.phoneInputs().map((x, i) =>
      0.08 * Math.pow(slow, s.phones[i].role === 1 ? 1 : 0.5) * Math.exp(0.5 * answer(this.length, x)[0]))
    const pauseInputs = pauseInputsOf(words)
    let t = 0.0475
    const phones = s.phones.map((q, i) => {
      const o = { p: q.p, t0: t, t1: (t += Math.max(0.02, lengths[i])) }
      if (pauses[q.word] && s.phones[i + 1] && s.phones[i + 1].word !== q.word) {
        for (let k = 0; k < 3; k++) random() // not used; without them closingsOf() would get other numbers
        const usual = 0.1 * slow * Math.exp(answer(this.pauseLength, pauseInputs[q.word])[0])
        const breath = s.syllables.length > 28 && s.syllablesSincePause(q.word) > 10
        t += Math.max(breath ? 0.28 * slow : 0.05, usual)
      }
      return o
    })
    const duration = t + 0.0575

    // Pitch: four values for each syllable, in units of three semitones.
    const lengthOf = s.syllables.map((y) => phones[y.phones.at(-1)].t1 - phones[y.phones[0]].t0)
    const inputs = s.pitchInputs(lengthOf)
    const usual = inputs.map((x) => answer(this.pitch, x))
    const middle = sum(usual.map(sum)) / usual.length / 4
    const melody = this.melodyOf(s, inputs, randomFrom('tune ' + text))
    const points = []
    s.syllables.forEach((y, k) => {
      const from = y.vowel >= 0 ? y.vowel : y.phones[0]
      let to = from
      while (to < y.phones.at(-1) && /^(M|N|NG|L|R)$/.test(phones[to + 1].p)) to++
      const a = phones[from].t0
      const b = phones[to].t1
      RIME.forEach((f, j) => {
        const statement = middle + 1.3 * (usual[k][j] - middle) + 0.6 * this.examplePitch[4 * examples[k] + j]
        const v = melody[k] ? melody[k][j] : statement
        points.push([a + (b - a) * f, shift + 3 * v])
      })
    })
    const line = this.withDips(points, s, phones, randomFrom('dips ' + text))

    // The phrases as he says them: from pause to pause.
    const mark = words.at(-1).end || '.'
    const phrases = [{ words: [], end: mark }]
    words.forEach((w, i) => {
      phrases.at(-1).words.push(w)
      if (!pauses[i] || i === words.length - 1) return
      phrases.at(-1).end = ','
      phrases.push({ words: [], end: mark })
    })
    return { phones, duration, phrases, closings: this.closingsOf(phones, line, duration, random) }
  }

  // 1 for each word with a pause after it.
  pausesOf(words) {
    const wish = pauseInputsOf(words).map((x) => answer(this.pause, x)[0])
    const out = words.map((_, i) => one(wish[i] > -0.4))
    const count = words.map(syllableCount)
    const kinds = words.map(wordKind)
    // A good place: a mark of the text, before "and" or "if", before a preposition; not after a small word.
    const place = (i) => {
      const next = kinds[i + 1]
      if (words[i].end) return 100
      if (words[i].func || kinds[i][0]) return -100
      return next[4] || next[5] ? 3 : next[1] ? 1.5 : next[8] || next[11] ? -1 : 0
    }
    const split = (a, b) => {
      const all = sum(count.slice(a, b + 1))
      if (all <= LONGEST || (all <= LONGEST_WITHOUT_MARK && !words.slice(a, b).some((w) => w.end))) return
      let best = -1
      let top = -Infinity
      for (let i = a; i < b; i++) {
        const left = sum(count.slice(a, i + 1))
        const shorter = Math.min(left, all - left)
        const value = wish[i] + place(i) - 0.15 * Math.max(0, LONGEST / 2 - shorter)
        if (shorter >= 4 && value > top) [top, best] = [value, i]
      }
      if (top < -50) return
      out[best] = 1
      split(a, best)
      split(best + 1, b)
    }
    let from = 0
    words.forEach((_, i) => {
      if (!out[i] && i < words.length - 1) return
      split(from, i)
      from = i + 1
    })
    return out
  }

  // For the pattern of each syllable the number of an example. The cheapest way through all examples: it goes on in the
  // same sentence where that fits, and jumps where another one fits better.
  findExamples(wanted, random) {
    const { patterns, sentenceOf, examplePitch } = this
    const m = sentenceOf.length
    const luck = this.examples.sentences.map(() => random() * 3)
    const cameFrom = []
    let cost = null
    for (const want of wanted) {
      const now = new Float64Array(m)
      const from = new Int32Array(m)
      const best = cost && cheapest(cost)
      const end = cost && examplePitch[4 * best + 3]
      for (let j = 0; j < m; j++) {
        let c = luck[sentenceOf[j]]
        for (let k = 0; k < 12; k++) c += PATTERN_COST[k] * Math.abs(want[k] - patterns[12 * j + k])
        if (cost) {
          const goOn = j > 0 && sentenceOf[j - 1] === sentenceOf[j] ? cost[j - 1] : Infinity
          const step = Math.abs(end - examplePitch[4 * j])
          const jump = cost[best] + (want[4] === 0 ? 0.5 : 3) + 1.5 * step // want[4] = 0: a phrase starts here
          from[j] = goOn <= jump ? j - 1 : best
          c += Math.min(goOn, jump)
        }
        now[j] = c
      }
      cost = now
      cameFrom.push(from)
    }
    const out = []
    let j = cheapest(cost)
    for (const from of cameFrom.reverse()) {
      out.unshift(j)
      j = from[j]
    }
    return out
  }

  // The melody of a part that ends with a comma or a question mark; null for a statement. People end the same kind of
  // question in different ways: one of the measured ends is drawn, with its real share.
  melodyOf(s, inputs, random) {
    const kinds = kindsOfParts(s.words)
    const ends = kinds.map((kind) => {
      const shares = this.endShares[kind]
      if (!shares) return -1
      let u = random() * sum(shares)
      let k = 0
      while (k < shares.length - 1 && (u -= shares[k]) > 0) k++
      return k
    })
    const out = s.melodyInputs(inputs, kinds).map(({ x, part, at }) => {
      const end = this.ends[ends[part]]
      if (!end) return null
      // The value of this end at the four places: before the strongest syllable a level, then a line of nine points.
      const values = at.map((u) => {
        if (u === null) return end[0] / 3
        const k = Math.min(7, Math.floor(u))
        return (end[k + 1] + (end[k + 2] - end[k + 1]) * (u - k)) / 3
      })
      return answer(this.melody, [...x, 0, ...this.ends.map((e) => one(e === end)), ...values])
    })
    const said = out.filter(Boolean)
    const middle = sum(said.map(sum)) / said.length / 4
    return out.map((y) => y && y.map((v) => this.melodyMiddle + middle + this.melodyGain * (v - middle)))
  }

  // The pressure behind a closed mouth slows the vocal folds, so the pitch dips in a consonant. Each one takes the dip of
  // a real consonant with neighbours of the same kind.
  withDips(points, s, phones, random) {
    const at = (t) => {
      let i = 1
      while (i < points.length - 1 && points[i][0] < t) i++
      const [[ta, a], [tb, b]] = [points[i - 1], points[i]]
      return a + (b - a) * clip((t - ta) / Math.max(1e-6, tb - ta), 0, 1)
    }
    const dips = []
    const used = []
    phones.forEach(({ p, t0, t1 }, i) => {
      const real = this.dips.real[p]
      if (!real) return
      const want = s.dipContext(i, t1 - t0)
      let best = 0
      let top = Infinity
      real.contexts.forEach((context, k) => {
        let far = 1.5 * random()
        want.forEach((v, j) => (far += Math.abs(((context >> (2 * j)) & 3) - v)))
        if (far < top) [top, best] = [far, k]
      })
      for (let j = 0; j < 5; j++) {
        const t = t0 + (t1 - t0) * (0.1 + 0.2 * j)
        dips.push([t, at(t) + real.values.values[5 * best + j] * this.dips.scale])
      }
      used.push([t0, t1])
    })
    const kept = points.filter(([t]) => !used.some(([a, b]) => t >= a && t <= b))
    return [...kept, ...dips].sort((a, b) => a[0] - b[0])
  }

  // The times when the vocal folds close, from the pitch in semitones over 100 Hz. No two periods are equal: the length
  // wanders a little, more where the voice starts and stops.
  closingsOf(phones, points, duration, random) {
    const H = 0.005 // s, step of the smooth line
    const n = Math.ceil(duration / H) + 12
    let k = 0
    const raw = Float64Array.from({ length: n }, (_, i) => {
      const t = (i - 6) * H
      while (k < points.length - 1 && points[k + 1][0] < t) k++
      const [ta, a] = points[k]
      const [tb, b] = points[Math.min(k + 1, points.length - 1)]
      if (t <= ta || tb <= ta) return a
      return t >= tb ? b : a + ((b - a) * (t - ta)) / (tb - ta)
    })
    const bell = Array.from({ length: 15 }, (_, d) => Math.exp(-0.5 * (((d - 7) * H) / 0.006) ** 2))
    const smooth = raw.map((_, i) => sum(bell.map((g, d) => g * raw[clip(i + d - 7, 0, n - 1)])) / sum(bell))
    const pitchAt = (t) => {
      const x = clip(t / H + 6, 0, n - 2)
      const i = Math.floor(x)
      return smooth[i] + (smooth[i + 1] - smooth[i]) * (x - i)
    }
    const normal = () => Math.sqrt(-2 * Math.log(1 - random())) * Math.cos(2 * Math.PI * random())
    const w = this.wander
    const runs = [] // parts with voice
    for (const { p, t0, t1 } of phones) {
      if (!VOICED.has(p)) continue
      if (runs.length && t0 - runs.at(-1).to < 0.01) runs.at(-1).to = t1
      else runs.push({ from: t0, to: t1 })
    }
    for (const r of runs) r.size = Math.exp(w.run * normal())
    const out = [-0.02]
    let drift = 0
    k = 0
    while (out.at(-1) < duration + 0.02) {
      const t = out.at(-1)
      const period = 0.01 * Math.pow(2, -pitchAt(t) / 12)
      while (k < runs.length - 1 && t > runs[k].to) k++
      const { from, to, size } = runs[k] || { from: 0, to: 0, size: 1 }
      drift *= w.keep
      let jump = 0
      if (t >= from - period && t <= to) {
        const start = w.start * Math.exp(-Math.max(0, t - from) / period / w.nStart)
        const end = w.end * Math.exp(-Math.max(0, to - t) / period / w.nEnd)
        const c = size * (1 + start + end)
        drift += w.walk * c * normal()
        jump = w.white * c * normal()
      }
      out.push(t + period * Math.exp(clip(drift + jump, -0.12, 0.12)))
    }
    return out
  }
}
function cheapest(cost) {
  let best = 0
  for (let i = 1; i < cost.length; i++) if (cost[i] < cost[best]) best = i
  return best
}
const PATTERN_BITS = [1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1]
const PATTERN_COST = [3, 1.5, 1, 4, 0.7, 1, 2, 0.5, 0.5, 0.8, 0.8, 0.5]

// The same text gives the same numbers from 0 to 1, so it always sounds the same.
function randomFrom(text) {
  let s = 2166136261
  for (let i = 0; i < text.length; i++) s = Math.imul(s ^ text.charCodeAt(i), 16777619)
  return () => {
    s = (s + 0x6d2b79f5) | 0
    let t = Math.imul(s ^ (s >>> 15), 1 | s)
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296
  }
}

// ---- What the networks see: the text as numbers. The order must be that of the training.

class Sentence {
  constructor(words, pauses) {
    const syllables = [] // { word, k: its number in the word, of, phones: [numbers], vowel: number or -1, stress }
    const phones = [] // { p, syllable, role: 0 before the vowel, 1 vowel, 2 after it, i: place in the syllable, word }
    words.forEach(({ phones: list }, word) => {
      const vowels = list.flatMap((q, i) => (VOWELS.has(q.p) ? [i] : []))
      // A syllable starts with as many consonants as a word can start with.
      const starts = [0]
      for (let k = 1; k < vowels.length; k++) {
        const v = vowels[k]
        const from = (a) => list.slice(a, v).map((q) => q.p).join(' ')
        const canStart = (a) => (a === v - 1 ? list[a].p !== 'NG' : ONSETS.has(from(a)))
        let a = v
        while (a - 1 > vowels[k - 1] && canStart(a - 1)) a--
        starts.push(a)
      }
      starts.forEach((a, k) => {
        const v = vowels[k] ?? -1
        const syllable = { word, k, of: starts.length, phones: [], vowel: -1, stress: v < 0 ? 0 : list[v].stress }
        for (let i = a; i < (starts[k + 1] ?? list.length); i++) {
          if (i === v) syllable.vowel = phones.length
          syllable.phones.push(phones.length)
          const role = v < 0 || i < v ? 0 : i === v ? 1 : 2
          phones.push({ p: list[i].p, syllable: syllables.length, role, i: i - a, word })
        }
        syllables.push(syllable)
      })
    })
    Object.assign(this, { words, pauses, syllables, phones, kinds: words.map(wordKind) })
    // Each syllable: first and last syllable of its phrase, between pauses and between marks of the text.
    const parts = (cut) => {
      let from = 0
      syllables.forEach((s, i) => {
        if (i < syllables.length - 1 && (syllables[i + 1].word === s.word || !cut(s.word))) return
        for (let j = from; j <= i; j++) cut.keep(syllables[j], [from, i])
        from = i + 1
      })
    }
    parts(Object.assign((w) => pauses[w], { keep: (s, span) => (s.phrase = span) }))
    parts(Object.assign((w) => words[w].end, { keep: (s, span) => (s.part = span) }))
    for (const s of syllables) {
      s.accent = one(s.stress === 1 && isStrong(words[s.word]))
      s.last = one(s.k === s.of - 1 && (pauses[s.word] || s.word === words.length - 1))
    }
  }
  syllablesSincePause(word) {
    let n = 0
    for (let w = word; w >= 0 && (w === word || !this.pauses[w]); w--) {
      n += this.syllables.filter((s) => s.word === w).length
    }
    return n
  }

  syllableInput(i) {
    const { syllables, words, kinds, phones } = this
    const n = syllables.length
    const s = syllables[i]
    const o = []
    for (let d = -2; d <= 2; d++) {
      const q = syllables[i + d]
      if (!q) {
        o.push(1, 0, 0, 0, 0, 0, 0)
        continue
      }
      const schwa = (q.vowel < 0 || phones[q.vowel].p === 'AH') && !q.stress
      const small = one(words[q.word].func)
      o.push(0, one(q.stress === 1), one(q.stress === 2), q.accent, small, q.last, one(schwa))
    }
    const [a, b] = s.phrase
    const [c, d] = s.part
    const accents = (x, y) => sum(syllables.slice(x, y + 1).map((q) => q.accent))
    const before = accents(a, i - 1)
    const after = accents(i + 1, b)
    const mark = words[syllables[d].word].end || '.'
    const lastMark = words.at(-1).end || '.'
    o.push(cap(i - a, 4), cap(i - a, 12), cap(b - i, 4), cap(b - i, 12), cap(i, 4), cap(i, 16), cap(n - 1 - i, 4),
      cap(n - 1 - i, 16), cap(i - c, 8), cap(d - i, 8), one(b === n - 1), one(a === 0), one(i === b), one(i === a))
    o.push(cap(before, 1), cap(before, 4), cap(after, 1), cap(after, 4), (i - a) / Math.max(1, b - a),
      i / Math.max(1, n - 1), cap(b - a, 16), cap(n, 24))
    o.push(one(s.k === 0), one(s.k === s.of - 1), cap(s.of - 1, 3), one(mark === ','), one(mark === '?'),
      one(lastMark === '?'), one(lastMark === '!'), one(/^(who|what|where|when|why|how)$/i.test(words[0].text)))
    return [...o, ...kinds[s.word], ...(kinds[s.word + 1] || NO_WORD)]
  }

  phoneInputs() {
    const { phones, syllables, pauses } = this
    const ofSyllable = syllables.map((_, i) => this.syllableInput(i))
    const pauseAfter = (a) =>
      phones[a] && phones[a + 1] && phones[a].word !== phones[a + 1].word && pauses[phones[a].word]
    return phones.map((q, i) => {
      const s = syllables[q.syllable]
      const left = pauseAfter(i - 1) ? '' : phones[i - 1]?.p
      const right = pauseAfter(i) ? '' : phones[i + 1]?.p
      const count = (role) => cap(s.phones.filter((j) => phones[j].role === role).length, 3)
      return [
        ...phoneCode(q.p), ...phoneCode(left), ...phoneCode(right),
        ...groupsOf(left && phones[i - 2]?.p), ...groupsOf(right && phones[i + 2]?.p),
        one(q.role === 0), one(q.role === 1), one(q.role === 2), count(2), count(0),
        cap(s.phones.length - 1 - q.i, 3), cap(q.i, 3), one(left === q.p), one(right === q.p),
        ...ofSyllable[q.syllable],
      ]
    })
  }
  // lengthOf: the length of each syllable, s.
  pitchInputs(lengthOf) {
    const { syllables, phones } = this
    const size = (i) => (lengthOf[i] === undefined ? 0 : Math.log(Math.max(0.03, lengthOf[i]) / 0.18))
    return syllables.map((s, i) => {
      const role = (r) => s.phones.filter((j) => phones[j].role === r).map((j) => phones[j].p)
      return [...groupsOf(role(0).at(-1)), ...groupsOf(phones[s.vowel]?.p), ...groupsOf(role(2)[0]),
        size(i), size(i - 1), size(i + 1), ...this.syllableInput(i)]
    })
  }
  // Also: the kind of its part of the text, and the place round the strongest syllable of the part (its last accent).
  melodyInputs(inputs, kinds) {
    const { syllables } = this
    let part = -1
    return syllables.map((s, i) => {
      const [a, b] = s.part
      if (i === a) part++
      const lastWith = (test) => {
        for (let j = b; j > a; j--) if (test(syllables[j])) return j
        return a
      }
      let top = lastWith((q) => q.accent)
      if (!syllables[top].accent) top = lastWith((q) => q.stress === 1)
      const x = [
        ...inputs[i],
        ...MELODY_KINDS.map((k) => one(k === kinds[part])), ...MELODY_KINDS.map((k) => one(k === kinds.at(-1))),
        one(i === top), one(i > top), cap(Math.max(0, i - top), 3), cap(Math.max(0, top - i), 3),
        cap(Math.max(0, top - i), 10), cap(b - top, 4), i > top ? (i - top) / (b - top) : 0,
      ]
      const at = RIME.map((_, k) => (i < top ? null : ((4 * (i - top) + k) / (4 * (b - top) + 3)) * 8))
      return { x, part, at }
    })
  }
  // What must agree between a syllable of the text and an example.
  patterns() {
    const { syllables, phones, words } = this
    return syllables.map((s, i) => {
      const [a, b] = s.phrase
      const has = (role) => one(s.phones.some((j) => phones[j].role === role))
      return [s.accent, one(s.stress === 1), one(words[s.word].func), s.last, Math.min(3, i - a), Math.min(3, b - i),
        one(i === syllables.length - 1), one(s.k === s.of - 1), one(LONG_VOWELS.has(phones[s.vowel]?.p)),
        has(0), has(2), one(a === 0)]
    })
  }
  // The same for a consonant: six values from 0 to 3.
  dipContext(i, length) {
    const { phones, syllables } = this
    const s = syllables[phones[i].syllable]
    const voiced = (j) => 2 * one(VOICED.has(phones[j]?.p))
    return [2 * one(phones[i].role === 0), one(s.stress === 1), voiced(i - 1), voiced(i + 1),
      one(length >= 0.045) + one(length >= 0.07) + one(length >= 0.1), s.last]
  }
}

// For each word but the last: is there a pause after it?
function pauseInputsOf(words) {
  const kinds = words.map(wordKind)
  const count = words.map(syllableCount)
  const total = sum(count)
  let from = 0 // syllables since the last mark
  let all = 0
  return words.slice(0, -1).map((w, i) => {
    from += count[i]
    all += count[i]
    const next = words.findIndex((q, j) => j > i && q.end)
    const to = sum(count.slice(i + 1, next < 0 ? undefined : next + 1))
    const x = [
      one(w.end), one(w.end === ','), one(w.end && w.end !== ','), cap(from, 4), cap(from, 12), cap(to, 4), cap(to, 12),
      cap(all, 16), cap(total - all, 16), cap(total, 24), cap(count[i], 4), cap(count[i + 1], 4),
      ...kinds[i], ...kinds[i + 1], ...(kinds[i + 2] || NO_WORD),
      ...groupsOf(w.phones.at(-1).p).slice(1), ...groupsOf(words[i + 1].phones[0].p).slice(1),
    ]
    if (w.end) from = 0
    return x
  })
}

// The kind of each part between two marks: '.' statement, ',' it goes on, 'list' some short parts, 'yn' a question for
// yes or no, 'wh' a question with who, what ..., 'tag' "..., isn't it?", 'say' a statement with a question mark.
const MELODY_KINDS = ['.', ',', 'list', 'yn', 'wh', 'tag', 'say']
const WH = setOf('who whom whose what which where when why how')
const HELPERS = setOf('is are was were am do does did have has had can could will would shall should may might must ' +
  'ain')
const LEADERS = setOf('and but so then well oh now or yes no please')
function kindsOfParts(words) {
  const text = words.map((w) => w.text.toLowerCase().replace(/n?'.*/, ''))
  const parts = [] // first and last word
  let from = 0
  words.forEach((w, i) => {
    if (!w.end && i < words.length - 1) return
    parts.push([from, i])
    from = i + 1
  })
  const m = parts.length - 1
  const short = (j) => j >= 0 && j < m && parts[j][1] - parts[j][0] < 3
  const inList = (j) => m > 1 && short(j) && (j === 0 || short(j - 1) || j === m - 1) && (short(j + 1) || short(j - 1))
  const kinds = parts.map((_, j) => (j === m ? '.' : inList(j) ? 'list' : ','))
  if (words.at(-1).end !== '?') return kinds

  // The kind of a question by the first word of a part; '' = it does not start like a question.
  const start = ([i, b]) => {
    while (i < b && LEADERS.has(text[i])) i++
    const isPreposition = i < b && KINDS_OF_WORDS[1].has(words[i].text.toLowerCase())
    if (WH.has(text[i]) || (isPreposition && WH.has(text[i + 1]))) return 'wh' // "in which"
    return HELPERS.has(text[i]) ? 'yn' : ''
  }
  const [c, d] = parts[m]
  const first = start(parts[0])
  const isTag = m > 0 && d > c && HELPERS.has(text[c]) &&
    text.slice(c + 1, d + 1).every((w) => /^(i|you|he|she|it|we|they|there|not)$/.test(w))
  if (isTag && first !== 'yn') kinds[m] = 'tag'
  else if (m > 0 && text[c] === 'or' && (first === 'yn' || start(parts[m - 1]) === 'yn')) {
    kinds.fill('yn') // "tea, or coffee?": up, then down
    kinds[m] = 'wh'
  } else if (first === 'wh' && start(parts[m]) === 'yn' && !HELPERS.has(text[1])) {
    kinds[m] = 'yn' // "When it rained, did you go?"
  } else kinds[m] = first || start(parts[m]) || parts.map(start).find((k) => k) || 'say'
  return kinds
}

// ==== 4. How a mouth moves: the plan ====
//
// The network starts from a plan made by rules: for each sound, where the lips, the tongue and the soft palate go, and
// when. The network learned with this plan as an input, so it must stay as it is. The rules have their own lengths of
// the sounds; at the end all times move to the times of part 3. The numbers were fitted to recordings; how, is in
// skills/geckopeach/SKILL.md. No reason is known for the exact value of many of them.
//
// Names. q0 to q3: the bend of the whole tongue (cm). lipAp, lipLen: opening (cm) and length of the lips. tipPlace,
// tipDeg: where the tip of the tongue comes near (0 = vocal folds, 1 = lips) and how near (1 = it touches). bodyPlace,
// bodyDeg: the same for the back of the tongue. velum: the way into the nose, 1 = open. voicing, effort: the voice and
// its strength. aspiration, abduct: breath, and open vocal folds. fricGain, fricFreq, pkHz, pkDb: loudness, corner (Hz)
// and peak (Hz, dB) of the hiss. Rd: slackness of the folds. lateral: the way round the tongue in an L (cm2).

const REST = {
  q0: 0, q1: 0, q2: 0, q3: 0, lipAp: 1.4, lipLen: 0.06, tipPlace: 0.87, tipDeg: 0, bodyPlace: 0.63, bodyDeg: 0,
  velum: 0,
}
const BEND = ['q0', 'q1', 'q2', 'q3']
const LIPS = ['lipAp', 'lipLen']
const TIP = ['tipPlace', 'tipDeg']
const BODY = ['bodyPlace', 'bodyDeg']

// The consonants. at: place of the tongue. seconds: length. gain: loudness of the hiss (of the burst for a stop).
// hiss: corner Hz, peak Hz, peak dB. uses: what this sound moves, so the sound before it must not move it back.
const noisy = (kind) => (by, voiced, seconds, gain, hiss, at) =>
  ({ kind, by, voiced, seconds, gain, hiss, at, uses: USES[by] })
const stop = noisy('stop')
const hiss = noisy('hiss')
const both = noisy('both') // a stop, then a hiss with the loudness `after`
const nasal = (by, seconds, at) => ({ kind: 'nasal', by, voiced: 1, seconds, at, uses: USES[by] })
const USES = { lips: ['lipAp'], lipTeeth: LIPS, tip: TIP, body: BODY, round: [...TIP, ...LIPS] }
const LIP_BURST = [1351.843536, 1275.263947, 0.6405]
const TIP_BURST = [7488.682565, 3335.375279, 12.627135]
const BACK_BURST = [3666.960458, 2955.440545, 3.368229]
const FRONT_BURST = [3666.960458, 2296.871488, 5.39148] // K and G beside a vowel at the front of the mouth
const SH_HISS = [3273.45963, 1722.000687, -8.654961]
const S_HISS = [7488.682565, 3803.305442, 13.390862]
const TEETH = 0.931914
const RIDGE = 0.872437 // behind the teeth
const BEHIND = 0.825714 // behind the ridge
const SOFT_PALATE = 0.632145
const CONSONANT = {
  P: stop('lips', 0, 0.1010289888, 0.185517519843, LIP_BURST),
  B: stop('lips', 1, 0.0943271112, 0.444946288362, LIP_BURST),
  T: stop('tip', 0, 0.084630294, 1.31898873084, TIP_BURST, RIDGE),
  D: stop('tip', 1, 0.082797516, 1.29850467044, TIP_BURST, RIDGE),
  DX: stop('tip', 1, 0.025, 0, TIP_BURST, RIDGE), // the short D of "and a"
  K: stop('body', 0, 0.0905021376, 0.33041348209, BACK_BURST, SOFT_PALATE),
  G: stop('body', 1, 0.090426624, 0.3318224, BACK_BURST, SOFT_PALATE),
  CH: { ...both('tip', 0, 0.146741783042, 0.9954672, SH_HISS, BEHIND), after: 0.557402351, uses: USES.round },
  JH: { ...both('tip', 1, 0.122164288787, 0.9954672, SH_HISS, BEHIND), after: 1.48601, uses: USES.round },
  F: hiss('lipTeeth', 0, 0.138670742999, 0.337427037443, [7186.224006, 5644.339436, -0.16296]),
  V: hiss('lipTeeth', 1, 0.083235172117, 0.237763400846, [8242.756539, 5423.984366, 2.919401]),
  TH: hiss('tip', 0, 0.126395281115, 0.1539494418, [8242.756539, 6036.253626, 9.967222], TEETH),
  DH: hiss('tip', 1, 0.0679911745441, 0.1578429, [8242.756539, 6036.253626, 10.150388], TEETH),
  S: { ...hiss('tip', 0, 0.151210349002, 0.452, S_HISS, RIDGE), uses: USES.round },
  Z: { ...hiss('tip', 1, 0.103686759074, 0.7048, S_HISS, RIDGE), uses: USES.round },
  SH: { ...hiss('tip', 0, 0.157405660269, 0.8543, SH_HISS, BEHIND), uses: USES.round },
  ZH: { ...hiss('tip', 1, 0.12651927, 0.8, SH_HISS, BEHIND), uses: USES.round },
  M: nasal('lips', 0.07787318),
  N: nasal('tip', 0.06734244, RIDGE),
  NG: nasal('body', 0.094650424, SOFT_PALATE),
  L: { kind: 'open', by: 'tip', voiced: 1, seconds: 0.096271724624, uses: [...TIP, ...BODY] },
  R: { kind: 'open', by: 'tip', voiced: 1, seconds: 0.06976284, uses: USES.round },
  W: {
    kind: 'open', by: 'lips', voiced: 1, seconds: 0.0910677440232, uses: [...LIPS, ...BODY],
    like: 'UW', but: { lipAp: 0.324696, lipLen: 0.129535, bodyPlace: 0.625051, bodyDeg: 0.366344 },
  },
  Y: {
    kind: 'open', by: 'body', voiced: 1, seconds: 0.0855112722984, uses: [...LIPS, ...BODY],
    like: 'IY', but: { bodyPlace: 0.750663, bodyDeg: 0.611616 },
  },
  HH: { kind: 'breath', voiced: 0, seconds: 0.0657352758535, uses: [] },
}
// Two vowels in one: first shape, last shape, and where in the vowel the move starts.
const GLIDE = { AY: ['AA', 'IH', 0.157768], AW: ['AA', 'UH', 0.078736], OY: ['AO', 'IH', 0.350011] }
const LAST_SHAPE = { AY: 'IH', AW: 'UH', OY: 'IH', EY: 'IY', OW: 'UW' }
const TENSE = new Set('IY EY AE AA AO OW UW ER AY AW OY'.split(' '))
const FRONT = new Set(['IY', 'IH', 'EY', 'EH', 'AE', 'Y'])

const pick = (o, keys) => Object.fromEntries(keys.map((k) => [k, o[k]]))
const mixed = (a, b, share) => Object.fromEntries(Object.keys(a).map((k) => [k, a[k] + (b[k] - a[k]) * share]))
const isA = (s) => s.stress === 0 && s.word.func && s.word.text.toLowerCase() === 'a'

// How long an articulator (a spring with speed w, rad/s) needs for a share of its way: (1 + u) exp(-u) = 1 - share.
function reachTime(w, share) {
  let low = 0
  let high = 20
  for (let i = 0; i < 40; i++) {
    const u = (low + high) / 2
    if ((1 + u) * Math.exp(-u) > 1 - share) low = u
    else high = u
  }
  return low / w
}
const LIP_SPEED = 57.194378
const TIP_SPEED = 75.364225
const BODY_SPEED = 48.189531

class MouthPlan {
  constructor(vowels) {
    // { AA: { shape: [q0, q1, q2, q3, lipAp, lipLen], late: the shape near its end, seconds: [[...], [...]] } ... }
    this.vowels = vowels
  }
  // The shape of a vowel. weak: 0 = full, 1 = the tube at rest. toEe: how much of the rest shape goes to a short "i".
  shape(v, weak = 0, key = 'shape', toEe = 0) {
    const p = this.vowels[v][key]
    const o = {}
    ;[...BEND, ...LIPS].forEach((k, i) => {
      const short = (this.vowels.IH.shape[i] + this.vowels.UW.shape[i]) / 2
      o[k] = p[i] * (1 - weak) + (REST[k] + (short - REST[k]) * toEe) * weak
    })
    return o
  }
  first(s, weak) {
    return this.shape(GLIDE[s.p]?.[0] || s.p, weak)
  }

  // The sounds of a sentence with the lengths of the rules (s).
  // phrases: [{ words: [{ text, func, phones: [{ p, stress }] }], end: ',' or '.' or '?' or '!' }]
  sounds(phrases) {
    const all = []
    let t = 0.06
    phrases.forEach((phrase, number) => {
      const list = phrase.words.flatMap((word) =>
        word.phones.map(({ p, stress }, i) =>
          ({ p, stress, word, phrase: number, begins: i === 0, vowel: VOWELS.has(p), c: CONSONANT[p] })))
      list.forEach((s, i) => {
        s.inside = list[i - 1] // the sound before it and after it in the phrase
        s.follows = list[i + 1]
      })
      for (const s of list) {
        const { inside: a, follows: b } = s
        const inAnd = s.p === 'D' && a?.p === 'N' && s.word.text.toLowerCase() === 'and'
        if (inAnd && b && isA(b)) Object.assign(s, { p: 'DX', c: CONSONANT.DX })
      }
      const lastVowel = list.findLast((s) => s.vowel)
      let ending = false // the last vowel of a phrase and all after it are longer
      for (const s of list) {
        if (s === lastVowel) ending = true
        s.dur = (s.vowel ? this.vowelLength(s, ending) : this.consonantLength(s, ending)) / 0.98327
        s.t0 = t
        s.t1 = t += s.dur
        s.lastVowel = s === lastVowel
        all.push(s)
      }
      all[all.length - 1].end = true
      t += phrase.end === ',' ? 0.2 : 0.38
    })
    all.forEach((s, i) => {
      s.prev = all[i - 1]
      s.next = all[i + 1]
    })
    return { all, end: t }
  }
  vowelLength(s, ending) {
    const { inside: a, follows: b, word } = s
    const strong = s.stress > 0 && !word.func
    let d = this.vowels[s.p].seconds[word.func ? 1 : 0][s.stress]
    if (isA(s) && a?.c?.voiced) d *= 1.006885
    if (ending) d *= 1.632614
    if (strong && TENSE.has(s.p)) d *= 0.984477
    if (b?.word === word && b.c) {
      if (strong) d *= b.p === 'L' ? 0.980425 : b.p === 'R' ? 1.010497 : b.c.kind === 'nasal' ? 0.99029 : 1
      if (!b.c.voiced && b.c.kind !== 'breath') d *= 0.8998 // "cap" is shorter than "cab"
    }
    return d * (ending ? 0.994474 : strong ? 0.88427248 : 1.05389235)
  }
  consonantLength(s, ending) {
    const { inside: a, follows: b } = s
    let d = s.c.seconds
    if (a?.c || b?.c) d *= 0.82
    if (ending) d *= 1.294468
    if ((s.p === 'D' || s.p === 'N') && b && isA(b)) d *= 0.535857
    // The nose opens early in a word before "a": "and a", "in a".
    if (s.c.kind === 'nasal') {
      let k = s
      while (k?.word === s.word) k = k.follows
      s.beforeA = !!k && isA(k) && !!k.inside.c?.voiced
    }
    d *= ending ? 0.994474 : 1.016234
    // P, T, K before a vowel: a short breath before the voice starts.
    const through = b && 'RLWY'.includes(b.p) && b.word === s.word && b.follows?.vowel
    if (s.c.kind === 'stop' && !s.c.voiced && (b?.vowel || through)) {
      const v = through ? b.follows : b
      const long = (s.begins || v.stress === 1) && a?.p !== 'S'
      const breath = (long ? 0.050525 : 0.013965) * { P: 0.7, T: 1, K: 1.1 }[s.p] * (through ? 1.55024 : 1)
      s.breath = breath / 0.98327
      d += breath
    }
    return d
  }

  // How weak a vowel is: 0 = its full shape, 1 = the tube at rest.
  weakness(s) {
    const { func } = s.word
    const er = s.p === 'ER' ? 0.978844 : 1
    if (s.stress !== 0) return func ? 0.023297 * er : 0
    if (isA(s)) return !s.inside ? 0.606269 : s.inside.c?.voiced ? 0.622767 : 0.555024
    if (func && s.p === 'IH') return 0.131371
    return (func ? 0.632561 : 0.176817) * er
  }

  // All moves: { t (s), rank: the order at one time, to: { name: new target } }.
  moves(phrases) {
    const { all, end } = this.sounds(phrases)
    this.list = []
    const firstVowel = all.find((s) => s.vowel)
    const lips = firstVowel ? pick(this.first(firstVowel), LIPS) : { lipAp: 0.5 }
    this.go(0, 0, { ...REST, ...lips, voicing: 0, aspiration: 0, abduct: 0, fricGain: 0, Rd: 0.662068 })
    for (const s of all) {
      if (s.vowel) this.sayVowel(s)
      else this[s.c.kind](s, s.c)
    }
    this.strength(all)
    for (const s of all) if (s.end) this.silence(s)
    this.go(end + 0.04, 6, { voicing: 0 })
    return { list: this.list, sounds: all }
  }
  go(t, rank, to) {
    this.list.push({ t: Math.max(0, t), rank, to })
  }

  sayVowel(s) {
    const { t0, prev, next } = s
    const weak = this.weakness(s)
    const [name, last, start] = GLIDE[s.p] || [s.p]
    // Vowels change beside some sounds: "all", "or", "well".
    const beforeL = next?.p === 'L' && next.word === s.word && ['IH', 'EH', 'AE'].includes(name)
    let other = beforeL ? ['UH', 0.44991] : null
    if (name === 'AA') other = ['AO', 0.19914]
    if (name === 'AO' && next?.p === 'R') other = ['OW', 0.990364]
    const toEe = s.word.func && s.stress === 0 ? 0.03114 : 0
    const shape = (key) => {
      const x = this.shape(name, weak, key, toEe)
      if (!other) return x
      const y = mixed(x, this.shape(other[0], weak), other[1])
      return beforeL ? { ...y, ...pick(x, LIPS) } : y
    }
    const to = shape('shape')
    // The tongue starts before the vowel, the lips a little later; a consonant can hold them.
    let lead = 0.07
    if (prev?.p === 'HH') lead = prev.dur + (prev.inside ? 0 : 0.040944)
    else if (prev?.c?.kind === 'open') lead = Math.min(lead, prev.dur * (prev.c.like ? 0.35482 : 0.4))
    else if (s.inside && 'TDNSZ'.includes(prev.p)) lead = prev.breath || 0
    else if (prev?.c?.at === SOFT_PALATE && !FRONT.has(s.p)) lead = 0.01
    this.go(t0 - lead, 1, pick(to, BEND))
    const byLips = (q) => q?.c?.by === 'lips' || q?.c?.by === 'lipTeeth'
    let lipTime = byLips(prev) ? t0 : t0 - 0.04
    if (prev?.p === 'W') lipTime = Math.max(t0, prev.t1 - 0.509216 * prev.dur + 0.070851)
    this.go(lipTime, 1, pick(to, LIPS))
    if (last) {
      const aim = this.shape(last, Math.max(weak, 0.002976))
      for (let j = 1; j <= 10; j++) {
        const part = start + ((0.833378 - start) * (j - 1)) / 10
        this.go(t0 + part * s.dur, 1, mixed(to, aim, j / 10))
      }
    } else {
      const change = 0.895294 * (['AA', 'AO', 'AH'].includes(s.p) ? 0.028692 : 1)
      const late = mixed(to, shape('late'), change)
      this.go(t0 + 0.347904 * s.dur, 1, byLips(next) ? pick(late, BEND) : late)
    }
    const breath = { aspiration: 0.00799656, fricGain: 0 }
    if (s.inside) return this.go(t0, 1, { voicing: 1, ...breath })
    const rise = Math.min(0.023441, 0.5 * s.dur) // after a silence the voice starts softly
    this.go(t0, 1, { voicing: 0.3, ...breath })
    this.go(t0 + rise / 2, 1, { voicing: 0.65 })
    this.go(t0 + rise, 1, { voicing: 1 })
  }

  // ---- Parts that several consonants need

  // The shape that closes the mouth: degree 1 = it touches, more = it presses.
  closed(s, c, degree) {
    if (c.by === 'lips') return { lipAp: -0.35 }
    if (c.by === 'lipTeeth') return { lipAp: 0.16, lipLen: 0.05 }
    if (c.by === 'tip') return { tipPlace: c.at, tipDeg: degree }
    // K, G, NG: further forward beside a front vowel; beside a back vowel the whole tongue moves.
    const v = this.beside(s)
    if (!v) return { bodyPlace: c.at, bodyDeg: degree }
    if (FRONT.has(v.p)) return { bodyPlace: c.at + (0.731692 - SOFT_PALATE) * 0.976624, bodyDeg: degree }
    const vowel = this.first(v)
    const relaxed = Object.fromEntries(BEND.map((k) => [k, vowel[k] * (1 - 0.642968)]))
    return { bodyPlace: 0.675553, bodyDeg: degree, ...relaxed }
  }
  beside(s) {
    if (s.next && (s.next.vowel || s.next.p === 'Y')) return s.next
    return s.prev?.vowel ? s.prev : null
  }
  // T, D, N, S, Z pull the tongue to the shape of a short "i".
  pulled(s) {
    if (!'TDNSZ'.includes(s.p)) return {}
    let v = s.follows
    while (v && !v.vowel) v = v.follows
    if (!v) for (v = s.prev; v && !v.vowel; ) v = v.prev
    return v ? pick(mixed(this.first(v, this.weakness(v)), this.shape('IH'), 0.62), BEND) : {}
  }
  // The lips of the next vowel.
  nextLips(s) {
    let v = s.next
    while (v && !v.vowel) v = v.next
    return v ? pick(this.first(v, v.stress === 0 ? 0.35 : 0), LIPS) : { lipAp: 0.6, lipLen: 0.06 }
  }
  // Leaves out what the next consonant moves already.
  free(s, to) {
    const c = s.next?.c
    const uses = !c ? [] : s.c.at === SOFT_PALATE && s.next.p === 'L' ? TIP : c.uses
    return Object.fromEntries(Object.entries(to).filter(([k]) => !uses.includes(k)))
  }
  opened(s, c) {
    if (c.by === 'lips') return this.free(s, pick(this.nextLips(s), ['lipAp']))
    if (c.by === 'lipTeeth') return this.free(s, this.nextLips(s))
    return this.free(s, c.by === 'tip' ? { tipDeg: 0 } : { bodyDeg: 0 })
  }
  // How long before a consonant its move starts: at most this share of the vowel before it.
  shareOf(v) {
    return (v.stress === 0 || v.word.func ? 0.604732 : 0.556975) * v.dur
  }
  leadOf(s, c, degree) {
    if (!s.inside) return 0.068
    const v = s.inside
    let need = 0
    if (v.vowel) {
      const lips = this.shape(LAST_SHAPE[v.p] || v.p).lipAp
      if (c.by === 'lips') need = 0.752844 * reachTime(LIP_SPEED, Math.min(0.95, lips / (lips + 0.35)))
      if (c.by === 'tip') need = 0.9926261538461538 * reachTime(TIP_SPEED, Math.min(0.95, 1 / degree))
      if (c.by === 'body') need = reachTime(BODY_SPEED, Math.min(0.95, 1 / degree))
      need = Math.min(1.013191 * need, this.shareOf(v))
    }
    return Math.max(0.0232926 * (c.by === 'body' ? 1.5 : 1), need)
  }
  // How long a closed mouth needs to open.
  openTime(c, degree) {
    return c.by === 'lips' ? 0.005 : reachTime(c.by === 'body' ? BODY_SPEED : TIP_SPEED, 1 - 1 / degree)
  }
  // Time to come near for a sound that does not close the mouth.
  nearTime(s, speed, factor = 1) {
    return s.inside?.vowel ? Math.min(1.013191 * factor * reachTime(speed, 0.793351), this.shareOf(s.inside)) : 0
  }
  // B, D, G after a nasal in a content word: the nose shuts hard.
  shutsNose(s) {
    return s?.c?.kind === 'stop' && s.c.voiced && !s.word.func
  }

  // ---- The kinds of consonants

  // P, T, K, B, D, G; also the first part of CH and JH.
  stop(s, c) {
    const { t0, t1, next } = s
    const degree = s.p === 'DX' ? 1.15 : 1.45
    this.go(t0 - this.leadOf(s, c, degree), 2, { ...this.closed(s, c, degree), velum: 0, ...this.pulled(s) })

    const before = s.follows // the next sound in this phrase
    const lastInWord = before?.word !== s.word
    let gain = c.gain
    if (s.prev?.c?.kind === 'nasal' && this.shutsNose(s)) gain *= 0.308101
    if ((s.p === 'T' || s.p === 'D') && lastInWord && !before?.vowel) gain *= 0.895051
    const v = this.beside(s)
    const [fricFreq, pkHz, pkDb] = c.by === 'body' && v && FRONT.has(v.p) ? FRONT_BURST : c.hiss
    // At the end of a phrase P, T and K close the folds, so the burst is weak.
    const held = c.kind === 'stop' && !c.voiced && !before
    const wordStart = c.kind === 'stop' && s.p !== 'DX' && s.prev?.word !== s.word
    const voicing = c.voiced ? (wordStart ? 0.5897 : 1) : 0
    this.go(t0, 2, { voicing, aspiration: 0, abduct: c.voiced || held ? 0 : 1, fricGain: gain, fricFreq, pkHz, pkDb })
    if (c.kind === 'both') this.hissAfter(s, c)
    const opens = t1 - (s.breath || 0)
    this.go(opens - this.openTime(c, degree), 2, this.opened(s, c))
    if (c.kind === 'both') return this.hissEnds(s, c)

    if (!c.voiced && (next?.vowel || s.breath)) {
      const breath = s.breath || 0
      this.go(opens, 3, { voicing: 0, aspiration: 0, abduct: 1, fricGain: gain })
      this.go(opens + breath * 0.697456, 3, { fricGain: 0 })
      this.go(opens + breath * 0.709614, 3, { abduct: 0 })
      this.go(t1, 3, { voicing: 1, aspiration: 0.00799656 })
    } else if (c.voiced && next?.vowel) {
      this.go(t1, 3, { fricGain: gain * 0.647304 * 3.800553 * (s.p === 'G' ? 0.907213 : 1), abduct: 0 })
      this.go(t1 + 0.01304, 3, { fricGain: 0 })
    }
  }
  // CH, JH: a stop that opens into a hiss.
  both(s, c) {
    this.stop(s, c)
  }
  hissAfter(s, c) {
    const t = s.t0 + s.dur * 0.251319
    const folds = c.voiced ? { voicing: 0.464283, abduct: 0.394152 } : { voicing: 0, abduct: 0.653486 }
    this.go(t, 2, { tipPlace: c.at, tipDeg: 0.874461, lipAp: 0.9, lipLen: 0.103771, fricGain: c.after, ...folds })
  }
  hissEnds(s, c) {
    this.go(s.t1, 2, { fricGain: 0 })
    if (!s.next?.vowel) return
    this.go(s.t1, 3, { fricGain: c.after, abduct: 0 })
    this.go(s.t1 + 0.022266, 3, { fricGain: 0 })
  }

  // S, Z, SH, ZH, F, V, TH, DH.
  hiss(s, c) {
    const { t0, t1, next } = s
    const lips = this.nextLips(s)
    const starts = !s.inside
    const the = s.p === 'DH' && !starts && (s.inside.vowel || s.inside.c.voiced) // DH after a sound with voice
    let degree = 0.9
    if (c.at === TEETH) degree = the ? 0.991729 : 1.0021
    const to = this.closed(s, c, degree)
    if (c.at === BEHIND) Object.assign(to, { lipAp: 0.9, lipLen: 0.103771 })
    else if (c.at === RIDGE) to.lipAp = Math.max(lips.lipAp, 0.901057)
    const gain = c.gain * (s.p !== 'DH' ? 1 : starts ? 0.697149 : 1.070112)
    const voicing = !c.voiced ? 0 : the ? 0.457832 : s.p === 'DH' && starts ? 0.511664 : 0.464283
    const abduct = !c.voiced ? 0.653486 : the ? 0.386415 : 0.394152 // the folds are a little open, for the air

    const [speed, factor] = c.by === 'tip' ? [TIP_SPEED, 0.9926261538461538] : [LIP_SPEED, 0.752844]
    const need = this.nearTime(s, speed, factor)
    const lead = Math.max(starts ? 0.068 : 0, c.at === TEETH ? 0.045061 : 0.030309, need)
    this.go(t0 - lead, 2, { ...to, velum: 0, ...this.pulled(s) })
    this.go(t0 - (starts ? 0 : 0.02), 2, { abduct })
    const [fricFreq, pkHz, pkDb] = c.hiss
    this.go(t0, 2, { voicing, aspiration: 0, fricGain: gain, fricFreq, pkHz, pkDb })
    this.go(t1, 2, { ...this.opened(s, c), ...(c.at === BEHIND ? this.free(s, lips) : {}) })
    if (next?.vowel) {
      this.go(t1, 3, { fricGain: gain, abduct: 0 })
      this.go(t1 + 0.012, 3, { fricGain: 0 })
    } else this.go(t1, 2, { fricGain: 0, voicing: next?.c.voiced ? 1 : 0, abduct: next?.c.voiced ? 0 : abduct })
  }

  // M, N, NG: the mouth is shut and the nose is open.
  nasal(s, c) {
    const { t0, t1, next } = s
    this.go(t0 - this.leadOf(s, c, 1.45), 2, { ...this.closed(s, c, 1.45), ...this.pulled(s) })
    this.go(t0 - (s.beforeA ? 0.071443 : s.word.func ? 0.066841 : 0.07), 2, { velum: 1 })
    this.go(t0, 2, { voicing: 1, aspiration: 0.00799656, fricGain: 0, abduct: 0 })
    this.go(t1 - this.openTime(c, 1.45), 2, this.opened(s, c))
    if (next?.c?.kind === 'nasal') return
    const hard = this.shutsNose(next)
    const needsAir = ['stop', 'both', 'hiss'].includes(next?.c?.kind)
    this.go(t1 - (hard ? -0.006256 : needsAir ? 0.029342 : 0.04), 2, { velum: hard ? -1.593756 : 0 })
    if (hard) this.go(t1 + 0.03, 2, { velum: 0 })
  }

  // L, R, W, Y: the mouth comes near and does not close.
  open(s, c) {
    const { t0, t1, prev, next } = s
    const speed = { L: TIP_SPEED, R: TIP_SPEED, W: LIP_SPEED, Y: BODY_SPEED }[s.p]
    const lead = (least) => Math.max(least, this.nearTime(s, speed))
    this.go(t0, 2, { voicing: 1, aspiration: 0.00799656, fricGain: 0, abduct: 0 })
    if (s.p === 'L') {
      const tip = { tipPlace: 0.87, tipDeg: 0.856476 }
      const body = { bodyPlace: 0.499121, bodyDeg: 0.748419, ...pick(this.shape('AO', 0.12909), BEND) }
      const atEnd = !(next?.vowel && next.word === s.word)
      this.go(t0 - lead(0.041876), 2, { ...tip, lateral: 0.50099 * (atEnd ? 1.116784 : 1) })
      // After K or G the back of the tongue must first open.
      this.go(prev?.c?.at === SOFT_PALATE ? t0 + 0.021019 : t0 - lead(0.041876), 2, body)
      this.go(t1, 2, { ...this.free(s, { tipDeg: 0, bodyDeg: 0 }), lateral: 0 })
    } else if (s.p === 'R') {
      const shape = { ...this.shape('ER'), tipPlace: 0.728797, tipDeg: 0.678412, lipAp: 0.640773, lipLen: 0.128122 }
      this.go(t0 - Math.max(lead(0.03), s.inside?.breath || 0), 2, { ...shape, lateral: 0.062663 })
      this.go(t1, 2, { ...this.free(s, { ...this.nextLips(s), tipDeg: 0 }), lateral: 0 })
    } else {
      const shape = { ...this.shape(c.like), ...c.but }
      const after = this.free(s, { ...this.nextLips(s), bodyDeg: 0 })
      this.go(t0 - lead(0.042353), 2, shape)
      if (s.p === 'Y' || !next?.vowel) return this.go(t1 - 0.027518 * s.dur, 2, after)
      // W opens slowly into its vowel.
      const from = pick(shape, Object.keys(after))
      const t = t1 - 0.509216 * s.dur
      for (let j = 1; j <= 7; j++) this.go(t + ((j - 1) * 0.070851) / 7, 2, mixed(from, after, j / 7))
    }
  }

  // H: open vocal folds. After a silence they open in 80 ms, so the noise grows evenly.
  breath(s) {
    const { t0, t1, inside: a } = s
    const quiet = { aspiration: 0, fricGain: 0 }
    if (a) this.go(t0 - 0.01, 2, { voicing: a.vowel || a.c.voiced ? 0.535229 : 0, ...quiet, abduct: 0.854576 })
    else {
      this.go(t0 - 0.040944, 2, { voicing: 0, ...quiet })
      H_OPENS.forEach((abduct, j) => this.go(t0 - 0.040944 + j * 0.01025975, 2, { abduct }))
    }
    if (s.next?.vowel) this.go(t1, 3, { abduct: 0 })
  }

  // The strength of each syllable (dB against a stressed one); a phrase gets weaker to its end.
  strength(all) {
    for (const s of all) {
      if (!s.vowel) continue
      const E = s.word.func ? -1.62931 : [-2.558321, 0, -0.897021][s.stress]
      let o = s
      while (o.prev?.c && o.prev.word === s.word) o = o.prev
      const from = all.find((q) => q.phrase === s.phrase).t0
      const to = all.findLast((q) => q.phrase === s.phrase && q.vowel).t0
      const u = to > from ? Math.min(1, Math.max(0, (o.t0 - from) / (to - from))) : 1
      const falls = 0.208187 + (-1.596415 - 0.208187) * u + (s.lastVowel ? -0.802043 : 0)
      this.go(o.t0 - 0.02, 0, { effort: 10 ** ((E * (1 - 0.281358) + falls) / 20), Rd: 0.662068 * (1 - 0.094238 * E) })
    }
  }
  // The end of a phrase. A last S or T keeps its hiss for 25 ms.
  silence(s) {
    const c = s.c
    const airy = ['stop', 'both', 'hiss'].includes(c?.kind)
    const held = c?.kind === 'stop' && !c.voiced ? 1 - 0.016407 : 1
    const folds = airy ? { abduct: (c.voiced ? 0.584243 / 2 : 0.584243) * held } : { fricGain: 0, abduct: 0 }
    this.go(s.t1, 4, { voicing: 0, aspiration: 0, ...folds })
    if (airy) this.go(s.t1 + 0.024872, 4, { fricGain: 0, abduct: 0 })
    this.go(s.t1 + 0.04, 4, { ...REST, lipAp: 0.6 })
  }
}
const H_OPENS = [
  0.0775896537292, 0.113036037706, 0.16243643166, 0.230529775945, 0.323654257714, 0.450344483233, 0.62212619225,
  0.854576,
]

// The targets of the plan -> where everything is at each time. Lips and tongue are heavy: springs that do not swing
// (rad/s).
// The folds and the breath follow in a few ms (s). The colour of the hiss jumps.
const SPRING = {
  q0: 29.352914 * 1.38, q1: 31.342438 * 1.38, q2: 29.089247 * 1.38, q3: 30.366003 * 1.38, lipAp: LIP_SPEED,
  lipLen: 40.135936, tipPlace: 84.775016, tipDeg: TIP_SPEED, bodyPlace: 60.873504, bodyDeg: BODY_SPEED,
  velum: 26.709804,
}
const FOLLOW = {
  effort: 0.02, voicing: 0.008, aspiration: 0.008, abduct: 0.012, fricGain: 0.006, Rd: 0.03, lateral: 0.012,
}

// list: the moves; at(t) must be called with rising t. Gives the state at time t (s).
function follow(list) {
  const dt = 32 / 48000 // s
  const springs = Object.entries(SPRING)
  const slow = Object.entries(FOLLOW).map(([k, time]) => [k, 1 - Math.exp(-dt / time)])
  const aim = { ...REST, effort: 1, voicing: 0, aspiration: 0, abduct: 0, fricGain: 0, Rd: 0.662068, lateral: 0 }
  Object.assign(aim, { fricFreq: 5000, pkHz: 4000, pkDb: 0 })
  const x = { ...aim }
  const speed = pick(REST, Object.keys(REST))
  for (const k in speed) speed[k] = 0
  let next = 0
  let now = 0
  return (t) => {
    while (now < t) {
      while (next < list.length && list[next].t <= now) Object.assign(aim, list[next++].to)
      for (let half = 0; half < 2; half++) {
        for (const [k, w] of springs) {
          speed[k] += (w * w * (aim[k] - x[k]) - 2 * w * speed[k]) * (dt / 2)
          x[k] += (speed[k] * dt) / 2
        }
      }
      for (const k of ['tipDeg', 'bodyDeg', 'lipAp', 'velum']) x[k] = Math.max(0, x[k])
      for (const [k, share] of slow) x[k] += (aim[k] - x[k]) * share
      now += dt
    }
    return { ...x, fricFreq: aim.fricFreq, pkHz: aim.pkHz, pkDb: aim.pkDb }
  }
}

// The plan of one sentence at the phone times of part 3: a function of the time (s) that gives the state of the mouth.
function planned(vowels, phrases, phones) {
  const { list, sounds } = new MouthPlan(vowels).moves(phrases)
  const from = sounds.flatMap((s) => [s.t0, s.t1])
  const to = phones.flatMap((s) => [s.t0, s.t1])
  const last = from.length - 1
  const moved = (t) => {
    if (t <= from[0]) return to[0] + t - from[0]
    if (t >= from[last]) return to[last] + t - from[last]
    let i = 1
    while (from[i] < t) i++
    if (from[i] - from[i - 1] < 1e-9) return to[i]
    return to[i - 1] + ((t - from[i - 1]) / (from[i] - from[i - 1])) * (to[i] - to[i - 1])
  }
  const all = list.map((m) => ({ ...m, was: m.t, t: Math.max(0, moved(m.t)) }))
  return follow(all.sort((a, b) => a.t - b.t || a.rank - b.rank || a.was - b.was))
}
// ==== 5. The network: from the plan to the numbers of the tube ====

// The numbers for the audio thread, piece by piece: 27 tracks with a value for each 10 ms, and the pulses of the folds.
export class Tracks {
  constructor(speaker, score, fs) {
    const { voice, mouth } = speaker
    Object.assign(this, { speaker, score, fs, outputs: mouth.outputs })
    // Two of the outputs, slackness and level, go to the pulses.
    this.names = mouth.outputs.map((o) => o.name).filter((name) => name !== 'Rd' && name !== 'logA')
    this.mouths = score.sentences.map((s) => new MouthNetwork(speaker, s))
    this.stops = this.mouths.flatMap(({ stops }, i) => stops.map((s) => {
      const at = score.sentences[i].at * STEP
      return { ...s, from: at + s.from, open: at + s.open }
    }))
    this.done = 0 // steps
    this.pulse = 0
    this.sentence = 0
    this.filters = speaker.filters[fs] ||= colours(voice, fs)
  }
  // The score of geckospeach-core.js, with empty tracks.
  empty() {
    const { voice } = this.speaker
    const { closings, steps } = this.score
    const n = closings.length
    return {
      slices: Math.round((voice.slices * this.fs) / 48000),
      returnPhase: voice.returnPhase,
      humLevel: voice.humLevel,
      roomLevel: voice.roomLevel,
      burst: voice.burst,
      ...this.filters,
      tracks: Object.fromEntries(this.names.map((name) => [name, new Float32Array(steps)])),
      pulses: {
        times: Float64Array.from(closings),
        slack: new Float32Array(n),
        level: new Float32Array(n).fill(-12),
        weights: new Float32Array(5 * n),
      },
      stops: this.stops,
    }
  }
  // The next steps, or null at the end.
  next(count) {
    const { closings, sentences, steps } = this.score
    const from = this.done
    if (from >= steps) return null
    count = Math.min(count, steps - from)
    const rows = new Float32Array(this.names.length * count) // all values of the first track, then of the second ...
    const firstPulse = this.pulse
    const slack = []
    const level = []
    const weights = []
    for (let c = 0; c < count; c++) {
      const step = from + c
      if (this.sentence + 1 < sentences.length && step >= sentences[this.sentence + 1].at) {
        this.mouths[this.sentence++] = null // its memory is free again
      }
      const mouth = this.mouths[this.sentence]
      const k = step - sentences[this.sentence].at
      const now = k >= mouth.steps ? this.last : mouth.smooth(k) // after a sentence the mouth stays where it is
      const before = this.last || now
      let row = 0
      this.outputs.forEach(({ name, range }, j) => {
        if (name === 'Rd' || name === 'logA') return
        let v = valueOf(name, range, now[j])
        if (name === 'place') v = (v + 0.5) / this.speaker.voice.places
        rows[row++ * count + c] = v
      })
      while (this.pulse < closings.length && (closings[this.pulse] <= step * STEP || step === steps - 1)) {
        const f = clip(closings[this.pulse] / STEP - (step - 1), 0, 1)
        const between = (j) => before[j] + f * (now[j] - before[j])
        const [Rd, logA] = [between(20), between(21)]
        const period = this.pulse + 1 < closings.length ? closings[this.pulse + 1] - closings[this.pulse] : 0.008
        slack.push(valueOf('Rd', this.outputs[20].range, Rd))
        level.push(logA)
        weights.push(...this.pulseWeights(Rd, logA, period))
        this.pulse++
      }
      this.last = now
    }
    this.done += count
    const row = (list) => Float32Array.from(list)
    return { from, count, rows, firstPulse, slack: row(slack), level: row(level), weights: row(weights) }
  }
  // How much of each stored pulse curve: from the slackness, the level and the period of this pulse.
  pulseWeights(Rd, logA, period) {
    const l = clip(logA, -6, 1) + 2.5
    const p = 3 * clip(Math.log(Math.max(period, 0.002) / 0.008), -1, 1)
    const terms = [Rd, l, p, Rd * Rd, l * l, p * p, Rd * l, Rd * p, l * p]
    const size = Math.exp(clip(logA, -12, 3))
    const share = [0, 1, 2, 3].map((j) => size * sum(terms.map((v, i) => v * this.speaker.voice.pulse.weights[i][j])))
    return [size, ...share]
  }
}
// The network gives any number; each track has its limits.
function valueOf(name, range, raw) {
  if (range) return range[0] + (range[1] - range[0]) / (1 + Math.exp(-raw))
  if (/^n/.test(name)) return clip(raw, -9, 2) // ln of the size of a noise band
  return 0.5 * Math.tanh(raw) // q4, q5: small bends of the tongue, cm
}

// Weights for a smooth mean of n steps.
const softMean = (n) => {
  const w = Array.from({ length: n }, (_, i) => 0.5 - 0.5 * Math.cos((2 * Math.PI * (i + 1)) / (n + 1)))
  return w.map((x) => x / sum(w))
}
const [MEAN3, MEAN7] = [softMean(3), softMean(7)]

// One sentence. Each step sees the sounds round it, their times, the pitch and the plan.
class MouthNetwork {
  constructor(speaker, { phones, phrases, closings, duration, plan }) {
    this.net = speaker.mouth
    this.plan = plan
    this.steps = Math.floor(duration * 100) + 2
    // The sounds with the silences between them, without gaps.
    const data = wordData(phrases)
    const list = []
    const add = (p, t0, t1, word) => list.push({ p, t0, t1, code: this.net.phones[p], ...word })
    const silence = { stress: 0, first: 0, last: 0, small: 0, beforePause: 0 }
    phones.forEach(({ p, t0, t1 }, i) => {
      const end = list.at(-1)?.t1 ?? 0
      if (t0 - end > 0.02) add('_', end, t0, silence)
      else if (list.length) list.at(-1).t1 = t0
      add(p, t0, t1, data[i])
    })
    const end = phones.at(-1).t1
    if (duration - end > 0.02) add('_', end, duration, silence)
    list.forEach((s, i) => (s.t1 = list[i + 1]?.t0 ?? Math.max(duration + 0.02, s.t1)))
    this.sounds = list
    this.stops = stopsOf(list, speaker.releases)
    this.pitch = this.pitchOf(closings)
    this.inputs = []
    this.plans = []
    this.firsts = []
    this.raws = []
  }

  // ln of the pitch at each step, less that of this man.
  pitchOf(closings) {
    const last = closings.length - 2
    const middle = (k) => (closings[k] + closings[k + 1]) / 2
    const f0 = (k) => 1 / (closings[k + 1] - closings[k])
    let k = 0
    const raw = Array.from({ length: this.steps }, (_, i) => {
      const t = i * STEP
      while (k < last && middle(k + 1) <= t) k++
      if (t <= middle(0)) return f0(0)
      if (k >= last) return f0(last)
      return f0(k) + ((f0(k + 1) - f0(k)) * (t - middle(k))) / (middle(k + 1) - middle(k))
    })
    return raw.map((_, i) => {
      const mean = sum(MEAN7.map((w, j) => w * raw[clip(i + j - 3, 0, raw.length - 1)]))
      return Math.log(mean / 120) / 0.25 - this.net.mid
    })
  }

  // The numbers that the network sees at one step. The order must be that of the training.
  input(i) {
    if (this.inputs[i]) return this.inputs[i]
    const { sounds, pitch, steps } = this
    const t = i * STEP
    const k = Math.max(0, sounds.findLastIndex((s) => s.t0 <= t))
    const s = sounds[k]
    const near = (d) => sounds[clip(k + d, 0, sounds.length - 1)]
    const x = []
    for (let d = -2; d <= 2; d++) x.push(...(sounds[k + d]?.code || this.net.phones._))
    const since = t - s.t0
    const until = s.t1 - t
    const part = clip(since / (s.t1 - s.t0), 0, 1)
    for (let j = 0; j < 5; j++) x.push(Math.max(0, 1 - Math.abs(part * 4 - j)))
    for (const time of [since, until]) x.push(Math.exp(-Math.max(time, 0) / 0.015), Math.exp(-Math.max(time, 0) / 0.05))
    for (let d = -1; d <= 1; d++) {
      const q = sounds[k + d]
      x.push(Math.log(clip(q ? q.t1 - q.t0 : 0.1, 0.02, 0.5) / 0.08))
    }
    const a = Math.max(0, i - 1)
    const b = Math.min(steps - 1, i + 1)
    x.push(pitch[i], (5 * (pitch[b] - pitch[a])) / (b - a))
    x.push(near(-1).stress, s.stress, near(1).stress, s.first, s.last, s.small, s.beforePause)
    x.push(Math.min(t, 0.5) * 4, clip((steps - 1) * STEP - t, 0, 0.5) * 4)
    // How near the release of a P, T or K is, before and after it, and how hard the mouth is shut.
    let [before, after, depth] = [0, 0, 0]
    for (const q of this.stops) {
      if (t >= q.open) after = Math.exp(-(t - q.open) / 0.03)
      else if (t >= q.from) [before, depth] = [Math.exp(-(q.open - t) / 0.03), q.depth / 40]
    }
    x.push(before, after, depth, ...this.planAt(i).map((v) => 0.4 * v))
    return (this.inputs[i] = x)
  }
  planAt(i) {
    while (this.plans.length <= i) this.plans.push(planInputs(this.plan(this.plans.length * STEP), this.net.outputs))
    return this.plans[i]
  }

  // Three layers. The second one also sees 40 ms before and 40 ms after.
  firstLayer(i) {
    i = Math.max(0, i)
    return (this.firsts[i] ||= layer(this.net.first, this.input(Math.min(i, this.steps - 1))).map(Math.tanh))
  }
  raw(i) {
    i = Math.max(0, i)
    if (this.raws[i]) return this.raws[i]
    const { around, second, last, planGain } = this.net
    const now = this.firstLayer(i)
    const three = [...this.firstLayer(i - 4), ...now, ...this.firstLayer(i + 4)]
    const h = layer(around, three).map((v, j) => now[j] + Math.tanh(v))
    const more = layer(second, h)
    const plan = this.planAt(Math.min(i, this.steps - 1))
    const y = layer(last, h.map((v, j) => v + Math.tanh(more[j])))
    return (this.raws[i] = y.map((v, j) => v + (j < plan.length ? plan[j] * planGain[j] : 0)))
  }
  // A mean over some steps: the mouth is slow (7 steps); the breath, the hiss and the pulses are quick (3).
  smooth(i) {
    const slow = MEAN7.map((_, k) => this.raw(i + k - 3))
    return this.net.outputs.map((_, j) =>
      j < 12 || j > 26 ? sum(MEAN7.map((w, k) => w * slow[k][j])) : sum(MEAN3.map((w, k) => w * slow[k + 2][j])))
  }
}

// The state of the plan -> what the network would give for it, in the order of its outputs.
function planInputs(state, outputs) {
  const round = (v) => Math.round(v * 1e4) / 1e4
  const s = Object.fromEntries(Object.entries(state).map(([k, v]) => [k, round(v)]))
  const voice = round(state.voicing * state.effort)
  const ln = (v) => Math.log(v + 1e-3)
  const lips = (1.4 - clip(s.lipAp, 0, 1.4)) / 1.4
  let place = s.tipDeg > s.bodyDeg ? s.tipPlace * 43 : s.bodyPlace * 43 // the narrowest place makes the hiss
  if (lips > s.tipDeg && lips > s.bodyDeg) place = 42
  const values = [
    s.q0, s.q1, s.q2, s.q3, s.lipAp, s.lipLen, s.tipPlace, s.tipDeg, s.bodyPlace, s.bodyDeg,
    1.2 * s.velum ** 2, s.lateral, ln(0.6 * s.aspiration + 0.15 * s.abduct), ln(0.03 * voice), ln(0.4 * s.fricGain),
    ln(0.05 * s.fricGain), place,
    s.fricFreq, s.pkHz, s.pkDb, s.Rd,
  ]
  const raw = values.map((v, j) => {
    const [low, high] = outputs[j].range
    const part = clip((v - low) / (high - low), 0.02, 0.98)
    return Math.log(part / (1 - part))
  })
  return [...raw, Math.log(0.25 * voice * (1 - 0.8 * Math.min(s.abduct, 1)) + 3e-3)]
}

// For each sound: the stress of its syllable, first or last of the word, a small word, the end of a phrase.
function wordData(phrases) {
  return phrases.flatMap(({ words }) => words.flatMap(({ phones, func }, w) => {
    const vowels = phones.flatMap((q, i) => (VOWELS.has(q.p) ? [i] : []))
    const lastVowel = vowels.at(-1) ?? 0
    return phones.map((_, i) => ({
      stress: one(phones[vowels.find((v) => v >= i) ?? lastVowel].stress === 1),
      first: one(i === 0),
      last: one(i === phones.length - 1),
      small: one(func),
      beforePause: one(w === words.length - 1 && i >= lastVowel),
    }))
  }))
}

// When P, T, K, B, D, G, CH, JH open, and how hard they shut (dB): from a table of real ones with the same neighbours.
function stopsOf(sounds, releases) {
  const kind = (p) => {
    if (!p || p === '_') return '_'
    if (/^(M|N|NG)$/.test(p)) return 'N'
    if (/^[LRWY]$/.test(p)) return 'G'
    if (CONSONANT[p]) return CONSONANT[p].kind === 'hiss' || p === 'HH' ? 'F' : 'S'
    return 'V'
  }
  return sounds.flatMap(({ p, t0, t1, stress, first }, i) => {
    const row = releases[p]
    if (!row) return []
    const before = /^[RWY]$/.test(sounds[i - 1]?.p) ? 'V' : kind(sounds[i - 1]?.p)
    const after = kind(sounds[i + 1]?.p)
    const [depth, a, b] = row[before + after + stress + first] || row[after]
    if (depth < 6) return []
    const length = t1 - t0
    const open = t0 + Math.min(Math.max(a + b * length, 0.012), Math.max(0.012, length - 0.002))
    return [{ from: t0, open, voiced: CONSONANT[p].voiced, depth }]
  })
}

// ==== 6. Filters: the fixed colours of this voice ====

const mel = (hz) => 2595 * Math.log10(1 + hz / 700) // the scale of the ear

// Colours are sums of cosines over the mel scale up to 8000 Hz, in ln. -> lists of numbers for the audio thread.
function colours({ colours: c, pulse }, fs) {
  const wave = (sizes, first) => (x) => clip(sum(sizes.map((v, k) => v * Math.cos(Math.PI * (k + first) * x))), -3, 3)
  const band = (k) => (x) => Math.log(Math.max(1e-9, 1 - Math.abs(x * 5 - 0.5 - k)))
  // 24 harmonics -> one period of a pulse in 257 points
  const curve = (h) => Float64Array.from({ length: 257 }, (_, i) => {
    let s = 0
    for (let k = 1; k <= 24; k++) {
      const a = (2 * Math.PI * k * i) / 256
      s += (h[k - 1] * Math.cos(a) + h[k + 23] * Math.sin(a)) / Math.sqrt(k)
    }
    return s
  })
  return {
    filters: {
      microphone: evenFilter(wave(c.microphone, 1), fs, 512),
      breath: quickFilter(wave(c.breath, 0), fs, 256),
      hiss: quickFilter(wave(c.hiss, 0), fs, 128),
      room: quickFilter(wave(c.room, 0), fs, 512),
      bands: [0, 1, 2, 3, 4].map((k) => evenFilter(band(k), fs, 256)),
    },
    pulseShapes: [pulse.base, ...pulse.shapes].map(curve),
  }
}
const N = 2048 // frequencies from 0 to fs
const cosines = Float64Array.from({ length: N }, (_, i) => Math.cos((2 * Math.PI * i) / N))
const lnGains = (gain, fs) =>
  Float64Array.from({ length: N / 2 + 1 }, (_, i) => gain(Math.min(1, mel((i * fs) / N) / mel(8000))))
// The numbers of a filter with these gains: the sum of all cosines, at time q.
function atTime(gains, q) {
  let s = 0
  for (let i = 0; i <= N / 2; i++) s += gains[i] * (i % (N / 2) ? 2 : 1) * cosines[(i * q) % N]
  return s / N
}
// The same delay for all frequencies.
function evenFilter(gain, fs, taps) {
  const gains = lnGains(gain, fs).map(Math.exp)
  return Float64Array.from({ length: taps }, (_, i) => {
    const q = Math.abs(i - taps / 2)
    return atTime(gains, q) * (0.5 + 0.5 * Math.cos(Math.PI * Math.max(0, (4 * q) / taps - 1))) // soft ends
  })
}
// No delay (minimum phase, by the cepstrum).
function quickFilter(gain, fs, taps) {
  const gains = lnGains(gain, fs)
  const c = Float64Array.from({ length: taps }, (_, q) => atTime(gains, q) * (q ? 2 : 1))
  const h = new Float64Array(taps)
  h[0] = Math.exp(c[0])
  for (let n = 1; n < taps; n++) {
    for (let k = 1; k <= n; k++) h[n] += (k * c[k] * h[n - k]) / n
  }
  return h
}
