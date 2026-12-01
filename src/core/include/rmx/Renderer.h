// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"
#include "rmx/Project.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace rmx {

/// Turns a Project into audio.
///
/// prepare() decodes, resamples and warps every clip ahead of time (the
/// expensive part). After that, mix() only sums pre-rendered buffers: it
/// does not allocate or lock and is safe to call from a real-time audio
/// thread. Track mute/solo/gain/pan can be changed while playing.
class Renderer {
public:
    /// baseDir resolves relative clip paths. sampleRate 0 = project rate.
    Renderer(Project project, std::filesystem::path baseDir, double sampleRate = 0.0);
    ~Renderer();

    void prepare(const ProgressFn& progress = {});

    [[nodiscard]] double sampleRate() const noexcept { return rate_; }
    [[nodiscard]] std::int64_t lengthFrames() const noexcept { return lengthFrames_; }
    [[nodiscard]] const Project& project() const noexcept { return project_; }

    /// Adds (does not clear) numFrames of the stereo mix starting at
    /// timeline frame `start` into left/right. Real-time safe.
    void mix(float* left, float* right, std::int64_t start, int numFrames) const noexcept;

    /// Renders the whole project to a new stereo buffer.
    [[nodiscard]] AudioData renderAll() const;

    // Live mixer controls (real-time safe, any thread).
    void setTrackMute(std::size_t track, bool mute);
    void setTrackSolo(std::size_t track, bool solo);
    void setTrackGainDb(std::size_t track, double gainDb);

private:
    struct PreparedClip {
        std::int64_t start = 0;
        AudioData audio; // stereo, at rate_
    };
    struct LiveTrack {
        std::atomic<float> gain{1.0f};
        std::atomic<float> pan{0.0f};
        std::atomic<bool> mute{false};
        std::atomic<bool> solo{false};
        std::vector<PreparedClip> clips;
    };

    Project project_;
    std::filesystem::path baseDir_;
    double rate_;
    std::int64_t lengthFrames_ = 0;
    std::vector<std::unique_ptr<LiveTrack>> tracks_;
    float masterGain_ = 1.0f;
};

} // namespace rmx
