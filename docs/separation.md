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

## Plan for free weights

Train ex·rmx's own separation model on audio with clear licenses (Creative Commons multitracks, contest stems released for this purpose, synthetic mixes from CC0 sample libraries) and publish weights under MIT or Apache-2.0 together with the training code and data list.
