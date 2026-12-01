# ex·rmx

**Free and open source remix studio for electronic music** — techno, house, tech house, melodic, minimal, afro house, hardgroove, DnB…

Drop a track, split it into stems, pick a style, and get a club-ready remix. Simple enough for a first remix, deep enough for seasoned producers. Runs on Linux (Fedora first), macOS and Windows. No account, no subscription, no telemetry, works offline.

> **Status: milestone M0 — engine prototype.** There is no graphical interface yet: the engine is driven by the `rmx` command line tool. See the [roadmap](#roadmap).

*En français : ex·rmx est un studio de remix libre (AGPL-3.0) pour la musique électronique. Le jalon M0 fournit le moteur audio et un outil en ligne de commande ; l'interface graphique arrive au jalon M1.*

## What works today (M0)

| | |
|---|---|
| **Analysis** | tempo + beat grid (±0.01 BPM on steady 4/4), key with Camelot notation, integrated loudness (EBU R128) and true peak |
| **Warp** | high quality time-stretch and pitch-shift ([Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)) |
| **Stem separation** | drums / bass / other / vocals with Hybrid Transformer Demucs via [demucs.cpp](https://github.com/sevagh/demucs.cpp), CPU only, **model not included** ([why](docs/separation.md)) |
| **Projects** | open JSON format ([spec](docs/project-format.md)): tracks, clips, warp, transpose, gain, pan, mute/solo |
| **Render** | offline mixdown to WAV (16/24/32-bit float) or FLAC |
| **Playback** | real-time on PipeWire/JACK/ALSA, CoreAudio, WASAPI |

## Quick start

```bash
rmx analyze track.wav                          # 124.00 BPM, A minor / 8A, -9.1 LUFS
rmx separate track.wav -o stems/               # needs a model, see docs/separation.md
rmx new stems/ -o remix/remix.rmx.json --bpm 128
# edit remix/remix.rmx.json: mute, move, transpose clips...
rmx play remix/remix.rmx.json
rmx render remix/remix.rmx.json -o remix.wav --peak -1
rmx tempo loop.wav loop-130.wav --to 130       # quick warp of a single file
```

## Building

Requirements: CMake ≥ 3.24, a C++20 compiler (GCC 13+, Clang 16+, MSVC 2022), Ninja (recommended). Dependencies (JUCE, Signalsmith Stretch, demucs.cpp, Eigen, Catch2) are downloaded and pinned by hash at configure time.

**Fedora**
```bash
sudo dnf install gcc-c++ cmake ninja-build git pkgconf alsa-lib-devel pipewire-jack-audio-connection-kit-devel
cmake --preset release && cmake --build --preset release && ctest --preset release
./build/src/cli/rmx --help
```

**Ubuntu / Debian**
```bash
sudo apt install build-essential cmake ninja-build git pkg-config libasound2-dev libjack-jackd2-dev
```

**macOS** (Xcode command line tools) `brew install cmake ninja` · **Windows**: Visual Studio 2022 with the C++ workload.

Options: `-DRMX_WITH_SEPARATION=OFF` (preset `minimal`), `-DRMX_AUDIO_DEVICES=OFF|ON|AUTO`, `-DRMX_BUILD_TESTS=OFF`.

## Roadmap

| Milestone | Content |
|---|---|
| **M0** (now) | engine, analysis, warp, separation, render, CLI, CI on 3 OS |
| **M1** | guided mode UI, sections view, 6 style recipes, macros, drum machine, bass synth, Flatpak |
| **M2** | studio mode: timeline, mixer, automation, VST3/CLAP/LV2 plugin hosting, MIDI learn |
| **M3** | v1.0: coach, mastering, DAWproject export, DJ tools, signed macOS/Windows builds, Flathub |

## Documentation

- [Architecture](docs/architecture.md)
- [Project file format](docs/project-format.md)
- [Stem separation and model licensing](docs/separation.md)
- [Licensing policy](docs/licensing.md)
- [Contributing](CONTRIBUTING.md) · [Code of conduct](CODE_OF_CONDUCT.md)

## License

ex·rmx is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public License v3.0 or later** ([LICENSE](LICENSE)). Documentation and recipes: CC BY-SA 4.0. Bundled sounds (from M1): CC0.

Remixing a copyrighted track for yourself is one thing; publishing it requires the rights holders' permission. Look for official stems from remix contests and Creative Commons music.
