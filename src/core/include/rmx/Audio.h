// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace rmx {

/// Error raised by any ex-rmx operation that cannot complete.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Progress callback: fraction in [0, 1]. Return false to cancel.
using ProgressFn = std::function<bool(double fraction)>;

/// Non-interleaved floating point audio held in memory.
struct AudioData {
    double sampleRate = 48000.0;
    std::vector<std::vector<float>> channels;

    AudioData() = default;
    AudioData(int numChannels, std::size_t numFrames, double rate)
        : sampleRate(rate), channels(static_cast<std::size_t>(numChannels), std::vector<float>(numFrames, 0.0f)) {}

    [[nodiscard]] int numChannels() const noexcept { return static_cast<int>(channels.size()); }
    [[nodiscard]] std::size_t numFrames() const noexcept { return channels.empty() ? 0 : channels.front().size(); }
    [[nodiscard]] double durationSeconds() const noexcept { return sampleRate > 0 ? double(numFrames()) / sampleRate : 0.0; }
    [[nodiscard]] bool empty() const noexcept { return numFrames() == 0; }

    /// Average of all channels.
    [[nodiscard]] std::vector<float> mono() const;
    /// Same content with exactly two channels (mono is duplicated, extra channels are dropped).
    [[nodiscard]] AudioData toStereo() const;
};

/// Decodes WAV, AIFF, FLAC, Ogg Vorbis or MP3. If targetSampleRate > 0 the
/// audio is resampled (windowed sinc) to that rate.
AudioData loadAudio(const std::filesystem::path& file, double targetSampleRate = 0.0);

/// High quality sample rate conversion.
AudioData resample(const AudioData& in, double targetSampleRate);

enum class SampleFormat { Int16, Int24, Float32 };

/// Writes a WAV file (dithering is not applied in this version).
void writeWav(const std::filesystem::path& file, const AudioData& audio, SampleFormat format = SampleFormat::Int24);

/// Writes a FLAC file (16 or 24 bit).
void writeFlac(const std::filesystem::path& file, const AudioData& audio, int bitsPerSample = 24);

/// Highest absolute sample value, in dBFS (-144 for silence).
double samplePeakDb(const AudioData& audio);

/// Multiplies every sample by a linear gain.
void applyGain(AudioData& audio, float gain);

inline float dbToGain(double db) { return db <= -150.0 ? 0.0f : static_cast<float>(std::pow(10.0, db / 20.0)); }

} // namespace rmx
