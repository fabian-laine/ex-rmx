// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rmx/Renderer.h"

#include <memory>
#include <string>

namespace rmx {

/// Real-time playback of a prepared Renderer on the default audio output
/// (PipeWire/JACK or ALSA on Linux, CoreAudio on macOS, WASAPI on Windows).
class Player {
public:
    /// False when this build has no audio backend.
    static bool isAvailable();

    Player();
    ~Player();

    /// Opens the default output. Returns its sample rate; prepare the
    /// Renderer at this rate before calling start().
    double open();
    [[nodiscard]] std::string deviceName() const;

    void start(Renderer& renderer, double fromSeconds = 0.0);
    void stop();
    [[nodiscard]] bool isPlaying() const;
    [[nodiscard]] double positionSeconds() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rmx
