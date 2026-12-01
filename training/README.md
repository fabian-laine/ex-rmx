# rmxsep — training ex·rmx's own separation weights

ex·rmx does not ship the original htdemucs weights: their license is unclear
(see `docs/licensing.md`). This package trains the **same HTDemucs
architecture** (the 4-source layout `demucs.cpp` loads, 42 M parameters) from
scratch, only on data whose license allows it:

| Stem | Sources |
|---|---|
| drums, bass, other | procedural electronic generator (`rmxsep/synth.py`, no external material) + Slakh2100 redux (CC BY 4.0) |
| vocals | ccMixter a cappellas (CC BY / CC0 only, attribution list generated), VocalSet (CC BY 4.0), LibriTTS-R (CC BY 4.0) |

Manifests are checked against an allowlist at load time (`rmxsep/data.py`):
NonCommercial, NoDerivatives and ShareAlike material is rejected.

```sh
uv venv --python 3.12 .venv && uv pip install -e .
python scripts/prepare_slakh.py RAW_DIR /data/slakh /data/manifests --delete-raw
python scripts/fetch_vocals.py /data/vocals /data/manifests
python -m rmxsep.train --out runs/v1 --manifest /data/manifests/slakh_train.jsonl /data/manifests/vocals_*.jsonl
python -m rmxsep.export_ggml runs/v1/best.pt ggml-model-rmxsep-4s-f16.bin
rmx separate song.wav -o stems/ --model ggml-model-rmxsep-4s-f16.bin
```

`scripts/vm_pipeline.sh` runs the whole chain on a GPU VM;
`scripts/watch_and_stop.sh` fetches the results and stops the VM when it ends.

The vendored model code in `rmxsep/third_party/demucs` is MIT (Meta Platforms).
