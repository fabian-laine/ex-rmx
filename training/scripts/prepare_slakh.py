# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Slakh2100 (redux, CC BY 4.0) -> drums/bass/other stems + manifests.

Each track's instrument stems are summed by class (Drums -> drums, Bass ->
bass, everything else -> other). The `omitted/` duplicates are skipped.
With --delete-raw the source track folder is removed once converted.
"""

import argparse
import json
import shutil
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import soundfile as sf
import yaml

LICENSE = "CC-BY-4.0"
ATTRIBUTION = "Slakh2100 by E. Manilow, G. Wichern, P. Seetharaman, J. Le Roux (CC BY 4.0), zenodo.org/records/4599666"


def stem_of(inst_class: str) -> str:
    if inst_class == "Drums":
        return "drums"
    if inst_class == "Bass":
        return "bass"
    return "other"


def convert(track: Path, out_dir: Path, delete_raw: bool):
    if not (track / "metadata.yaml").exists():
        return []
    meta = yaml.safe_load((track / "metadata.yaml").read_text())
    sums: dict[str, np.ndarray] = {}
    sr = 44100
    for sid, info in (meta.get("stems") or {}).items():
        f = track / "stems" / f"{sid}.flac"
        if not info.get("audio_rendered", True) or not f.exists():
            continue
        x, sr = sf.read(f, dtype="float32")
        if x.ndim > 1:
            x = x.mean(axis=1)
        s = stem_of(info.get("inst_class", ""))
        if s in sums:
            n = max(len(sums[s]), len(x))
            sums[s] = np.pad(sums[s], (0, n - len(sums[s]))) + np.pad(x, (0, n - len(x)))
        else:
            sums[s] = x
    lines = []
    if sums:
        out = out_dir / track.name
        out.mkdir(parents=True, exist_ok=True)
        for s, x in sums.items():
            peak = float(np.max(np.abs(x)))
            if peak < 1e-4:
                continue
            if peak > 1.0:
                x = x / peak
            p = out / f"{s}.flac"
            sf.write(p, x, sr, subtype="PCM_16")
            lines.append(json.dumps({"path": str(p), "stem": s, "license": LICENSE, "source": "slakh2100",
                                     "group": f"slakh-{track.name}", "frames": len(x), "sr": sr}))
    if delete_raw:
        shutil.rmtree(track)
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("raw", type=Path, help=".../slakh2100_flac_redux")
    ap.add_argument("out", type=Path, help="output root, e.g. /data/slakh")
    ap.add_argument("manifests", type=Path)
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--delete-raw", action="store_true")
    args = ap.parse_args()
    args.manifests.mkdir(parents=True, exist_ok=True)
    for split in ("train", "validation", "test"):
        tracks = sorted(p for p in (args.raw / split).iterdir() if p.is_dir())
        with ProcessPoolExecutor(args.workers) as pool, open(args.manifests / f"slakh_{split}.jsonl", "w") as m:
            for i, lines in enumerate(pool.map(convert, tracks, [args.out / split] * len(tracks),
                                               [args.delete_raw] * len(tracks), chunksize=4)):
                for line in lines:
                    m.write(line + "\n")
                if i % 100 == 0:
                    print(f"{split}: {i}/{len(tracks)}", flush=True)
    (args.out / "ATTRIBUTION.txt").write_text(ATTRIBUTION + "\n")


if __name__ == "__main__":
    main()
