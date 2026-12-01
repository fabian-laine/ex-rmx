# Licensing policy

| What | License |
|---|---|
| Source code | AGPL-3.0-or-later |
| Documentation, recipes, tutorials | CC BY-SA 4.0 |
| Bundled sounds and kits | CC0 1.0 |
| Models trained by the project | MIT or Apache-2.0 |

## Third-party components (M0)

| Component | Use | License |
|---|---|---|
| JUCE 9.0.6 | audio I/O, codecs, DSP | AGPL-3.0 (dual licensed) |
| Signalsmith Stretch 1.4.0 + Signalsmith Linear 0.6.4 | time-stretch / pitch-shift | MIT |
| demucs.cpp @ 4edae49 | stem separation inference | MIT |
| Eigen (3.4.90 snapshot) | linear algebra for demucs.cpp | MPL-2.0 |
| Catch2 3.16.1 | tests only | BSL-1.0 |

All are pinned by version and SHA-256 in `cmake/RmxDependencies.cmake`.

## Rules

1. A new dependency needs a license compatible with AGPL-3.0-or-later, recorded in the table above in the same pull request.
2. **Model weights** must have an explicit free license from their authors, and documented training data. Unclear, research-only or non-commercial weights are not shipped, hosted or auto-downloaded.
3. Samples and presets must be original or CC0, with their origin declared.
4. Files carry SPDX headers; `reuse lint` runs in CI.
