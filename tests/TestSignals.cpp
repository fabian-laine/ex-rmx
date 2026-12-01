// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include <cmath>
#include <numbers>
#include <random>

namespace rmx::test {

AudioData technoLoop(double bpm, double seconds, double sr, double firstBeat)
{
    AudioData out(2, std::size_t(seconds * sr), sr);
    const double beat = 60.0 / bpm;
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    auto& l = out.channels[0];
    auto& r = out.channels[1];
    for (double t0 = firstBeat; t0 < seconds; t0 += beat) {
        // Kick: pitch-swept sine, 150 ms.
        const auto start = std::size_t(t0 * sr);
        double phase = 0.0;
        for (std::size_t i = 0; i < std::size_t(0.15 * sr) && start + i < l.size(); ++i) {
            const double t = double(i) / sr;
            const double f = 50.0 + 120.0 * std::exp(-t * 40.0);
            phase += 2.0 * std::numbers::pi * f / sr;
            const float s = float(0.8 * std::sin(phase) * std::exp(-t * 18.0));
            l[start + i] += s;
            r[start + i] += s;
        }
        // Open hat on the off-beat: filtered noise burst, 60 ms.
        const auto hat = std::size_t((t0 + beat * 0.5) * sr);
        float prev = 0.0f;
        for (std::size_t i = 0; i < std::size_t(0.06 * sr) && hat + i < l.size(); ++i) {
            const float n = noise(rng);
            const float hp = n - prev; // crude high-pass
            prev = n;
            const float s = 0.15f * hp * float(std::exp(-double(i) / sr * 50.0));
            l[hat + i] += s;
            r[hat + i] += s;
        }
    }
    return out;
}

AudioData sine(double frequency, double amplitude, double seconds, double sr, int channels)
{
    AudioData out(channels, std::size_t(seconds * sr), sr);
    for (auto& ch : out.channels)
        for (std::size_t i = 0; i < ch.size(); ++i)
            ch[i] = float(amplitude * std::sin(2.0 * std::numbers::pi * frequency * double(i) / sr));
    return out;
}

AudioData chords(const std::vector<std::vector<int>>& progression, double seconds, double sr)
{
    AudioData out(2, std::size_t(seconds * sr), sr);
    const double barSeconds = 2.0;
    const auto barFrames = std::size_t(barSeconds * sr);
    for (std::size_t i = 0; i < out.numFrames(); ++i) {
        const auto& chord = progression[(i / barFrames) % progression.size()];
        const double t = double(i % barFrames) / sr;
        const double env = std::min(1.0, t * 50.0) * std::min(1.0, (barSeconds - t) * 50.0);
        double s = 0.0;
        for (int note : chord) {
            const double f = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            // Saw-ish: three harmonics.
            for (int h = 1; h <= 3; ++h)
                s += std::sin(2.0 * std::numbers::pi * f * h * double(i) / sr) / h;
        }
        out.channels[0][i] = out.channels[1][i] = float(0.1 * env * s);
    }
    return out;
}

double zeroCrossingFrequency(const AudioData& audio)
{
    const auto& ch = audio.channels[0];
    const std::size_t from = ch.size() / 4, to = ch.size() * 3 / 4;
    std::size_t first = 0, last = 0, count = 0;
    for (std::size_t i = from + 1; i < to; ++i) {
        if (ch[i - 1] < 0.0f && ch[i] >= 0.0f) {
            if (count == 0)
                first = i;
            last = i;
            ++count;
        }
    }
    if (count < 2)
        return 0.0;
    return double(count - 1) * audio.sampleRate / double(last - first);
}

double rms(const std::vector<float>& v, std::size_t from, std::size_t to)
{
    if (to == 0 || to > v.size())
        to = v.size();
    double acc = 0.0;
    for (std::size_t i = from; i < to; ++i)
        acc += double(v[i]) * v[i];
    return to > from ? std::sqrt(acc / double(to - from)) : 0.0;
}

std::filesystem::path tempDir(const char* name)
{
    auto dir = std::filesystem::temp_directory_path() / "rmx-tests" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

} // namespace rmx::test
