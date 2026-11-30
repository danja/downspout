"""Dump a .tflite graph: IO, operators, constant tensors and metadata."""
import collections
import sys

import numpy as np
import tflite

TYPES = {v: k for k, v in tflite.TensorType.__dict__.items() if not k.startswith('_')}
OPS = {v: k for k, v in tflite.BuiltinOperator.__dict__.items() if not k.startswith('_')}


def main(path, verbose):
    buf = open(path, 'rb').read()
    model = tflite.Model.GetRootAsModel(buf, 0)
    print('version', model.Version(), 'subgraphs', model.SubgraphsLength(),
          'description', model.Description())
    for i in range(model.MetadataLength()):
        md = model.Metadata(i)
        print('metadata', md.Name(), 'buffer', md.Buffer())
    for i in range(model.SignatureDefsLength()):
        sd = model.SignatureDefs(i)
        print('signature', sd.SignatureKey(),
              'in', [sd.Inputs(j).Name() for j in range(sd.InputsLength())],
              'out', [sd.Outputs(j).Name() for j in range(sd.OutputsLength())])

    for g in range(model.SubgraphsLength()):
        sg = model.Subgraphs(g)
        print(f'\n== subgraph {g} {sg.Name()} tensors={sg.TensorsLength()} ops={sg.OperatorsLength()}')

        def tdesc(t):
            ten = sg.Tensors(t)
            return f'#{t} {ten.Name().decode()} {TYPES.get(ten.Type())} {list(ten.ShapeAsNumpy()) if ten.ShapeLength() else []}'

        print('inputs:')
        for t in sg.InputsAsNumpy():
            print('  ', tdesc(t))
        print('outputs:')
        for t in sg.OutputsAsNumpy():
            print('  ', tdesc(t))

        counts = collections.Counter()
        for o in range(sg.OperatorsLength()):
            op = sg.Operators(o)
            code = model.OperatorCodes(op.OpcodeIndex())
            name = OPS.get(max(code.BuiltinCode(), code.DeprecatedBuiltinCode()), '?')
            if name == 'CUSTOM' or code.CustomCode():
                name = 'CUSTOM:' + (code.CustomCode() or b'').decode()
            counts[name] += 1
            if verbose:
                ins = [tdesc(t) if t >= 0 else '-' for t in op.InputsAsNumpy()]
                outs = [tdesc(t) for t in op.OutputsAsNumpy()]
                print(f'op{o} {name}\n    in  {ins}\n    out {outs}')
        print('op counts:', dict(counts))

        print('constant tensors (with data):')
        total = 0
        for t in range(sg.TensorsLength()):
            ten = sg.Tensors(t)
            b = model.Buffers(ten.Buffer())
            if b is not None and b.DataLength() > 0:
                n = b.DataLength()
                total += n
                extra = ''
                if n <= 64 and TYPES.get(ten.Type()) == 'FLOAT32':
                    extra = ' = ' + str(np.frombuffer(b.DataAsNumpy().tobytes(), '<f4'))
                print(f'  {tdesc(t)} bytes={n}{extra}')
        print('constant bytes total', total)


if __name__ == '__main__':
    main(sys.argv[1], '-v' in sys.argv)
