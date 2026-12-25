#!/usr/bin/env python3
"""Prototype: a waveform that evolves by reaction-diffusion (Turing patterns).

One cycle of the waveform is a ring. A Swift-Hohenberg equation evolves the
ring slowly while an oscillator reads round it at audio rate:

    du/dt = rate * (L u + focus cos(x) u + asymmetry u^2 - u^3 - unrest v)
    dv/dt = rate * RECOVERY * (u - v)

L acts on each harmonic h of the ring:

    d(h) = ((1 - (h/harmonic)^2) / width)^2
    L(h) = drive - d / (1 + d / cap) + i turn(h),   cap = drive + 1/edge

    turn(h) = drift h^3 / (1 + |drift| h^3 / DRIFT_LIMIT)

The limit on turn keeps the top harmonics from spinning so fast that the
nonlinear step diverges. Plain Swift-Hohenberg is edge = 0 (no cap) and unrest = 0. It is dull, because
overtones are damped as h^4, and it freezes. Edge caps that damping. Unrest is
a slow recovery field that keeps the pattern moving.

The linear part is advanced exactly per harmonic and the rest with a second
order exponential Runge-Kutta step (ETD2RK), so there is no diffusion limit on
the time step. The mean of the ring is held at zero.

    scripts/turing-wave-prototype.py --output-dir DIR            # the whole set
    scripts/turing-wave-prototype.py --output-dir DIR --name x --harmonic 7 ...
"""

import argparse
import dataclasses
import json
import os
import wave
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

RING = 256
HARMONICS = 63  # RING > 4 * HARMONICS, so the cubic term cannot alias
TABLE = 2048
RECOVERY = 0.2
DRIFT_LIMIT = 5.0


@dataclasses.dataclass(frozen=True)
class Params:
    harmonic: float = 5.0
    drive: float = 0.5
    width: float = 1.0
    asymmetry: float = 0.5
    rate: float = 20.0
    drift: float = 0.0
    focus: float = 0.5
    edge: float = 0.0
    unrest: float = 0.0
    seed: int = 1
    seed_level: float = 0.05  # what velocity would set
    harmonic_end: float | None = None  # sweeps harmonic over the note


def linear(p, harmonic):
    h = np.arange(HARMONICS + 1)
    damping = ((1 - (h / harmonic) ** 2) / p.width) ** 2
    if p.edge > 0:
        damping = damping / (1 + damping / (max(p.drive, 0) + 1 / p.edge))
    growth = p.drive - damping
    turn = p.drift * h ** 3
    turn = turn / (1 + np.abs(turn) / DRIFT_LIMIT)
    return p.rate * (growth + 1j * turn)


def coefficients(p, harmonic, dt):
    z = linear(p, harmonic) * dt
    e = np.exp(z)
    small = np.abs(z) < 1e-3
    safe = np.where(small, 1, z)
    phi1 = np.where(small, 1 + z / 2 + z * z / 6, (e - 1) / safe)
    phi2 = np.where(small, 0.5 + z / 6 + z * z / 24, (e - 1 - z) / safe ** 2)
    return e, dt * phi1, dt * phi2


def ring_of(spectrum, size):
    full = np.zeros(size // 2 + 1, complex)
    full[: len(spectrum)] = spectrum
    return np.fft.irfft(full, size) * size


def uniform(seed, count):
    """splitmix64, so that plugins/dapple can start from the same pattern."""
    mask = (1 << 64) - 1
    out = []
    for i in range(count):
        z = (seed * 0xD1342543DE82EF95 + (i + 1) * 0x9E3779B97F4A7C15) & mask
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & mask
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & mask
        out.append(((z ^ (z >> 31)) >> 11) / 2 ** 53)
    return np.array(out)


def start(p):
    h = np.arange(HARMONICS + 1)
    phase = 2 * np.pi * uniform(p.seed, HARMONICS + 1)
    u = np.exp(1j * phase) / np.maximum(h, 1)
    u[0] = 0
    return u * p.seed_level / np.abs(ring_of(u, RING)).max()


def evolve(p, seconds, frame_rate=400, substeps=None):
    """Harmonic amplitudes (complex, one row per frame)."""
    if substeps is None:
        speed = p.rate * (abs(p.drive) + p.focus + p.asymmetry ** 2 + p.unrest + 1)
        substeps = max(1, int(np.ceil(speed / frame_rate / 0.1)))
    dt = 1 / frame_rate / substeps
    bias = p.focus * np.cos(2 * np.pi * np.arange(RING) / RING)

    def rest(spectrum, v):
        u = ring_of(spectrum, RING)
        n = np.fft.rfft(u * (bias + u * (p.asymmetry - u)))[: HARMONICS + 1] / RING
        n[0] = 0
        return p.rate * (n - p.unrest * v)

    frames = int(seconds * frame_rate) + 2
    out = np.empty((frames, HARMONICS + 1), complex)
    u = start(p)
    v = np.zeros_like(u)
    keep = np.exp(-p.rate * RECOVERY * dt)
    step = coefficients(p, p.harmonic, dt)
    for i in range(frames):
        out[i] = u
        if p.harmonic_end is not None:
            q = p.harmonic * (p.harmonic_end / p.harmonic) ** (i / frames)
            step = coefficients(p, q, dt)
        e, a1, a2 = step
        for _ in range(substeps):
            n0 = rest(u, v)
            mid = e * u + a1 * n0
            # v follows u exactly for u held at its mean over the step.
            before = u
            after = keep * v + (1 - keep) * (u + mid) / 2
            u = mid + a2 * (rest(mid, after) - n0)
            v = keep * v + (1 - keep) * (before + u) / 2
    if not np.isfinite(out).all():
        raise FloatingPointError(f"diverged: {p}")
    return out


def render(spectra, hz, seconds, frame_rate=400, sample_rate=48000):
    limit = min(HARMONICS, int(0.45 * sample_rate / hz))
    tables = np.array([ring_of(s[: limit + 1], TABLE) for s in spectra])
    tables = np.hstack([tables, tables[:, :1]])
    n = np.arange(int(seconds * sample_rate))
    at = n / sample_rate * frame_rate
    row = at.astype(int)
    row_part = at - row
    pos = (n * hz / sample_rate) % 1 * TABLE
    col = np.minimum(pos.astype(int), TABLE - 1)
    col_part = pos - col

    def read(r):
        return tables[r, col] * (1 - col_part) + tables[r, col + 1] * col_part

    audio = read(row) * (1 - row_part) + read(row + 1) * row_part
    fade = int(0.01 * sample_rate)
    audio[:fade] *= np.linspace(0, 1, fade)
    audio[-fade * 5:] *= np.linspace(1, 0, fade * 5)
    return audio


def describe(spectra, frame_rate=400):
    mag = np.abs(spectra)
    level = np.sqrt((mag ** 2).sum(1) * 2)
    h = np.arange(HARMONICS + 1)
    last = mag[-1]
    power = last ** 2
    total = power.sum()
    if total < 1e-12:
        return {"level": 0.0}
    late = mag[len(mag) // 2:]
    # How far the magnitude spectrum travels per second over the second half.
    travel = np.sqrt((np.diff(late, axis=0) ** 2).sum(1)).sum()
    travel /= np.sqrt((late ** 2).sum(1)).mean() * len(late) / frame_rate
    ring = ring_of(spectra[-1], RING)
    return {
        "level": round(float(level[-1]), 3),
        "peak": round(float(np.abs(ring).max()), 3),
        "strongest": int(last.argmax()),
        "h1_db": round(float(20 * np.log10(last[1] / last.max() + 1e-12)), 1),
        "centroid": round(float((h * power).sum() / total), 2),
        "within_40db": int((last > last.max() * 0.01).sum()),
        "attack_s": round(float((level > 0.9 * level.max()).argmax() / frame_rate), 3),
        "movement": round(float(travel), 3),
    }


def write_wav(path, audio, sample_rate=48000):
    data = (np.clip(audio, -1, 1) * 32767).astype("<i2")
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(sample_rate)
        f.writeframes(data.tobytes())


BASE = Params()
SWEEPS = {
    "harmonic": [2, 3.5, 5, 8, 13],
    "drive": [-0.3, 0.1, 0.5, 1.5, 4],
    "width": [0.3, 1, 3, 10],
    "asymmetry": [0, 0.5, 1.5, 3],
    "rate": [5, 20, 100, 400],
    "drift": [0, 0.0003, 0.003, 0.03],
    "focus": [0, 0.2, 0.5, 2],
    "edge": [0, 0.3, 1, 3, 10],
    "unrest": [0, 0.3, 1, 3],
}

PRESETS = {
    "bloom": Params(harmonic=6, drive=0.4, width=2, edge=1, rate=8, focus=0.8,
                    seed=6, seed_level=0.005),
    "talker": Params(harmonic=7.4, drive=0.3, width=0.9, asymmetry=0.45, focus=1.9,
                     edge=1.6, unrest=2.4, rate=20, seed=6),
    "wobble": Params(harmonic=1.9, drive=1, width=5.6, asymmetry=0.14, focus=1.9,
                     edge=2.2, unrest=2.9, rate=20, seed=1),
    "swarm": Params(harmonic=12.6, drive=0.95, width=5.5, asymmetry=1.2, focus=1.4,
                    edge=3, unrest=3, rate=8, seed=3),
    "shimmer": Params(harmonic=4, drive=0.8, width=3, asymmetry=0.6, focus=1,
                      edge=2, drift=0.003, rate=20, seed=2),
    "slow-merge": Params(harmonic=5, drive=1.5, width=1, focus=0.5, edge=3, rate=20,
                         seed=16),
    "pluck": Params(harmonic=5, drive=-0.15, width=6, asymmetry=0.3, focus=0.1,
                    edge=3, rate=15, seed_level=1.5),
}


def job(args):
    name, params, hz, seconds, path = args
    spectra = evolve(params, seconds)
    audio = render(spectra, hz, seconds)
    # One gain for each file: levels are in the report, not the audio.
    write_wav(path, 0.6 * audio / max(np.abs(audio).max(), 1e-9))
    return name, describe(spectra)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--output-dir", type=Path, required=True)
    ap.add_argument("--name", help="render one sound with this name instead of the set")
    ap.add_argument("--hz", type=float, default=110)
    ap.add_argument("--seconds", type=float, default=4)
    for field in dataclasses.fields(Params):
        kind = int if field.name == "seed" else float
        ap.add_argument("--" + field.name.replace("_", "-"), type=kind,
                        default=field.default)
    args = ap.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    p = Params(**{f.name: getattr(args, f.name) for f in dataclasses.fields(Params)})

    if args.name:
        jobs = [(args.name, p)]
    else:
        jobs = [(f"preset-{key}", value) for key, value in PRESETS.items()]
        jobs += [(f"{key}-{value:g}", dataclasses.replace(p, **{key: value}))
                for key, values in SWEEPS.items() for value in values]
        jobs.append(("sweep-harmonic-2-to-16",
                     dataclasses.replace(p, harmonic=2, harmonic_end=16)))
    work = [(name, params, args.hz, args.seconds, args.output_dir / f"{name}.wav")
            for name, params in jobs]
    report = {}
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        for name, result in pool.map(job, work):
            report[name] = result
            print(f"{name:26}", " ".join(f"{k}={v}" for k, v in result.items()))
    (args.output_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
