// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"

#include <string>

namespace rmx {

struct TempoEstimate {
    double bpm = 0.0;              ///< Beats per minute, folded into [88, 176).
    double firstBeatSeconds = 0.0; ///< Position of the first beat of the grid.
    double confidence = 0.0;       ///< 0 (guess) .. 1 (strong, steady pulse).
};

/// Estimates a constant tempo and beat grid phase. Tuned for 4/4 electronic music.
TempoEstimate estimateTempo(const AudioData& audio);

struct KeyEstimate {
    int tonic = 0;         ///< Pitch class, 0 = C .. 11 = B.
    bool minor = true;
    double confidence = 0.0; ///< Correlation margin between best and second best key, 0..1.

    [[nodiscard]] std::string name() const;    ///< e.g. "A minor"
    [[nodiscard]] std::string shortName() const; ///< e.g. "Am"
    [[nodiscard]] std::string camelot() const; ///< e.g. "8A"
};

/// Estimates the global key (Temperley key profiles over a chromagram).
KeyEstimate estimateKey(const AudioData& audio);

struct LoudnessResult {
    double integratedLufs = -144.0; ///< ITU-R BS.1770-4 / EBU R128 integrated loudness.
    double samplePeakDb = -144.0;
    double truePeakDb = -144.0;     ///< 4x oversampled peak (dBTP).
};

LoudnessResult measureLoudness(const AudioData& audio);

} // namespace rmx
