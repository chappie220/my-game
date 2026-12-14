"""Pack learned tensors and evaluate independent NumPy references from each precision."""
from pathlib import Path
import argparse
import hashlib
import math
import struct

import numpy as np

N, D, L, H, C, K, F = 24, 128, 4, 4, 8, 28, 17
SEED = 0xB4F5AB1E20070919


def schema():
    yield "input.weight", (D, F)
    yield "input.bias", (D,)
    yield "pos", (N, D)
    yield "cond.weight", (D, K+16)
    yield "cond.bias", (D,)
    for i in range(L):
        for name, shape in [
            ("gamma1", (D,)), ("mod.weight", (4*D, D)), ("mod.bias", (4*D,)),
            ("qkv.weight", (3*D, D)), ("qkv.bias", (3*D,)),
            ("attn.weight", (D, D)), ("attn.bias", (D,)), ("gamma2", (D,)),
            ("ff1.weight", (2*D, D)), ("ff1.bias", (2*D,)),
            ("ff2.weight", (D, 2*D)), ("ff2.bias", (D,))
        ]:
            yield f"blocks.{i}.{name}", shape
    yield "gamma", (D,)
    yield "out.weight", (F, D)
    yield "out.bias", (F,)


def pack(tensors, dtype):
    specs = list(schema())
    if set(tensors) != {n for n, _ in specs} or len(tensors) != len(specs):
        raise ValueError("unexpected state dictionary")
    blobs, table = bytearray(), bytearray()
    start = 48 + 24*len(specs)
    ref = {}
    for i, (name, shape) in enumerate(specs):
        a = np.asarray(tensors[name], dtype=dtype, order='C')
        if a.shape != shape or not np.isfinite(a).all():
            raise ValueError(f"{name}: malformed weight tensor")
        tag = 1 if a.itemsize == 4 else 2
        table += struct.pack('<4IQ', i, tag, a.size, 0, start + len(blobs))
        blobs += a.tobytes()
        ref[name] = a.astype('f8')
    header = struct.pack('<8s8IQ', b'OMGMIC02', 2, 0x01020304, N, D, L, H, C, len(specs),
                         start + len(blobs))
    return header + table + blobs, ref


def gaussian(seed):
    state, mask = 0, (1 << 64)-1

    def pcg32():
        nonlocal state
        s = state
        state = (s*6364136223846793005 + 109) & mask
        x, r = (((s >> 18) ^ s) >> 27) & 0xFFFFFFFF, s >> 59
        return ((x >> r) | (x << ((-r) & 31))) & 0xFFFFFFFF

    pcg32()
    state = (state + seed) & mask
    pcg32()
    pairs = []
    for _ in range(N*F//2):
        r = math.sqrt(-2*math.log((pcg32()+.5)*2**-32))
        a = math.tau * ((pcg32()+.5)*2**-32)
        pairs.extend([r*math.cos(a), r*math.sin(a)])
    return np.array(pairs, dtype='<f4').reshape(N, F)


def gelu(x):
    x = x.astype('f8')
    return (.5*x*(1+np.tanh(math.sqrt(2/math.pi)*(x+.044715*x*x*x)))).astype('<f4')


def rms(x, gamma, shift=0., scale=0.):
    a = x.astype('f8')
    out = a * (1/np.sqrt((a*a).mean(-1, keepdims=True)+1e-5)) * gamma
    return (out*(1.+scale)+shift).astype('<f4')


def forward(p, x, c, t):
    # As in the CPU kernel: double accumulation, FP32 at layer boundaries.
    def linear(src, name):
        return (src.astype('f8') @ p[name+'.weight'].T + p[name+'.bias']).astype('<f4')

    time = []
    for i in range(8):
        angle = math.tau * (2**i) * t
        time.extend((math.sin(angle), math.cos(angle)))
    code = gelu(linear(np.r_[c, time].astype('<f4'), 'cond'))
    h = linear(x, 'input') + p['pos'].astype('<f4')
    states = [h]
    for i in range(L):
        k = f'blocks.{i}.'
        m = linear(code, k+'mod').astype('f8').reshape(4, D)
        a = rms(h, p[k+'gamma1'], m[0], m[1])
        qkv = linear(a, k+'qkv').reshape(N, 3, H, D//H)
        q, key, v = qkv.transpose(1, 2, 0, 3).astype('f8')
        s = (q @ key.swapaxes(1, 2)) / math.sqrt(D//H)
        s = np.exp(s - s.max(-1, keepdims=True))
        s /= s.sum(-1, keepdims=True)
        a = (s @ v).transpose(1, 0, 2).reshape(N, D).astype('<f4')
        h = h + linear(a, k+'attn')
        a = rms(h, p[k+'gamma2'], m[2], m[3])
        h = h + linear(gelu(linear(a, k+'ff1')), k+'ff2')
        states.append(h)
    return states, linear(rms(h, p['gamma']), 'out')


def oracle(ref):
    # Door slightly off-centre. Test hidden traces independently of the initial Gaussian.
    cond = np.zeros(K, dtype='<f4')
    cond[:8] = 9.6/12, 7.8/12, -.125, -1, 0, 1, 9.6/7.8, 7.8/9.6
    cond[8] = -2.  # cafe: exercise the signed class path
    cond[12:16] = cond[2:6]
    t = .375
    fixed = gaussian(771)
    layers, velocity = forward(ref, fixed, cond, t)
    state = gaussian(SEED)
    vectors = [cond, np.array([t]), fixed, *layers, velocity, state]
    for i in range(12):
        _, v = forward(ref, state, cond, i/12)
        state = state + v*np.float32(1./12)
        vectors.append(state)
    if not all(np.isfinite(a).all() for a in vectors):
        raise ValueError("non-finite reference result")
    return (struct.pack('<8sIIQ', b'OMGGLD02', 2, C, SEED)
            + b''.join(a.astype('<f4').tobytes() for a in vectors))


def export(checkpoint, out):
    out.mkdir(parents=True, exist_ok=True)
    with np.load(checkpoint, allow_pickle=False) as data:
        tensors = {k: data[k] for k in data.files}
    hashes = []
    for precision, name, dtype in [('fp32', 'commercial.bin', '<f4'),
                                   ('fp16', 'commercial_fp16.bin', '<f2')]:
        model, quantized = pack(tensors, dtype)
        for fn, blob in [(name, model), (f'golden_{precision}.bin', oracle(quantized))]:
            (out/fn).write_bytes(blob)
            hashes.append(f"{hashlib.sha256(blob).hexdigest()}  {fn}\n")
            print(fn, len(blob), hashes[-1].split()[0])
    (out/'SHA256SUMS').write_text(''.join(hashes), encoding='ascii')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('checkpoint', type=Path)
    p.add_argument('out', type=Path)
    args = p.parse_args()
    export(args.checkpoint, args.out)
