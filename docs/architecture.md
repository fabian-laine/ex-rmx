# Architecture (M0)

```
src/core/                 rmx_core static library: the audio engine
  include/rmx/            public API, plain C++20 (no JUCE types)
    Audio.h               AudioData, decode/encode, resampling
    Analysis.h            tempo + beat grid, key, loudness
    Stretch.h             time-stretch / pitch-shift
    Project.h             project model + JSON I/O
    Renderer.h            prepares clips, real-time safe mixing
    Player.h              real-time output
    Separation.h          stem separation (optional)
  src/                    implementations (JUCE, Signalsmith, demucs.cpp)
src/cli/                  rmx command line tool
tests/                    Catch2 unit tests on synthetic signals
```

## Data flow

```
audio file ──loadAudio──► AudioData ──estimateTempo/Key──► analysis
     │                         └──separateStems──► stems/*.wav
     ▼
Project (JSON) ──Renderer::prepare──► warped clip buffers (offline, heavy)
                                     │
                    Renderer::mix ◄──┘ (real-time safe: sums buffers, applies gain/pan/mute/solo)
                        │
             Player (audio thread)  or  renderAll() ──► WAV / FLAC
```

## Design decisions

- **Warp is pre-rendered.** Clips are stretched once in `prepare()`; playback only sums buffers. This keeps the audio thread trivial and glitch-free. Real-time warping (needed for live tempo changes in the UI) comes in M1, using Signalsmith's streaming API.
- **JUCE stays behind the API.** The UI (M1) can use JUCE's WebView or something else; tests and tools never see JUCE.
- **Analysis is tuned for 4/4 electronic music**: tempo folded into 88–176 BPM, integer tempi preferred, grid phase taken from the kick band.
- **Separation is CPU-only in M0** (demucs.cpp). A 4-minute track takes several minutes. GPU inference is an M1 topic.

## Known limits of M0

- Constant tempo only; no downbeat (bar start) detection yet.
- Key detection is validated on synthetic chords only; real-track evaluation set to build.
- No limiter: `render --peak` only normalises the peak.
- Real-time playback cannot change tempo on the fly (re-prepare needed).
