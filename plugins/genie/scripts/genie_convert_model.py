#!/usr/bin/env python3
"""Convert a DDSP-VST decoder .tflite into a Genie .gmodel file.

Weights are located by their position in the graph, not by tensor name:
Melodica and Sitar were exported with short names (`gamma`, `beta`), the other
nine with full Keras paths, but every model has the same operator sequence.
Every baked-in constant Genie re-implements (leaky-ReLU alpha, LayerNorm
epsilon, noise bias, Nyquist cut, output split) is read and checked.

.gmodel layout (little-endian):
  4 bytes  magic  b"GNMD"
  u32      format version (1)
  u32      header length in bytes
  header   UTF-8 JSON (meta + tensor table with byte offsets into the blob)
  padding  zeros up to a 16-byte boundary
  blob     tensor data, each tensor 16-byte aligned

Matrices are [out, in] row-major (TFLite FULLY_CONNECTED layout).

Usage:
  genie_convert_model.py MODEL.tflite OUT.gmodel [--dtype f16|f32] [--name NAME]
                         [--source-sha256 HEX]
Needs the `tflite` and `numpy` packages (pip install --target DIR tflite numpy).
"""
import argparse
import hashlib
import json
import struct
import sys

import numpy as np
import tflite

MAGIC = b'GNMD'
FORMAT_VERSION = 1
ARCH = 'ddsp_vst_rnnfc_v1'
ALIGN = 16

OPS = {v: k for k, v in tflite.BuiltinOperator.__dict__.items() if not k.startswith('_')}


class Graph:
    def __init__(self, model, index):
        self.model = model
        self.sg = model.Subgraphs(index)

    def ops(self):
        for o in range(self.sg.OperatorsLength()):
            op = self.sg.Operators(o)
            code = self.model.OperatorCodes(op.OpcodeIndex())
            yield OPS.get(max(code.BuiltinCode(), code.DeprecatedBuiltinCode()), '?'), op

    def const(self, t):
        """Float32 constant data for tensor t, or None if it is not a constant."""
        if t < 0:
            return None
        ten = self.sg.Tensors(t)
        b = self.model.Buffers(ten.Buffer())
        if b is None or b.DataLength() == 0:
            return None
        if ten.Type() != tflite.TensorType.FLOAT32:
            return None
        shape = [int(d) for d in ten.ShapeAsNumpy()] if ten.ShapeLength() else []
        return np.frombuffer(b.DataAsNumpy().tobytes(), '<f4').reshape(shape).copy()

    def inputs(self):
        return [int(t) for t in self.sg.InputsAsNumpy()]


def fail(msg):
    raise SystemExit(f'genie_convert_model: {msg}')


def expect(cond, msg):
    if not cond:
        fail(msg)


def scalar_operand(g, op):
    for t in op.InputsAsNumpy():
        c = g.const(int(t))
        if c is not None and c.size == 1:
            return float(c.reshape(-1)[0])
    return None


def vector_operand(g, op, size):
    for t in op.InputsAsNumpy():
        c = g.const(int(t))
        if c is not None and c.shape == (size,):
            return c
    return None


def extract(path):
    buf = open(path, 'rb').read()
    model = tflite.Model.GetRootAsModel(buf, 0)
    expect(model.SubgraphsLength() == 3, 'expected main, while_cond and while_body subgraphs')
    main, body = Graph(model, 0), Graph(model, 2)

    # Main graph inputs are (state[512], f0_scaled[1], pw_scaled[1]).
    state_in, f0_in, pw_in = main.inputs()
    t = {}
    fcs, gammas, betas, eps, alphas, scalars = [], [], [], [], [], []
    split = None
    for name, op in main.ops():
        ins = [int(x) for x in op.InputsAsNumpy()]
        if name == 'FULLY_CONNECTED':
            fcs.append((ins[0], main.const(ins[1]), main.const(ins[2])))
        elif name == 'LEAKY_RELU':
            opts = tflite.LeakyReluOptions()
            opts.Init(op.BuiltinOptions().Bytes, op.BuiltinOptions().Pos)
            alphas.append(opts.Alpha())
        elif name == 'MUL' and (v := vector_operand(main, op, 256)) is not None:
            gammas.append(v)
        elif name == 'ADD' and (v := vector_operand(main, op, 256)) is not None:
            betas.append(v)
        elif name == 'ADD':
            s = scalar_operand(main, op)
            if s is not None and 0 < s < 0.1 and s != 1e-7 and abs(s - 1e-7) > 1e-9:
                eps.append(s)
            if s is not None:
                scalars.append(('ADD', s))
        elif name in ('GREATER_EQUAL', 'POW', 'MUL', 'SUB'):
            s = scalar_operand(main, op)
            if s is not None:
                scalars.append((name, s))
        elif name == 'SPLIT_V':
            sizes = model.Buffers(main.sg.Tensors(ins[1]).Buffer()).DataAsNumpy().tobytes()
            split = list(np.frombuffer(sizes, '<i4'))

    expect(len(fcs) == 4, f'expected 4 FULLY_CONNECTED ops in main graph, found {len(fcs)}')
    (a_in, pw_w, pw_b), (b_in, f0_w, f0_b), (_, out_w, out_b), (_, dense_w, dense_b) = fcs
    expect(a_in == pw_in and b_in == f0_in, 'input stacks are not (power, f0) in graph order')
    expect(pw_w.shape == (256, 1) and f0_w.shape == (256, 1), 'input stack shapes')
    expect(out_w.shape == (256, 1024), f'output stack shape {out_w.shape}')
    expect(dense_w.shape == (126, 256), f'final dense shape {dense_w.shape}')
    expect(len(gammas) == 3 and len(betas) == 3, 'expected 3 LayerNorm gamma/beta pairs')
    expect(len(alphas) == 3 and all(abs(a - 0.2) < 1e-6 for a in alphas), f'leaky alpha {alphas}')
    expect(eps and all(abs(e - 1e-3) < 1e-9 for e in eps), f'LayerNorm epsilon {eps}')
    expect(split == [1, 60, 65], f'output split {split}')
    vals = [s for _, s in scalars]
    expect(-5.0 in vals, 'noise bias -5 not found')
    expect(8000.0 in vals, 'Nyquist cut 8000 Hz not found')
    expect(any(abs(v - np.log(10.0)) < 1e-6 for v in vals), 'exp_sigmoid exponent ln(10) not found')

    # GRU weights live in the while body: the FC fed by the carried state (arg3) is
    # the recurrent one, the FC fed by the gathered input frame is the input one.
    body_in = body.inputs()
    recurrent = gather_fc = None
    gathered = set()
    for name, op in body.ops():
        ins = [int(x) for x in op.InputsAsNumpy()]
        outs = [int(x) for x in op.OutputsAsNumpy()]
        if name == 'GATHER':
            gathered.update(outs)
        if name == 'FULLY_CONNECTED':
            w, b = body.const(ins[1]), body.const(ins[2])
            if ins[0] == body_in[3]:
                recurrent = (w, b)
            elif ins[0] in gathered:
                gather_fc = (w, b)
    expect(recurrent is not None and gather_fc is not None, 'GRU fully-connected ops not found')
    for w, b in (recurrent, gather_fc):
        expect(w.shape == (1536, 512) and b.shape == (1536,), 'GRU weight shapes')

    t['pw_fc.kernel'], t['pw_fc.bias'] = pw_w, pw_b
    t['pw_ln.gamma'], t['pw_ln.beta'] = gammas[0], betas[0]
    t['f0_fc.kernel'], t['f0_fc.bias'] = f0_w, f0_b
    t['f0_ln.gamma'], t['f0_ln.beta'] = gammas[1], betas[1]
    t['gru.kernel'], t['gru.bias'] = gather_fc
    t['gru.recurrent_kernel'], t['gru.recurrent_bias'] = recurrent
    t['out_fc.kernel'], t['out_fc.bias'] = out_w, out_b
    t['out_ln.gamma'], t['out_ln.beta'] = gammas[2], betas[2]
    t['dense_out.kernel'], t['dense_out.bias'] = dense_w, dense_b
    for k, v in t.items():
        expect(np.all(np.isfinite(v)), f'{k} has non-finite values')

    meta = {
        'arch': ARCH,
        'sample_rate': 16000,          # from the 8000 Hz Nyquist cut in the graph
        'frame_rate': 50,              # vst.gin (not recorded in the graph)
        'n_harmonics': 60,
        'n_noise_bands': 65,
        'gru_units': 512,
        'fc_units': 256,
        'layernorm_epsilon': 1e-3,
        'leaky_relu_alpha': 0.2,
        'noise_bias': -5.0,
        'exp_sigmoid': {'max_value': 2.0, 'exponent': 10.0, 'threshold': 1e-7},
        'inputs': ['pw_scaled', 'f0_scaled'],
        'gru_gate_order': 'zrh',
        'gru_reset_after': True,
    }
    return buf, meta, t


MATRICES = {'pw_fc.kernel', 'f0_fc.kernel', 'gru.kernel', 'gru.recurrent_kernel',
            'out_fc.kernel', 'dense_out.kernel'}


def write_gmodel(out_path, meta, tensors, dtype):
    table, blob = [], bytearray()
    for name, arr in tensors.items():
        kind = dtype if name in MATRICES else 'f32'
        data = arr.astype('<f2' if kind == 'f16' else '<f4').tobytes()
        blob += b'\0' * (-len(blob) % ALIGN)
        table.append({'name': name, 'dtype': kind, 'shape': list(arr.shape),
                      'offset': len(blob), 'bytes': len(data)})
        blob += data
    header = dict(meta, tensors=table)
    head = json.dumps(header, indent=1, sort_keys=True).encode()
    pre = MAGIC + struct.pack('<II', FORMAT_VERSION, len(head)) + head
    pre += b'\0' * (-len(pre) % ALIGN)
    data = pre + bytes(blob)
    with open(out_path, 'wb') as f:
        f.write(data)
    return hashlib.sha256(data).hexdigest(), len(data)


def read_gmodel(path):
    """Return (meta, {name: float32 array}). Used by the reference and tests."""
    data = open(path, 'rb').read()
    expect(data[:4] == MAGIC, f'{path}: bad magic')
    version, hlen = struct.unpack('<II', data[4:12])
    expect(version == FORMAT_VERSION, f'{path}: format version {version}')
    meta = json.loads(data[12:12 + hlen])
    base = 12 + hlen
    base += -base % ALIGN
    tensors = {}
    for e in meta['tensors']:
        raw = data[base + e['offset']: base + e['offset'] + e['bytes']]
        arr = np.frombuffer(raw, '<f2' if e['dtype'] == 'f16' else '<f4')
        tensors[e['name']] = arr.astype(np.float32).reshape(e['shape'])
    return meta, tensors


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('tflite')
    ap.add_argument('out')
    ap.add_argument('--dtype', choices=['f16', 'f32'], default='f16')
    ap.add_argument('--name', help='display name (default: file stem)')
    ap.add_argument('--source-sha256', help='SHA-256 of the archive the model came from')
    args = ap.parse_args(argv)

    buf, meta, tensors = extract(args.tflite)
    stem = args.tflite.rsplit('/', 1)[-1].rsplit('.', 1)[0]
    meta['name'] = args.name or stem
    meta['source'] = {
        'file': stem + '.tflite',
        'file_sha256': hashlib.sha256(buf).hexdigest(),
        'archive': 'https://storage.googleapis.com/ddsp-vst/releases/DDSP-VST-Models.zip',
        'archive_sha256': args.source_sha256,
    }
    meta['licence'] = 'Apache-2.0'
    meta['copyright'] = 'Copyright 2022 Google LLC (DDSP-VST models)'
    meta['weight_dtype'] = args.dtype
    sha, size = write_gmodel(args.out, meta, tensors, args.dtype)
    print(f'{args.out}: {size} bytes sha256 {sha}')


if __name__ == '__main__':
    main(sys.argv[1:])
