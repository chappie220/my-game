"""Continue a six-class warm start, sampling four-class replay labels twice as often."""
import argparse
from pathlib import Path

import numpy as np
import torch

from train import Micro, evaluate, loss


def tune(data, checkpoint, out, epochs=6, threads=4):
    torch.set_num_threads(threads)
    torch.set_num_interop_threads(1)
    torch.manual_seed(20261214)
    with np.load(data, allow_pickle=False) as src:
        c, x, vc, vx = [torch.from_numpy(src[k]) for k in ('c', 'x', 'vc', 'vx')]
    net = Micro()
    with np.load(checkpoint, allow_pickle=False) as src:
        net.load_state_dict({k: torch.from_numpy(src[k]) for k in src.files})
    val_noise, val_t = torch.randn_like(vx), torch.rand(len(vc))
    role = vc[:, 8:12].abs().argmax(1) + 4*(vc[:, 8:12].sum(1) < 0)
    opt = torch.optim.AdamW(net.parameters(), lr=.00025, weight_decay=.01, fused=True)
    n, batch = len(c), 128
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs*((n+batch-1)//batch), eta_min=1e-5)
    replay = torch.nonzero(c[:, 8:12].sum(1) > 0).flatten()
    ids = torch.cat([torch.arange(n), replay])
    out.mkdir(parents=True, exist_ok=True)
    print("continuation,train,lobby,office,meeting,pantry,cafe,store,legacy_mean,six_class_val")
    for epoch in range(epochs+1):
        total = 0.
        if epoch:
            # Draw without replacement from the enlarged replay deck each epoch.
            for idx in ids[torch.randperm(len(ids))[:n]].split(batch):
                clean, cond = x[idx], c[idx]
                opt.zero_grad(set_to_none=True)
                err = loss(net, cond, clean, torch.randn_like(clean), torch.rand(len(idx)))[0]
                err.backward()
                torch.nn.utils.clip_grad_norm_(net.parameters(), 1., error_if_nonfinite=True)
                opt.step()
                schedule.step()
                total += err.item()*len(idx)
        by_role = []
        for i in range(6):
            m = role == i
            by_role.append(evaluate(net, vc[m], vx[m], val_noise[m], val_t[m], 80)[0].item())
        overall = evaluate(net, vc, vx, val_noise, val_t, batch)[0].item()
        print(str(epoch)+','+','.join(f'{v:.7f}' for v in
              [total/n if epoch else float('nan'), *by_role, np.mean(by_role[:4]), overall]), flush=True)
        if epoch:
            target = out/"pending.npz"
            np.savez(target, **{k: v.numpy() for k, v in net.state_dict().items()})
            target.replace(out/f"net.epoch{epoch}.npz")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("checkpoint", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--epochs", type=int, default=6)
    parser.add_argument("--threads", type=int, default=4)
    tune(**vars(parser.parse_args()))
