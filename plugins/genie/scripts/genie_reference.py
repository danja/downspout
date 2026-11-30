#!/usr/bin/env python3
"""NumPy reference of the Genie decoder, checked against the original .tflite.

The forward pass is written from the .gmodel tensors and meta only, in float64, so
that it is an independent statement of the maths the C++ runtime must implement.

Two contracts, so the stored weight precision can change without touching code:
  * storage fidelity: the .gmodel (any dtype) against the original .tflite, in dB on
    audible components (`check`, needs ai-edge-litert);
  * implementation correctness: the C++ decoder against this reference run on the
    *same* .gmodel (`golden` writes the vectors, tagged with the .gmodel's sha256).

Usage:
  genie_reference.py compare MODEL.tflite MODEL.gmodel [...pairs]
  genie_reference.py check --max-db DB MODEL.tflite MODEL.gmodel [...pairs]   # exit 1 on failure
  genie_reference.py golden MODEL.gmodel OUT.json [--frames N]
"""
import hashlib
import json
import sys

import numpy as np

from genie_convert_model import read_gmodel


def exp_sigmoid(x, max_value=2.0, exponent=10.0, threshold=1e-7):
    return max_value * (1.0 / (1.0 + np.exp(-x))) ** np.log(exponent) + threshold


class Decoder:
    def __init__(self, meta, tensors):
        self.m = meta
        self.t = {k: v.astype(np.float64) for k, v in tensors.items()}

    def _fc(self, prefix, ln, x):
        t = self.t
        y = t[prefix + '.kernel'] @ x + t[prefix + '.bias']
        mu = y.mean()
        var = ((y - mu) ** 2).mean()
        y = (y - mu) / np.sqrt(var + self.m['layernorm_epsilon'])
        y = y * t[ln + '.gamma'] + t[ln + '.beta']
        return np.where(y >= 0, y, self.m['leaky_relu_alpha'] * y)

    def step(self, f0_scaled, pw_scaled, h):
        t, n = self.t, self.m['gru_units']
        pw = self._fc('pw_fc', 'pw_ln', np.array([pw_scaled]))
        f0 = self._fc('f0_fc', 'f0_ln', np.array([f0_scaled]))
        x = np.concatenate([pw, f0])
        xi = t['gru.kernel'] @ x + t['gru.bias']
        hi = t['gru.recurrent_kernel'] @ h + t['gru.recurrent_bias']
        sig = lambda v: 1.0 / (1.0 + np.exp(-v))
        z = sig(xi[:n] + hi[:n])
        r = sig(xi[n:2 * n] + hi[n:2 * n])
        hh = np.tanh(xi[2 * n:] + r * hi[2 * n:])
        h = z * h + (1.0 - z) * hh
        y = self._fc('out_fc', 'out_ln', np.concatenate([pw, f0, h]))
        y = t['dense_out.kernel'] @ y + t['dense_out.bias']
        nh = self.m['n_harmonics']
        es = self.m['exp_sigmoid']
        amps = exp_sigmoid(y[:1], es['max_value'], es['exponent'], es['threshold'])
        harm = exp_sigmoid(y[1:1 + nh], es['max_value'], es['exponent'], es['threshold'])
        noise = exp_sigmoid(y[1 + nh:] + self.m['noise_bias'], es['max_value'], es['exponent'],
                            es['threshold'])
        # Postprocessing as baked into the DDSP-VST graph, at the model's own rate.
        f0_hz = 440.0 * 2.0 ** ((f0_scaled * 127.0 - 69.0) / 12.0)
        harm = np.where(f0_hz * np.arange(1, nh + 1) >= self.m['sample_rate'] / 2, 0.0, harm)
        s = harm.sum()
        harm = harm / (s if s != 0 else 1e-7)
        return amps, harm, noise, h


def test_inputs(frames=1500, seed=7):
    """Deterministic phrase: notes 36..96 with envelopes, rests, vibrato and a random walk."""
    rng = np.random.default_rng(seed)
    f0 = np.zeros(frames)
    pw = np.zeros(frames)
    i = 0
    while i < frames:
        length = int(rng.integers(10, 60))
        note = float(rng.integers(36, 97))
        level = float(rng.uniform(0.35, 0.95))
        rest = rng.random() < 0.2
        for k in range(length):
            if i >= frames:
                break
            env = 0.0 if rest else level * min(1.0, k / 4.0) * (0.7 if k > length - 5 else 1.0)
            vib = 0.3 * np.sin(2 * np.pi * 5.5 * i / 50.0) if k > 10 else 0.0
            f0[i] = (note + vib) / 127.0
            pw[i] = env
            i += 1
    walk = np.clip(np.cumsum(rng.normal(0, 0.01, frames)), -0.15, 0.15)
    pw = np.clip(pw + walk * (pw > 0), 0.0, 1.0)
    return f0.astype(np.float32), pw.astype(np.float32)


def run_tflite(path, f0, pw):
    from ai_edge_litert.interpreter import Interpreter
    runner = Interpreter(model_path=path).get_signature_runner('call')
    h = np.zeros(512, np.float32)
    out = []
    for a, b in zip(f0, pw):
        r = runner(f0_scaled=np.array([a], np.float32), pw_scaled=np.array([b], np.float32), state=h)
        shaped = {v.shape: v for v in r.values()}
        amps, harm, noise, h = shaped[(1,)], shaped[(60,)], shaped[(65,)], shaped[(512,)]
        out.append((amps.copy(), harm.copy(), noise.copy()))
    return out


def run_reference(gmodel, f0, pw):
    dec = Decoder(*read_gmodel(gmodel))
    h = np.zeros(dec.m['gru_units'])
    out = []
    for a, b in zip(f0, pw):
        amps, harm, noise, h = dec.step(float(a), float(b), h)
        out.append((amps, harm, noise))
    return out


def db(x):
    return 20.0 * np.log10(np.maximum(x, 1e-12))


def compare(tfl, gm):
    f0, pw = test_inputs()
    ref = run_tflite(tfl, f0, pw)
    got = run_reference(gm, f0, pw)
    worst = {'amps': 0.0, 'harm': 0.0, 'noise': 0.0, 'partial_db': 0.0, 'noise_db': 0.0}
    for (ra, rh, rn), (ga, gh, gn) in zip(ref, got):
        worst['amps'] = max(worst['amps'], float(np.max(np.abs(ra - ga))))
        worst['harm'] = max(worst['harm'], float(np.max(np.abs(rh - gh))))
        worst['noise'] = max(worst['noise'], float(np.max(np.abs(rn - gn))))
        # Level error in dB of each partial (amp x distribution) and noise band that is
        # within 60 dB of full scale; quieter components are below audibility in context.
        rp, gp = ra * rh, ga * gh
        mask = rp > 1e-3
        if mask.any():
            worst['partial_db'] = max(worst['partial_db'], float(np.max(np.abs(db(rp[mask]) - db(gp[mask])))))
        mask = rn > 1e-3
        if mask.any():
            worst['noise_db'] = max(worst['noise_db'], float(np.max(np.abs(db(rn[mask]) - db(gn[mask])))))
    return worst


def golden(gmodel, out_path, frames):
    """Reference outputs for the C++ decoder, from the same weights it will load."""
    f0, pw = test_inputs(frames)
    ref = run_reference(gmodel, f0, pw)
    meta, _ = read_gmodel(gmodel)
    data = {
        'model': gmodel.rsplit('/', 1)[-1],
        'gmodel_sha256': hashlib.sha256(open(gmodel, 'rb').read()).hexdigest(),
        'weight_dtype': meta.get('weight_dtype'),
        'tolerance': 1e-4,
        'f0_scaled': f0.tolist(),
        'pw_scaled': pw.tolist(),
        'amps': [float(a[0]) for a, _, _ in ref],
        'harmonics': [[round(float(v), 9) for v in h] for _, h, _ in ref],
        'noise': [[round(float(v), 9) for v in n] for _, _, n in ref],
    }
    with open(out_path, 'w') as f:
        json.dump(data, f, separators=(',', ':'))
    print(f'{out_path}: {frames} frames')


def pairs(args):
    if len(args) < 2 or len(args) % 2:
        raise SystemExit('expected MODEL.tflite MODEL.gmodel pairs')
    return list(zip(args[0::2], args[1::2]))


def main(argv):
    if argv and argv[0] == 'compare':
        for tfl, gm in pairs(argv[1:]):
            w = compare(tfl, gm)
            print(f"{gm.rsplit('/', 1)[-1]:24s} " + ' '.join(f'{k}={v:.3g}' for k, v in w.items()))
    elif argv and argv[0] == 'check' and len(argv) >= 3 and argv[1] == '--max-db':
        limit, failed = float(argv[2]), 0
        for tfl, gm in pairs(argv[3:]):
            w = compare(tfl, gm)
            worst = max(w['partial_db'], w['noise_db'])
            ok = worst <= limit
            failed += not ok
            print(f"{'ok  ' if ok else 'FAIL'} {gm.rsplit('/', 1)[-1]:20s} worst {worst:.3f} dB (limit {limit})")
        return 1 if failed else 0
    elif argv and argv[0] == 'golden' and len(argv) >= 3:
        frames = int(argv[argv.index('--frames') + 1]) if '--frames' in argv else 120
        golden(argv[1], argv[2], frames)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
