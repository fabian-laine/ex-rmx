# Contributing to ex·rmx

Thanks for helping! Code, sounds, style recipes, translations, documentation and bug reports are all welcome.

## Ground rules

- Be kind: the [code of conduct](CODE_OF_CONDUCT.md) applies everywhere.
- Open an issue before large changes so we can agree on the approach.
- Every dependency, sample, preset and model must have a license compatible with AGPL-3.0-or-later. **No model weights with unclear or non-commercial terms.** See [docs/licensing.md](docs/licensing.md).

## Developer Certificate of Origin

We use the [DCO](https://developercertificate.org/) instead of a CLA: you keep your copyright, and nobody can relicense the project as closed source. Sign off every commit:

```bash
git commit -s -m "Add swing to the drum machine"
```

This adds `Signed-off-by: Your Name <you@example.org>`, certifying that you wrote the change or have the right to submit it under the project's license.

## Workflow

1. Fork, create a branch from `main`.
2. Build and run the tests: `cmake --preset release && cmake --build --preset release && ctest --preset release`.
3. Format C++ with `clang-format` (config at the repo root).
4. Add an SPDX header to new source files:
   ```cpp
   // SPDX-FileCopyrightText: 2026 ex-rmx contributors
   // SPDX-License-Identifier: AGPL-3.0-or-later
   ```
5. Open a pull request describing what changes for users.

## Engine rules

- The public API in `src/core/include/rmx` must not expose JUCE types.
- Code called from the audio thread (`Renderer::mix`, `Player` callback) must not allocate, lock, log or throw.
- Every DSP change comes with a test that measures something (frequency, level, timing), not only "it runs".
