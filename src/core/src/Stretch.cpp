// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Stretch.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <algorithm>
#include <cmath>

namespace rmx {

namespace {

/// Fallback for buffers too short for the phase vocoder: plain linear interpolation.
AudioData linearStretch(const AudioData& in, std::size_t outFrames)
{
    AudioData out(in.numChannels(), outFrames, in.sampleRate);
    const auto inFrames = in.numFrames();
    if (inFrames == 0)
        return out;
    const double step = outFrames > 1 ? double(inFrames - 1) / double(outFrames - 1) : 0.0;
    for (int c = 0; c < in.numChannels(); ++c) {
        const auto& src = in.channels[std::size_t(c)];
        auto& dst = out.channels[std::size_t(c)];
        for (std::size_t n = 0; n < outFrames; ++n) {
            const double t = double(n) * step;
            const auto i = std::min(std::size_t(t), inFrames - 1);
            const auto j = std::min(i + 1, inFrames - 1);
            const float f = float(t - double(i));
            dst[n] = src[i] + (src[j] - src[i]) * f;
        }
    }
    return out;
}

} // namespace

AudioData stretch(const AudioData& in, const StretchSettings& settings)
{
    if (in.numChannels() == 0)
        return in;
    const auto outFrames = settings.outputFrames;
    if (outFrames == in.numFrames() && settings.semitones == 0.0)
        return in;

    AudioData out(in.numChannels(), outFrames, in.sampleRate);
    if (outFrames == 0)
        return out;

    signalsmith::stretch::SignalsmithStretch<float> stretcher(/*seed*/ 0x7e3a);
    stretcher.presetDefault(in.numChannels(), float(in.sampleRate));
    if (settings.semitones != 0.0)
        stretcher.setTransposeSemitones(float(settings.semitones));

    if (!stretcher.exact(in.channels, int(in.numFrames()), out.channels, int(outFrames)))
        return linearStretch(in, outFrames); // input shorter than the stretcher's window
    return out;
}

AudioData changeTempo(const AudioData& in, double sourceBpm, double targetBpm, double semitones)
{
    if (sourceBpm <= 0.0 || targetBpm <= 0.0)
        throw Error("changeTempo: BPM must be positive");
    const auto outFrames = std::size_t(std::llround(double(in.numFrames()) * sourceBpm / targetBpm));
    return stretch(in, { outFrames, semitones });
}

} // namespace rmx
