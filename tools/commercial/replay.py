"""Compare previous and new profiles on identical held-out noise; check eager inference."""
import argparse
from pathlib import Path

import numpy as np
import torch

from audit import require, verify
from dataset import HOLDOUT
from export import forward, gaussian, pack, schema
from train import Micro, evaluate, restore

ROOMS = ("lobby", "office_open", "meeting_room", "pantry", "cafe", "convenience_store")


def read_profile(path, dtype):
    weights = verify(path, np.dtype(dtype).itemsize)
    cursor, params = 0, {}
    for name, shape in schema():
        n = int(np.prod(shape))
        params[name] = weights[cursor:cursor+n].reshape(shape)
        cursor += n
    binary, ref = pack(params, dtype)
    require(path.read_bytes() == binary, "schema drift in commercial weights")
    return ref


def load(net, ref):
    net.load_state_dict({k: torch.from_numpy(v).float() for k, v in ref.items()})


@torch.no_grad()
def trajectory_error(net, ref, cond):
    # Identical Gaussian input, but each side evolves its own sample over 12 steps.
    initial = gaussian(4)
    x = initial.copy()
    y = torch.from_numpy(initial)[None]
    peak = 0.
    for step in range(12):
        _, velocity = forward(ref, x, cond.numpy(), step/12)
        x = x + velocity*np.float32(1./12)
        t = torch.tensor([step/12], dtype=torch.double)
        y = y + net(y, t, cond[None])*(1./12)
        peak = max(peak, np.abs(y[0].numpy()-x).max())
    return peak


def replay(data, previous, model):
    torch.set_num_threads(2)
    torch.set_num_interop_threads(1)
    torch.manual_seed(20261214)
    with np.load(data, allow_pickle=False) as src:
        c, x = [torch.from_numpy(src[k]) for k in ('vc', 'vx')]
    role = c[:, 8:12].abs().argmax(1) + 4*(c[:, 8:12].sum(1) < 0)
    require(role.bincount().tolist() == [HOLDOUT//6]*6, "unbalanced held-out sample")
    net = Micro().eval()
    restore(net, previous)
    noise, t = torch.randn_like(x), torch.rand(len(c))

    def heldout():
        results = []
        for i in range(6):
            m = role == i
            results.append(evaluate(net, c[m], x[m], noise[m], t[m], 80)[0].item())
        return np.array(results)

    before = heldout()
    current = read_profile(model/'commercial.bin', '<f4')
    load(net, current)
    after = heldout()
    print("room,previous_mse,new_mse")
    for name, old, new in zip(ROOMS, before, after, strict=True):
        print(f"{name},{old:.7f},{new:.7f}")
    print(f"highrise_macro,{before[:4].mean():.7f},{after[:4].mean():.7f}")
    print("Previous scores on unseen signed codes are diagnostics, not supported legacy roles.")
    for name, ref in (("FP32", current), ("FP16", read_profile(model/'commercial_fp16.bin', '<f2'))):
        load(net, ref)
        peak = max(trajectory_error(net, ref, c[role == i][0]) for i in range(6))
        print(f"{name} eager vs NumPy 6 roles x 12 steps max_abs={peak:.9g}")
        require(peak < 1e-5, "PyTorch and reference sampler diverged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("previous", type=Path)
    parser.add_argument("model", type=Path)
    args = parser.parse_args()
    replay(args.data, args.previous, args.model)
