# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Training data: random mixtures built on the fly.

Sources of stems:
- the procedural generator (synth.py): drums, bass, other, always coherent;
- manifests (JSONL) of real recordings, one line per file:
    {"path": "...", "stem": "vocals", "license": "CC-BY-4.0",
     "source": "librispeech", "group": "track-id", "frames": 123, "sr": 44100}
  `group` ties the stems of one multitrack song together.

Every manifest entry must carry a license from ALLOWED_LICENSES; anything else
is rejected at load time, so a non-free file can never reach training.
"""

from __future__ import annotations

import json
import random
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import soundfile as sf
import torch
from scipy import signal

from . import synth
from .model import SAMPLE_RATE, SEGMENT, SOURCES

ALLOWED_LICENSES = {"CC0-1.0", "CC-BY-4.0", "CC-BY-3.0", "CC-BY-SA-4.0", "CC-BY-SA-3.0", "PDDL-1.0", "MIT", "Apache-2.0", "generated"}
SEGMENT_FRAMES = int(SEGMENT * SAMPLE_RATE)


@dataclass
class Entry:
    path: Path
    stem: str
    license: str
    source: str
    group: str
    frames: int
    sr: int


def load_manifest(path: Path) -> list[Entry]:
    entries = []
    root = path.parent
    for i, line in enumerate(path.read_text().splitlines()):
        if not line.strip():
            continue
        d = json.loads(line)
        lic = d.get("license", "")
        if lic not in ALLOWED_LICENSES:
            raise ValueError(f"{path}:{i + 1}: license '{lic}' is not allowed for training")
        if d["stem"] not in SOURCES:
            raise ValueError(f"{path}:{i + 1}: unknown stem {d['stem']}")
        p = Path(d["path"])
        entries.append(Entry(p if p.is_absolute() else root / p, d["stem"], lic, d.get("source", ""),
                             d.get("group", d["path"]), int(d["frames"]), int(d.get("sr", SAMPLE_RATE))))
    return entries


def read_at(entry: Entry, start: int, frames: int) -> np.ndarray:
    """Stereo excerpt at 44.1 kHz starting at `start` (in 44.1 kHz frames)."""
    src_start = start * entry.sr // SAMPLE_RATE
    src_frames = int(np.ceil(frames * entry.sr / SAMPLE_RATE))
    x, sr = sf.read(entry.path, start=src_start, frames=src_frames, dtype="float32", always_2d=True)
    x = x.T
    if x.shape[0] == 1:
        x = np.repeat(x, 2, axis=0)
    x = x[:2]
    if sr != SAMPLE_RATE:
        x = signal.resample_poly(x, SAMPLE_RATE, sr, axis=-1).astype(np.float32)
    if x.shape[-1] < frames:
        x = np.pad(x, ((0, 0), (0, frames - x.shape[-1])))
    return x[:, :frames]


def read_crop(entry: Entry, frames: int, rng: random.Random, min_rms: float = 1e-3, tries: int = 6) -> np.ndarray:
    """Random stereo crop of `frames` at 44.1 kHz, preferring non-silent ones."""
    best = None
    for _ in range(tries):
        total = entry.frames * SAMPLE_RATE // entry.sr
        x = read_at(entry, rng.randrange(0, max(1, total - frames)), frames)
        rms = float(np.sqrt(np.mean(x**2)))
        if rms >= min_rms:
            return x
        if best is None or rms > best[0]:
            best = (rms, x)
    return best[1]


def place_randomly(x: np.ndarray, rng: random.Random) -> np.ndarray:
    """Vocals rarely fill a whole segment in electronic music: keep a random part."""
    n = x.shape[-1]
    if rng.random() < 0.5:
        return x
    a = rng.randrange(0, n // 2)
    b = rng.randrange(a + n // 4, n + 1)
    out = np.zeros_like(x)
    fade = min(2048, (b - a) // 4)
    seg = x[:, a:b].copy()
    seg[:, :fade] *= np.linspace(0, 1, fade)
    seg[:, -fade:] *= np.linspace(1, 0, fade)
    out[:, a:b] = seg
    return out


class MixDataset(torch.utils.data.IterableDataset):
    """Infinite stream of (mix, stems) tensors: mix (2, T), stems (4, 2, T).

    weights: probability of taking each stem from the generator vs a manifest,
    e.g. {"synth": 0.5, "real": 0.5}.
    """

    def __init__(self, manifests: list[Path], synth_prob: float = 0.5, coherent_prob: float = 0.5,
                 no_vocals_prob: float = 0.25, seed: int = 0, frames: int = SEGMENT_FRAMES):
        self.entries: dict[str, list[Entry]] = defaultdict(list)
        self.groups: dict[str, dict[str, Entry]] = defaultdict(dict)
        for m in manifests:
            for e in load_manifest(Path(m)):
                self.entries[e.stem].append(e)
                self.groups[e.group][e.stem] = e
        self.multitrack = [g for g, stems in self.groups.items() if len(stems) >= 2]
        self.synth_prob = synth_prob
        self.coherent_prob = coherent_prob
        self.no_vocals_prob = no_vocals_prob
        self.seed = seed
        self.frames = frames

    def describe(self) -> str:
        parts = [f"{s}: {len(self.entries[s])} files" for s in SOURCES]
        return ", ".join(parts) + f", {len(self.multitrack)} multitrack songs"

    def _sample(self, rng: random.Random, nprng: np.random.Generator) -> tuple[np.ndarray, np.ndarray]:
        frames = self.frames
        stems = {s: None for s in SOURCES}

        # 1. A coherent base: either a synthetic track or a real multitrack song.
        if rng.random() < self.synth_prob or not self.multitrack:
            gen = synth.render(nprng, seconds=frames / SAMPLE_RATE)
            for k, v in gen.items():
                stems[k] = v[:, :frames]
        elif rng.random() < self.coherent_prob:
            group = self.groups[rng.choice(self.multitrack)]
            shortest = min(e.frames * SAMPLE_RATE // e.sr for e in group.values())
            start = rng.randrange(0, max(1, shortest - frames))  # same offset for every stem
            for s, e in group.items():
                stems[s] = read_at(e, start, frames)

        # 2. Fill the gaps (and sometimes swap) with random real stems: remix augmentation.
        for s in SOURCES:
            if s == "vocals":
                continue
            if (stems[s] is None or rng.random() < 0.2) and self.entries[s]:
                stems[s] = read_crop(rng.choice(self.entries[s]), frames, rng)

        if self.entries["vocals"] and rng.random() > self.no_vocals_prob:
            stems["vocals"] = place_randomly(read_crop(rng.choice(self.entries["vocals"]), frames, rng), rng)

        out = np.zeros((len(SOURCES), 2, frames), dtype=np.float32)
        for i, s in enumerate(SOURCES):
            x = stems[s]
            if x is None:
                continue
            # Mono sources (Slakh, many a cappellas): random pan + short Haas delay.
            if np.allclose(x[0], x[1]) and rng.random() < 0.8:
                pan = rng.uniform(-0.6, 0.6)
                x = np.stack([x[0] * np.sqrt(0.5 * (1 - pan)), x[1] * np.sqrt(0.5 * (1 + pan))]) * np.sqrt(2)
                d = rng.randrange(0, int(0.012 * SAMPLE_RATE))
                if d and rng.random() < 0.5:
                    ch = rng.randrange(2)
                    x[ch] = np.concatenate([np.zeros(d, np.float32), x[ch, :-d]])
            # Augmentations: gain, channel swap, polarity.
            x = x * (10 ** (rng.uniform(-9, 3) / 20))
            if rng.random() < 0.5:
                x = x[::-1]
            if rng.random() < 0.5:
                x = -x
            out[i] = x
        mix = out.sum(axis=0)
        peak = float(np.max(np.abs(mix)))
        if peak > 0.99:
            out *= 0.99 / peak
            mix *= 0.99 / peak
        return mix, out

    def __iter__(self):
        info = torch.utils.data.get_worker_info()
        worker = info.id if info is not None else 0
        rank = torch.distributed.get_rank() if torch.distributed.is_initialized() else 0
        seed = self.seed * 1_000_003 + rank * 1000 + worker
        rng = random.Random(seed)
        nprng = np.random.default_rng(seed)
        while True:
            mix, stems = self._sample(rng, nprng)
            yield torch.from_numpy(mix), torch.from_numpy(stems)


def make_fixed_set(dataset: MixDataset, count: int, seed: int) -> list[tuple[torch.Tensor, torch.Tensor]]:
    """Deterministic validation batch from the same distribution."""
    rng = random.Random(seed)
    nprng = np.random.default_rng(seed)
    items = []
    for _ in range(count):
        mix, stems = dataset._sample(rng, nprng)
        items.append((torch.from_numpy(mix), torch.from_numpy(stems)))
    return items
