// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Player.h"

#include <atomic>
#include <cmath>
#include <vector>

#if RMX_HAVE_AUDIO_DEVICES
#include <juce_audio_devices/juce_audio_devices.h>
#endif

namespace rmx {

#if RMX_HAVE_AUDIO_DEVICES

struct Player::Impl final : juce::AudioIODeviceCallback {
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioDeviceManager devices;
    std::atomic<Renderer*> renderer { nullptr };
    std::atomic<std::int64_t> position { 0 };
    std::atomic<bool> playing { false };
    std::vector<float> scratch;
    double sampleRate = 0.0;

    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* outputs, int numOutputs, int numFrames,
                                          const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOutputs; ++c)
            if (outputs[c] != nullptr)
                std::fill(outputs[c], outputs[c] + numFrames, 0.0f);

        auto* r = renderer.load();
        if (!playing.load() || r == nullptr || numOutputs < 1 || numFrames > int(scratch.size()))
            return;

        const auto pos = position.load();
        float* left = outputs[0];
        float* right = numOutputs > 1 && outputs[1] != nullptr ? outputs[1] : scratch.data();
        r->mix(left, right, pos, numFrames);
        if (numOutputs == 1)
            for (int i = 0; i < numFrames; ++i)
                left[i] = 0.5f * (left[i] + scratch[std::size_t(i)]);

        const auto next = pos + numFrames;
        position.store(next);
        if (next >= r->lengthFrames())
            playing.store(false);
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        sampleRate = device->getCurrentSampleRate();
        scratch.assign(std::size_t(std::max(device->getCurrentBufferSizeSamples(), 8192)), 0.0f);
    }

    void audioDeviceStopped() override {}
};

bool Player::isAvailable() { return true; }

Player::Player() : impl_(std::make_unique<Impl>()) {}

Player::~Player()
{
    stop();
    impl_->devices.removeAudioCallback(impl_.get());
    impl_->devices.closeAudioDevice();
}

double Player::open()
{
    const auto error = impl_->devices.initialiseWithDefaultDevices(0, 2);
    if (error.isNotEmpty())
        throw Error("Audio output: " + error.toStdString());
    auto* device = impl_->devices.getCurrentAudioDevice();
    if (device == nullptr)
        throw Error("Audio output: no device available");
    impl_->devices.addAudioCallback(impl_.get());
    return device->getCurrentSampleRate();
}

std::string Player::deviceName() const
{
    auto* device = impl_->devices.getCurrentAudioDevice();
    return device != nullptr ? (device->getTypeName() + " / " + device->getName()).toStdString() : std::string {};
}

void Player::start(Renderer& renderer, double fromSeconds)
{
    impl_->playing = false;
    impl_->renderer = &renderer;
    impl_->position = std::int64_t(std::llround(std::max(0.0, fromSeconds) * renderer.sampleRate()));
    impl_->playing = true;
}

void Player::stop() { impl_->playing = false; }

bool Player::isPlaying() const { return impl_->playing.load(); }

double Player::positionSeconds() const
{
    auto* r = impl_->renderer.load();
    return r != nullptr ? double(impl_->position.load()) / r->sampleRate() : 0.0;
}

#else // no audio backend in this build

struct Player::Impl {};
bool Player::isAvailable() { return false; }
Player::Player() = default;
Player::~Player() = default;
double Player::open() { throw Error("This build has no real-time audio backend"); }
std::string Player::deviceName() const { return {}; }
void Player::start(Renderer&, double) { throw Error("This build has no real-time audio backend"); }
void Player::stop() {}
bool Player::isPlaying() const { return false; }
double Player::positionSeconds() const { return 0.0; }

#endif

} // namespace rmx
