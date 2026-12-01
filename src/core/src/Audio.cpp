// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Audio.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rmx {

std::vector<float> AudioData::mono() const
{
    std::vector<float> out(numFrames(), 0.0f);
    if (channels.empty())
        return out;
    const float scale = 1.0f / float(channels.size());
    for (const auto& ch : channels)
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] += ch[i] * scale;
    return out;
}

AudioData AudioData::toStereo() const
{
    AudioData out;
    out.sampleRate = sampleRate;
    if (channels.empty()) {
        out.channels.assign(2, {});
    } else if (channels.size() == 1) {
        out.channels = { channels[0], channels[0] };
    } else {
        out.channels = { channels[0], channels[1] };
    }
    return out;
}

namespace {

juce::File toJuceFile(const std::filesystem::path& p)
{
    return juce::File(juce::String(juce::CharPointer_UTF8(reinterpret_cast<const char*>(std::filesystem::absolute(p).u8string().c_str()))));
}

/// Windowed-sinc kernel, tabulated. 32 zero crossings each side, Blackman-Harris window.
class SincTable {
public:
    static constexpr int kZeroCrossings = 32;
    static constexpr int kResolution = 512; // table points per zero crossing

    explicit SincTable(double cutoff) : cutoff_(cutoff)
    {
        const int n = kZeroCrossings * kResolution + 2;
        table_.resize(std::size_t(n));
        for (int i = 0; i < n; ++i) {
            const double x = double(i) / kResolution; // distance in (scaled) samples
            const double sinc = x == 0.0 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
            const double w = x >= kZeroCrossings ? 0.0 : window(0.5 + 0.5 * x / kZeroCrossings);
            table_[std::size_t(i)] = float(sinc * w * cutoff);
        }
    }

    float operator()(double distance) const noexcept
    {
        const double x = std::abs(distance) * cutoff_ * kResolution;
        const auto i = std::size_t(x);
        if (i + 1 >= table_.size())
            return 0.0f;
        const float frac = float(x - double(i));
        return table_[i] + (table_[i + 1] - table_[i]) * frac;
    }

    [[nodiscard]] double support() const noexcept { return kZeroCrossings / cutoff_; }

private:
    static double window(double t) // Blackman-Harris on t in [0, 1]
    {
        constexpr double a0 = 0.35875, a1 = 0.48829, a2 = 0.14128, a3 = 0.01168;
        const double w = 2.0 * std::numbers::pi * t;
        return a0 - a1 * std::cos(w) + a2 * std::cos(2 * w) - a3 * std::cos(3 * w);
    }

    double cutoff_;
    std::vector<float> table_;
};

} // namespace

AudioData resample(const AudioData& in, double targetSampleRate)
{
    if (targetSampleRate <= 0.0)
        throw Error("resample: invalid target sample rate");
    if (in.empty() || std::abs(in.sampleRate - targetSampleRate) < 1e-9) {
        AudioData copy = in;
        copy.sampleRate = targetSampleRate;
        return copy;
    }

    const double step = in.sampleRate / targetSampleRate; // input samples per output sample
    const double cutoff = std::min(1.0, 1.0 / step) * 0.97; // a little headroom below Nyquist
    const SincTable kernel(cutoff);
    const auto support = int(std::ceil(kernel.support()));

    const auto inFrames = std::int64_t(in.numFrames());
    const auto outFrames = std::size_t(std::llround(double(inFrames) / step));
    AudioData out(in.numChannels(), outFrames, targetSampleRate);

    for (int c = 0; c < in.numChannels(); ++c) {
        const float* src = in.channels[std::size_t(c)].data();
        float* dst = out.channels[std::size_t(c)].data();
        for (std::size_t n = 0; n < outFrames; ++n) {
            const double t = double(n) * step;
            const auto centre = std::int64_t(std::floor(t));
            const auto lo = std::max<std::int64_t>(0, centre - support + 1);
            const auto hi = std::min<std::int64_t>(inFrames - 1, centre + support);
            double acc = 0.0;
            for (auto k = lo; k <= hi; ++k)
                acc += double(src[k]) * double(kernel(t - double(k)));
            dst[n] = float(acc);
        }
    }
    return out;
}

AudioData loadAudio(const std::filesystem::path& file, double targetSampleRate)
{
    if (!std::filesystem::exists(file))
        throw Error("File not found: " + file.string());

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(toJuceFile(file)));
    if (reader == nullptr)
        throw Error("Unsupported or unreadable audio file: " + file.string());
    if (reader->numChannels == 0 || reader->sampleRate <= 0)
        throw Error("Audio file has no channels: " + file.string());

    const auto numChannels = int(reader->numChannels);
    const auto total = reader->lengthInSamples;
    AudioData audio(numChannels, std::size_t(std::max<juce::int64>(0, total)), reader->sampleRate);

    constexpr int chunk = 1 << 16;
    std::vector<float*> ptrs(static_cast<std::size_t>(numChannels));
    for (juce::int64 pos = 0; pos < total; pos += chunk) {
        const int n = int(std::min<juce::int64>(chunk, total - pos));
        for (int c = 0; c < numChannels; ++c)
            ptrs[std::size_t(c)] = audio.channels[std::size_t(c)].data() + pos;
        if (!reader->read(ptrs.data(), numChannels, pos, n))
            throw Error("Read error in " + file.string());
    }

    if (targetSampleRate > 0.0)
        return resample(audio, targetSampleRate);
    return audio;
}

namespace {

void writeWithFormat(juce::AudioFormat& format, const std::filesystem::path& file, const AudioData& audio,
                     int bits, bool floatingPoint)
{
    if (audio.numChannels() == 0)
        throw Error("Nothing to write: no channels");
    if (file.has_parent_path())
        std::filesystem::create_directories(file.parent_path());

    auto target = toJuceFile(file);
    target.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(target);
    if (!static_cast<juce::FileOutputStream*>(stream.get())->openedOk())
        throw Error("Cannot write " + file.string());

    const auto options = juce::AudioFormatWriterOptions{}
                             .withSampleRate(audio.sampleRate)
                             .withNumChannels(audio.numChannels())
                             .withBitsPerSample(bits)
                             .withSampleFormat(floatingPoint ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                             : juce::AudioFormatWriterOptions::SampleFormat::integral);
    auto writer = format.createWriterFor(stream, options);
    if (writer == nullptr)
        throw Error("Unsupported output settings for " + file.string());

    std::vector<const float*> ptrs(static_cast<std::size_t>(audio.numChannels()));
    constexpr std::size_t chunk = 1 << 16;
    for (std::size_t pos = 0; pos < audio.numFrames(); pos += chunk) {
        const auto n = std::min(chunk, audio.numFrames() - pos);
        for (int c = 0; c < audio.numChannels(); ++c)
            ptrs[std::size_t(c)] = audio.channels[std::size_t(c)].data() + pos;
        if (!writer->writeFromFloatArrays(ptrs.data(), audio.numChannels(), int(n)))
            throw Error("Write error in " + file.string());
    }
}

} // namespace

void writeWav(const std::filesystem::path& file, const AudioData& audio, SampleFormat format)
{
    juce::WavAudioFormat wav;
    switch (format) {
    case SampleFormat::Int16: writeWithFormat(wav, file, audio, 16, false); break;
    case SampleFormat::Int24: writeWithFormat(wav, file, audio, 24, false); break;
    case SampleFormat::Float32: writeWithFormat(wav, file, audio, 32, true); break;
    }
}

void writeFlac(const std::filesystem::path& file, const AudioData& audio, int bitsPerSample)
{
    if (bitsPerSample != 16 && bitsPerSample != 24)
        throw Error("FLAC supports 16 or 24 bit");
    juce::FlacAudioFormat flac;
    writeWithFormat(flac, file, audio, bitsPerSample, false);
}

double samplePeakDb(const AudioData& audio)
{
    float peak = 0.0f;
    for (const auto& ch : audio.channels)
        for (float s : ch)
            peak = std::max(peak, std::abs(s));
    return peak > 0.0f ? 20.0 * std::log10(double(peak)) : -144.0;
}

void applyGain(AudioData& audio, float gain)
{
    for (auto& ch : audio.channels)
        for (float& s : ch)
            s *= gain;
}

} // namespace rmx
