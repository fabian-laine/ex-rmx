# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Trains HTDemucs from scratch on freely licensed / generated data.

Single GPU:   rmxsep-train --out runs/exp1 --manifest data/manifests/*.jsonl
Multi GPU:    torchrun --nproc_per_node=4 -m rmxsep.train --out runs/exp1 ...
Resumes automatically from <out>/last.pt.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import time
from pathlib import Path

import torch
import torch.distributed as dist
import torch.nn.functional as F

from .data import MixDataset, make_fixed_set
from .model import SOURCES, build_model, count_parameters


def sdr(ref: torch.Tensor, est: torch.Tensor, eps: float = 1e-8) -> torch.Tensor:
    """Signal-to-distortion ratio in dB, per (item, source). ref/est: (B, S, C, T)."""
    num = (ref**2).sum(dim=(-1, -2)) + eps
    den = ((ref - est) ** 2).sum(dim=(-1, -2)) + eps
    return 10 * torch.log10(num / den)


@torch.no_grad()
def evaluate(model, items, device, batch=4):
    model.eval()
    totals = torch.zeros(len(SOURCES))
    counts = torch.zeros(len(SOURCES))
    for i in range(0, len(items), batch):
        mix = torch.stack([m for m, _ in items[i : i + batch]]).to(device)
        ref = torch.stack([s for _, s in items[i : i + batch]]).to(device)
        est = model(mix).float()
        scores = sdr(ref, est).cpu()
        present = (ref.pow(2).mean(dim=(-1, -2)) > 1e-6).cpu()  # skip silent references
        totals += (scores * present).sum(0)
        counts += present.sum(0)
    model.train()
    scores = {s: round(float(t / c), 3) for s, t, c in zip(SOURCES, totals, counts) if c > 0}
    return scores | {"mean": round(sum(scores.values()) / max(1, len(scores)), 3)}


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--manifest", type=Path, nargs="*", default=[])
    p.add_argument("--eval-manifest", type=Path, nargs="*", default=None,
                   help="held-out manifests for validation (default: the training ones)")
    p.add_argument("--steps", type=int, default=300_000)
    p.add_argument("--batch", type=int, default=8, help="per GPU")
    p.add_argument("--lr", type=float, default=3e-4)
    p.add_argument("--warmup", type=int, default=2000)
    p.add_argument("--ema", type=float, default=0.9995)
    p.add_argument("--grad-clip", type=float, default=5.0)
    p.add_argument("--workers", type=int, default=8)
    p.add_argument("--synth-prob", type=float, default=0.5)
    p.add_argument("--no-vocals-prob", type=float, default=0.25)
    p.add_argument("--eval-every", type=int, default=2000)
    p.add_argument("--eval-items", type=int, default=64)
    p.add_argument("--ckpt-every", type=int, default=1000)
    p.add_argument("--log-every", type=int, default=50)
    p.add_argument("--seed", type=int, default=0)
    p.add_argument("--max-hours", type=float, default=0.0, help="stop cleanly after this wall time (0 = no limit)")
    args = p.parse_args()

    distributed = "LOCAL_RANK" in os.environ
    if distributed:
        dist.init_process_group("nccl")
        local_rank = int(os.environ["LOCAL_RANK"])
        torch.cuda.set_device(local_rank)
    rank = dist.get_rank() if distributed else 0
    world = dist.get_world_size() if distributed else 1
    device = torch.device("cuda", torch.cuda.current_device()) if torch.cuda.is_available() else torch.device("cpu")
    main_proc = rank == 0

    use_bf16 = device.type == "cuda" and torch.cuda.is_bf16_supported()
    amp_dtype = torch.bfloat16 if use_bf16 else torch.float16
    scaler = torch.amp.GradScaler(enabled=device.type == "cuda" and not use_bf16)
    torch.backends.cuda.matmul.allow_tf32 = True
    torch.backends.cudnn.allow_tf32 = True

    torch.manual_seed(args.seed + rank)
    model = build_model().to(device)
    ema = {k: v.detach().clone().float() for k, v in model.state_dict().items()}
    opt = torch.optim.Adam(model.parameters(), lr=args.lr, betas=(0.9, 0.999))
    step = 0
    best = -math.inf

    args.out.mkdir(parents=True, exist_ok=True)
    last = args.out / "last.pt"
    if last.exists():
        ckpt = torch.load(last, map_location="cpu", weights_only=False)
        model.load_state_dict(ckpt["model"])
        ema = {k: v.to(device) for k, v in ckpt["ema"].items()}
        opt.load_state_dict(ckpt["optim"])
        scaler.load_state_dict(ckpt["scaler"])
        step, best = ckpt["step"], ckpt.get("best", -math.inf)
        if main_proc:
            print(f"resumed from step {step}")
    ema = {k: v.to(device) for k, v in ema.items()}

    train_model = torch.nn.parallel.DistributedDataParallel(model, device_ids=[device.index]) if distributed else model

    dataset = MixDataset(args.manifest, synth_prob=args.synth_prob, no_vocals_prob=args.no_vocals_prob,
                         seed=args.seed * 7919 + step)  # new stream after a resume
    loader = torch.utils.data.DataLoader(dataset, batch_size=args.batch, num_workers=args.workers,
                                         pin_memory=True, persistent_workers=args.workers > 0,
                                         prefetch_factor=4 if args.workers > 0 else None)
    eval_items = make_fixed_set(MixDataset(args.eval_manifest if args.eval_manifest is not None else args.manifest, synth_prob=args.synth_prob, seed=10_000),
                                args.eval_items, seed=12345) if main_proc else []

    if main_proc:
        print(f"model {count_parameters(model) / 1e6:.1f}M params | {world} x {device} | amp {amp_dtype} | "
              f"batch {args.batch * world} | data: {dataset.describe()}")
        (args.out / "args.json").write_text(json.dumps(vars(args), default=str, indent=2))

    def save(path: Path, extra=None):
        tmp = path.with_suffix(".tmp")
        torch.save({"model": model.state_dict(), "ema": {k: v.cpu() for k, v in ema.items()},
                    "optim": opt.state_dict(), "scaler": scaler.state_dict(), "step": step, "best": best,
                    "args": vars(args)} | (extra or {}), tmp)
        tmp.replace(path)

    def ema_model_eval():
        backup = {k: v.detach().clone() for k, v in model.state_dict().items()}
        model.load_state_dict(ema)
        scores = evaluate(model, eval_items, device)
        model.load_state_dict(backup)
        return scores

    metrics = (args.out / "metrics.jsonl").open("a") if main_proc else None
    start = time.time()
    t_log, loss_acc, n_acc = time.time(), 0.0, 0
    train_model.train()
    for mix, stems in loader:
        if step >= args.steps:
            break
        mix = mix.to(device, non_blocking=True)
        stems = stems.to(device, non_blocking=True)

        lr = args.lr * min(1.0, (step + 1) / args.warmup)
        lr *= 0.5 * (1 + math.cos(math.pi * min(1.0, step / args.steps))) * 0.9 + 0.1  # cosine to 10 %
        for g in opt.param_groups:
            g["lr"] = lr

        with torch.autocast(device.type, dtype=amp_dtype, enabled=device.type == "cuda"):
            est = train_model(mix)
        loss = F.l1_loss(est.float(), stems)
        opt.zero_grad(set_to_none=True)
        scaler.scale(loss).backward()
        if args.grad_clip > 0:
            scaler.unscale_(opt)
            torch.nn.utils.clip_grad_norm_(model.parameters(), args.grad_clip)
        scaler.step(opt)
        scaler.update()
        with torch.no_grad():
            for k, v in model.state_dict().items():
                if v.dtype.is_floating_point:
                    ema[k].lerp_(v.float(), 1 - args.ema)
                else:
                    ema[k].copy_(v)
        step += 1
        loss_acc += loss.item()
        n_acc += 1

        if main_proc and step % args.log_every == 0:
            dt = time.time() - t_log
            rec = {"step": step, "loss": round(loss_acc / n_acc, 5), "lr": lr,
                   "it_s": round(n_acc / dt, 2), "hours": round((time.time() - start) / 3600, 3)}
            print(json.dumps(rec), flush=True)
            metrics.write(json.dumps(rec) + "\n")
            metrics.flush()
            t_log, loss_acc, n_acc = time.time(), 0.0, 0

        if main_proc and step % args.eval_every == 0:
            scores = ema_model_eval()
            rec = {"step": step, "eval_sdr": scores}
            print(json.dumps(rec), flush=True)
            metrics.write(json.dumps(rec) + "\n")
            metrics.flush()
            if scores["mean"] > best:
                best = scores["mean"]
                save(args.out / "best.pt", {"eval": scores})

        if main_proc and step % args.ckpt_every == 0:
            save(last)

        if args.max_hours and (time.time() - start) / 3600 > args.max_hours:
            if main_proc:
                print("max-hours reached, stopping")
            break

    if main_proc:
        save(last)
        print(json.dumps({"step": step, "final_eval_sdr": ema_model_eval()}), flush=True)
    if distributed:
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
