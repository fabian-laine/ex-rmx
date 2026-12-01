# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Exports a trained checkpoint to the binary format read by demucs.cpp.

Format (same as demucs.cpp's convert-pth-to-ggml.py): int32 magic "dmc4",
then for every tensor of the state dict, in order: int32 n_dims, int32
name length, n_dims x int32 shape, name bytes, float16 data.
"""

import argparse
import struct
from pathlib import Path

import torch

from .model import build_model

MAGIC_4_SOURCES = 0x646D6334


def export(state_dict: dict, out: Path) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("wb") as f:
        f.write(struct.pack("i", MAGIC_4_SOURCES))
        for name, tensor in state_dict.items():
            data = tensor.detach().to(torch.float16).cpu().squeeze().numpy()
            encoded = name.encode("utf-8")
            f.write(struct.pack("ii", data.ndim, len(encoded)))
            for dim in data.shape:
                f.write(struct.pack("i", dim))
            f.write(encoded)
            data.tofile(f)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkpoint", type=Path, help="checkpoint .pt written by rmxsep-train")
    parser.add_argument("output", type=Path, help="e.g. ggml-model-rmxsep-4s-f16.bin")
    parser.add_argument("--raw", action="store_true", help="use raw weights instead of the EMA")
    args = parser.parse_args()

    ckpt = torch.load(args.checkpoint, map_location="cpu", weights_only=False)
    state = ckpt["model"] if args.raw or "ema" not in ckpt else ckpt["ema"]
    # Validate against the architecture before writing.
    model = build_model()
    model.load_state_dict(state)
    export(model.state_dict(), args.output)
    print(f"wrote {args.output} ({args.output.stat().st_size / 1e6:.1f} MB, {len(state)} tensors)")


if __name__ == "__main__":
    main()
