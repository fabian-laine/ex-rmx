// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"

#include <filesystem>
#include <string>
#include <vector>

namespace rmx {

struct Stem {
    std::string name; ///< "drums", "bass", "other", "vocals" (+ "guitar", "piano" for 6-source models)
    AudioData audio;  ///< Same sample rate and length as the input, stereo.
};

/// Where the separation model is looked up when none is given:
/// $RMX_MODEL_DIR, else the per-user data directory (e.g. ~/.local/share/ex-rmx/models).
std::filesystem::path defaultSeparationModel();

/// Splits a mix into stems with a Hybrid Transformer Demucs model (demucs.cpp
/// inference, CPU). The model file is NOT shipped with ex-rmx: see docs/separation.md.
/// Runs on several threads; blocks until done. progress may return false to cancel.
std::vector<Stem> separateStems(const AudioData& mix, const std::filesystem::path& modelFile,
                                const ProgressFn& progress = {}, int maxThreads = 0);

} // namespace rmx
