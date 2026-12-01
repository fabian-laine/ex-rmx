// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"

namespace rmx {

struct StretchSettings {
    std::size_t outputFrames = 0; ///< Length of the result, in frames at the input sample rate.
    double semitones = 0.0;       ///< Pitch shift, independent of the time stretch.
};

/// Time-stretches and/or pitch-shifts a whole buffer (Signalsmith Stretch).
/// Output length is exact; output sample rate equals the input's.
AudioData stretch(const AudioData& in, const StretchSettings& settings);

/// Convenience: changes the tempo from sourceBpm to targetBpm.
AudioData changeTempo(const AudioData& in, double sourceBpm, double targetBpm, double semitones = 0.0);

} // namespace rmx
