# Stem separation and model licensing

ex·rmx separates a mix into **drums, bass, other, vocals** using the Hybrid Transformer Demucs architecture, run on the CPU by [demucs.cpp](https://github.com/sevagh/demucs.cpp) (MIT).

## Why the model is not included

The inference *code* is MIT. The pretrained *weights* are a different matter. The Demucs author writes (adefossez/demucs README, "License"):

> The license of the weights is not clear: MusDB contains some data that were only usable for research purpose. […] The 6 source variant of htdemucs was trained only on Meta internal dataset, which likely means CC-NC-BY license is applicable.

ex·rmx only distributes material under clear, free licenses. So **ex·rmx does not ship, host or automatically download these weights.** The separation feature is marked *experimental* until a model with clear, free weights exists.

## Using a model you obtained yourself

`rmx separate` looks for `ggml-model-htdemucs-4s-f16.bin` (demucs.cpp format) in:

- `$RMX_MODEL_DIR`, if set;
- Linux: `$XDG_DATA_HOME/ex-rmx/models/` (default `~/.local/share/ex-rmx/models/`);
- macOS: `~/Library/Application Support/ex-rmx/models/`;
- Windows: `%APPDATA%\ex-rmx\models\`;

or takes `--model <file>`. The demucs.cpp README explains how to obtain or convert weights. Check that your use complies with their terms.

## Performance (M0)

CPU only. On an 8-core desktop (i7-9700KF), a 20 s excerpt takes about 2.5 min on one thread; full tracks are split over up to 4 threads (~2 GB of RAM each). GPU inference is planned for M1.

## Our own weights (in progress)

`training/` trains the same 4-source HTDemucs architecture from scratch, only on
data with clear licenses: a procedural electronic-music generator, Slakh2100
(CC BY 4.0) for drums/bass/other, and CC BY / CC0 vocals (ccMixter a cappellas,
VocalSet, LibriTTS-R). Exported files use the demucs.cpp format, so
`rmx separate --model ggml-model-rmxsep-4s-f16.bin` works unchanged. The
weights will be published with the training code, the exact data manifests and
the full attribution list once their quality is measured. See `training/README.md`.
