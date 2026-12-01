// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Audio.h"

#include <filesystem>
#include <string>
#include <vector>

namespace rmx {

/// A region of an audio file placed on a track. See docs/project-format.md.
struct Clip {
    std::filesystem::path file;  ///< Relative to the project file, or absolute.
    double position = 0.0;       ///< Start on the timeline, in project beats.
    double sourceStart = 0.0;    ///< Start inside the file, in seconds.
    double length = 0.0;         ///< Length in beats (source beats = project beats once warped).
    double sourceBpm = 0.0;      ///< Tempo of the file. 0 = do not warp (length read at project tempo).
    double transpose = 0.0;      ///< Semitones.
    double gainDb = 0.0;
    double fadeInMs = 5.0;
    double fadeOutMs = 5.0;
};

struct Track {
    std::string name;
    std::string color = "#9AA1AE";
    double gainDb = 0.0;
    double pan = 0.0; ///< -1 (left) .. +1 (right), equal-power.
    bool mute = false;
    bool solo = false;
    std::vector<Clip> clips;
};

struct Project {
    static constexpr int kFormatVersion = 1;

    std::string name = "Untitled remix";
    double sampleRate = 48000.0;
    double bpm = 128.0;
    double masterGainDb = 0.0;
    std::vector<Track> tracks;

    [[nodiscard]] double secondsPerBeat() const { return 60.0 / bpm; }
    /// End of the last clip, in beats.
    [[nodiscard]] double lengthBeats() const;
};

Project loadProject(const std::filesystem::path& file);
void saveProject(const Project& project, const std::filesystem::path& file);

} // namespace rmx
