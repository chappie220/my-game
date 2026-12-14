"""Offline CPU trainer: conditional micro-DiT, straight noise -> layout flow."""
import argparse
import math
import hashlib
import shutil
from export import schema, pack
from pathlib import Path
import time

import numpy as np
import torch
from torch import nn
from torch.nn import functional as F

N, D, L, H, FEATURES = 24, 128, 4, 4, 17


class Block(nn.Module):
    def __init__(self):
        super().__init__()
        self.gamma1 = nn.Parameter(torch.ones(D))
        self.mod = nn.Linear(D, 4*D)
        self.qkv = nn.Linear(D, 3*D)
        self.attn = nn.Linear(D, D)
        self.gamma2 = nn.Parameter(torch.ones(D))
        self.ff1 = nn.Linear(D, 2*D)
        self.ff2 = nn.Linear(2*D, D)

    def forward(self, x, cond):
        b = x.shape[0]
        shift, scale, ff_shift, ff_scale = self.mod(cond).unsqueeze(1).chunk(4, dim=-1)
        h = F.rms_norm(x, (D,), self.gamma1, 1e-5) * (1+scale) + shift
        q, k, v = self.qkv(h).view(b, N, 3, H, D//H).permute(2, 0, 3, 1, 4).unbind(0)
        attn = F.scaled_dot_product_attention(q, k, v)
        x = x + self.attn(attn.transpose(1, 2).reshape(b, N, D))
        h = F.rms_norm(x, (D,), self.gamma2, 1e-5) * (1+ff_scale) + ff_shift
        return x + self.ff2(F.gelu(self.ff1(h), approximate="tanh"))


class Micro(nn.Module):
    def __init__(self):
        super().__init__()
        self.input = nn.Linear(FEATURES, D)
        self.pos = nn.Parameter(torch.randn(N, D)*.18)
        self.cond = nn.Linear(28+16, D)
        self.blocks = nn.ModuleList(Block() for _ in range(L))
        self.gamma = nn.Parameter(torch.ones(D))
        self.out = nn.Linear(D, FEATURES)

    def forward(self, x, t, cond):
        angles = 2*math.pi * t.double()[:, None] * (2**torch.arange(8))
        te = torch.stack((angles.sin(), angles.cos()), dim=-1).flatten(1).float()
        code = F.gelu(self.cond(torch.cat((cond, te), dim=-1)), approximate="tanh")
        x = self.input(x) + self.pos
        for block in self.blocks:
            x = block(x, code)
        return self.out(F.rms_norm(x, (D,), self.gamma, 1e-5))


def loss(net, c, x1, source, t):
    v = net(torch.lerp(source, x1, t[:, None, None]), t, c)
    weight = v.new_tensor([1.]*8 + [3., 3., 2., 2., .5, .5, .5, .3, 2.])
    e = ((v-(x1-source)).square()*weight).sum(-1)/weight.sum()
    active = x1[:, :, -1] > 0.
    a, b = e[active].mean(), e[~active].mean()
    return torch.stack((.70*a+.30*b, a, b))


@torch.no_grad()
def evaluate(net, c, x, noise, t, batch):
    errors = [loss(net, c[i:i+batch], x[i:i+batch], noise[i:i+batch], t[i:i+batch])
              for i in range(0, len(c), batch)]
    return torch.stack(errors).mean(0)


def restore(net, model):
    # A pinned hash and exact round-trip check keep accidental retraining on v2
    # weights (or a silently changed tensor ABI) out of the replay benchmark.
    blob = model.read_bytes()
    if hashlib.sha256(blob).hexdigest() != "0ef9eda5583a7da1f68f0ca30571edb24462c76b72e31f594f4e18593f319982":
        raise ValueError("need previous four-class commercial.bin from 4e8e49f0")
    shapes = list(schema())
    cursor = 48+24*len(shapes)
    params = {}
    for name, shape in shapes:
        arr = np.frombuffer(blob, '<f4', math.prod(shape), cursor).reshape(shape).copy()
        cursor += arr.nbytes
        params[name] = arr
    if pack(params, '<f4')[0] != blob:
        raise ValueError("incompatible commercial profile")
    net.load_state_dict({k: torch.from_numpy(v) for k, v in params.items()})


def train(a):
    torch.set_num_threads(a.threads)
    torch.set_num_interop_threads(1)
    torch.manual_seed(a.seed)
    with np.load(a.data, allow_pickle=False) as src:
        c, x, vc, vx = [torch.from_numpy(src[k]) for k in ('c', 'x', 'vc', 'vx')]
    print(f"torch={torch.__version__} threads={a.threads} seed={a.seed} "
          f"train={len(c)} holdout={len(vc)} epochs={a.epochs} batch={a.batch} lr={a.lr}")
    role = c[:, 8:12].abs().argmax(1) + 4*(c[:, 8:12].sum(1) < 0)
    print("class counts:", role.bincount().tolist())
    print("active slot counts:", (x[:, :, -1] > 0).sum(1).bincount().tolist())
    net = Micro()
    restore(net, a.previous)
    opt = torch.optim.AdamW(net.parameters(), lr=a.lr, weight_decay=.01, fused=True)
    n = len(x)
    schedule = torch.optim.lr_scheduler.OneCycleLR(
        opt, max_lr=a.lr, steps_per_epoch=math.ceil(n/a.batch), epochs=a.epochs,
        pct_start=.08, div_factor=8., final_div_factor=4., cycle_momentum=False)
    val_noise, val_t = torch.randn_like(vx), torch.rand(len(vc))
    a.out.parent.mkdir(parents=True, exist_ok=True)
    print("epoch,train,valid,active_valid,empty_valid,seconds")
    started = time.monotonic()
    for epoch in range(a.epochs+1):
        total = 0.
        if epoch:
            for step, ids in enumerate(torch.randperm(n).split(a.batch), 1):
                x1, cond = x[ids], c[ids]
                source, t = torch.randn_like(x1), torch.rand(len(ids))
                opt.zero_grad(set_to_none=True)
                err = loss(net, cond, x1, source, t)[0]
                err.backward()
                torch.nn.utils.clip_grad_norm_(net.parameters(), 1., error_if_nonfinite=True)
                opt.step()
                schedule.step()
                total += err.item()*len(ids)
                if epoch == 1 and step in (10, 100):
                    print(f"# {step} updates, loss={err.item():.5f}, elapsed={time.monotonic()-started:.2f}")
        val = evaluate(net, vc, vx, val_noise, val_t, a.batch)
        print(f"{epoch},{total/n if epoch else float('nan'):.7f},"
              + ",".join(f"{float(v):.7f}" for v in val)
              + f",{time.monotonic()-started:.2f}", flush=True)
        if epoch:
            target = a.out.with_suffix(".pending.npz")
            np.savez(target, **{k: v.numpy() for k, v in net.state_dict().items()})
            target.replace(a.out)
            shutil.copyfile(a.out, a.out.with_suffix(f".epoch{epoch}.npz"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("previous", type=Path)
    parser.add_argument("--threads", type=int, default=4)
    parser.add_argument("--epochs", type=int, default=5)
    parser.add_argument("--batch", type=int, default=128)
    parser.add_argument("--lr", type=float, default=.00065)
    parser.add_argument("--seed", type=int, default=20261214)
    train(parser.parse_args())
