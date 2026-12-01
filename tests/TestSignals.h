// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"

#include <filesystem>
#include <vector>

namespace rmx::test {

/// Four-on-the-floor loop: kick on every beat, open hat on the off-beats.
AudioData technoLoop(double bpm, double seconds, double sampleRate = 44100.0, double firstBeat = 0.0);

AudioData sine(double frequency, double amplitude, double seconds, double sampleRate = 48000.0, int channels = 2);

/// Sustained chords (each a list of MIDI notes), one per bar of 2 s, repeated to fill `seconds`.
AudioData chords(const std::vector<std::vector<int>>& progression, double seconds, double sampleRate = 44100.0);

/// Frequency estimated from zero crossings on the middle half of channel 0.
double zeroCrossingFrequency(const AudioData& audio);

double rms(const std::vector<float>& v, std::size_t from = 0, std::size_t to = 0);

/// A fresh empty directory under the system temp dir.
std::filesystem::path tempDir(const char* name);

} // namespace rmx::test
