// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Analysis.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>

namespace rmx {

namespace {

int nextPow2(double x)
{
    int order = 0;
    while ((1 << order) < x)
        ++order;
    return order;
}

/// Magnitude spectrogram frames (Hann window), computed on the fly.
template <typename FrameFn>
void forEachSpectrum(const std::vector<float>& mono, int fftOrder, int hop, FrameFn&& onFrame)
{
    const int n = 1 << fftOrder;
    juce::dsp::FFT fft(fftOrder);
    std::vector<float> window(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        window[std::size_t(i)] = 0.5f - 0.5f * std::cos(2.0f * std::numbers::pi_v<float> * float(i) / float(n));

    std::vector<float> buf(static_cast<std::size_t>(2 * n));
    const auto total = std::int64_t(mono.size());
    for (std::int64_t start = 0, frame = 0; start < total; start += hop, ++frame) {
        std::fill(buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < n && start + i < total; ++i)
            buf[std::size_t(i)] = mono[std::size_t(start + i)] * window[std::size_t(i)];
        fft.performFrequencyOnlyForwardTransform(buf.data(), true);
        onFrame(frame, buf.data(), n / 2 + 1);
    }
}

float sampleAt(const std::vector<float>& v, double pos)
{
    if (pos < 0.0)
        return 0.0f;
    const auto i = std::size_t(pos);
    if (i + 1 >= v.size())
        return i < v.size() ? v[i] : 0.0f;
    const float f = float(pos - double(i));
    return v[i] + (v[i + 1] - v[i]) * f;
}

} // namespace

// ---------------------------------------------------------------------------
// Tempo
// ---------------------------------------------------------------------------

TempoEstimate estimateTempo(const AudioData& audio)
{
    TempoEstimate result;
    if (audio.empty() || audio.durationSeconds() < 4.0)
        return result;

    const auto mono = audio.mono();
    const double sr = audio.sampleRate;
    const int hop = std::max(1, int(std::lround(sr / 200.0))); // ~5 ms
    const double fps = sr / hop;
    const int fftOrder = nextPow2(sr * 0.040);                 // 43-46 ms window
    const int fftSize = 1 << fftOrder;

    // 1. Onset strength: half-wave rectified log-spectral flux.
    //    `lowOnset` keeps only the kick/bass region, used to put the grid on
    //    the kick rather than on off-beat hats.
    std::vector<float> onset, lowOnset;
    onset.reserve(mono.size() / std::size_t(hop) + 1);
    lowOnset.reserve(onset.capacity());
    std::vector<float> prev;
    const int lowBins = std::max(2, int(std::lround(180.0 * fftSize / sr)));
    forEachSpectrum(mono, fftOrder, hop, [&](std::int64_t, const float* mag, int bins) {
        if (prev.empty())
            prev.assign(std::size_t(bins), 0.0f);
        float flux = 0.0f, lowFlux = 0.0f;
        for (int b = 1; b < bins; ++b) {
            const float v = std::log1p(1000.0f * mag[b]);
            const float d = std::max(0.0f, v - prev[std::size_t(b)]);
            flux += d;
            if (b < lowBins)
                lowFlux += d;
            prev[std::size_t(b)] = v;
        }
        onset.push_back(flux);
        lowOnset.push_back(lowFlux);
    });

    // Remove the slowly varying part (0.5 s moving average), rectify, normalise.
    auto detrend = [fps](std::vector<float>& onset) {
        const int w = int(fps * 0.25);
        std::vector<double> prefix(onset.size() + 1, 0.0);
        for (std::size_t i = 0; i < onset.size(); ++i)
            prefix[i + 1] = prefix[i] + onset[i];
        std::vector<float> detrended(onset.size());
        for (std::size_t i = 0; i < onset.size(); ++i) {
            const auto lo = i > std::size_t(w) ? i - std::size_t(w) : 0;
            const auto hi = std::min(onset.size(), i + std::size_t(w) + 1);
            const double mean = (prefix[hi] - prefix[lo]) / double(hi - lo);
            detrended[i] = std::max(0.0f, float(onset[i] - mean));
        }
        onset.swap(detrended);
        // Normalise by the 99th percentile of the non-zero values, so that a
        // single huge attack (e.g. the very first frame) does not flatten the rest.
        std::vector<float> nonZero;
        for (float v : onset)
            if (v > 0.0f)
                nonZero.push_back(v);
        if (nonZero.empty())
            return false;
        const auto k = std::min(nonZero.size() - 1, std::size_t(double(nonZero.size()) * 0.99));
        std::nth_element(nonZero.begin(), nonZero.begin() + std::ptrdiff_t(k), nonZero.end());
        const double scale = nonZero[k];
        if (scale <= 0.0)
            return false;
        for (auto& v : onset)
            v = std::min(1.0f, float(v / scale));
        return true;
    };
    if (!detrend(onset))
        return result;
    const bool haveLow = detrend(lowOnset);

    // 2. Coarse tempo: autocorrelation with a comb over 1, 2 and 4 periods,
    //    weighted towards typical electronic music tempi.
    const double minBpm = 60.0, maxBpm = 200.0;
    const int minLag = int(std::floor(60.0 * fps / maxBpm));
    const int maxLag = int(std::ceil(60.0 * fps / minBpm));
    std::vector<double> ac(std::size_t(4 * maxLag + 2), 0.0);
    for (std::size_t lag = std::size_t(minLag); lag < ac.size(); ++lag) {
        double acc = 0.0;
        for (std::size_t i = 0; i + lag < onset.size(); ++i)
            acc += double(onset[i]) * double(onset[i + lag]);
        ac[lag] = acc / double(onset.size() - std::min(onset.size() - 1, lag));
    }
    auto combScoreAt = [&](double lag) {
        auto at = [&](double l) {
            const auto i = std::size_t(l);
            if (i + 1 >= ac.size())
                return 0.0;
            const double f = l - double(i);
            return ac[i] * (1.0 - f) + ac[i + 1] * f;
        };
        return at(lag) + 0.5 * at(2 * lag) + 0.25 * at(4 * lag);
    };
    double bestScore = -1.0, bestLag = 0.0;
    for (int lag = minLag; lag <= maxLag; ++lag) {
        const double bpm = 60.0 * fps / lag;
        const double prior = std::exp(-0.5 * std::pow(std::log2(bpm / 125.0) / 0.8, 2.0));
        const double s = combScoreAt(lag) * prior;
        if (s > bestScore) {
            bestScore = s;
            bestLag = lag;
        }
    }
    double coarseBpm = 60.0 * fps / bestLag;
    while (coarseBpm < 88.0)
        coarseBpm *= 2.0;
    while (coarseBpm >= 176.0)
        coarseBpm /= 2.0;

    // 3. Fine tempo and phase: beat-synchronous comb over the whole track.
    auto beatScore = [&](double bpm, double& bestPhase, const std::vector<float>& env) {
        const double period = 60.0 * fps / bpm;
        double best = -1.0;
        for (double phase = 0.0; phase < period; phase += 0.5) {
            double acc = 0.0;
            int count = 0;
            for (double pos = phase; pos < double(env.size()); pos += period, ++count)
                acc += sampleAt(env, pos);
            const double s = count > 0 ? acc / count : 0.0;
            if (s > best) {
                best = s;
                bestPhase = phase;
            }
        }
        return best;
    };

    double fineBpm = coarseBpm, finePhase = 0.0, fineScore = -1.0;
    for (double bpm = coarseBpm - 2.0; bpm <= coarseBpm + 2.0; bpm += 0.01) {
        double phase = 0.0;
        const double s = beatScore(bpm, phase, onset);
        if (s > fineScore) {
            fineScore = s;
            fineBpm = bpm;
            finePhase = phase;
        }
    }
    // Most electronic music sits on an integer tempo: prefer it when it scores as well.
    {
        const double rounded = std::round(fineBpm);
        double phase = 0.0;
        const double s = beatScore(rounded, phase, onset);
        if (std::abs(rounded - fineBpm) < 0.1 && s >= 0.985 * fineScore) {
            fineBpm = rounded;
            finePhase = phase;
            fineScore = s;
        }
    }

    // In 4/4 electronic music the kick sits on the beat: when there is a low
    // band pulse, take the grid phase from it.
    if (haveLow) {
        double lowPhase = 0.0;
        const double lowScore = beatScore(fineBpm, lowPhase, lowOnset);
        const double lowMean = std::accumulate(lowOnset.begin(), lowOnset.end(), 0.0) / double(lowOnset.size());
        if (lowScore > 2.0 * lowMean)
            finePhase = lowPhase;
    }

    const double meanOnset = std::accumulate(onset.begin(), onset.end(), 0.0) / double(onset.size());
    result.bpm = fineBpm;
    // Flux frame k compares the window starting at k*hop with the previous one.
    // Because of the log compression, an attack already produces most of its
    // flux when it enters the tail of the window: measured detection point is
    // ~0.9 window after the frame start (calibrated on synthetic kicks).
    result.firstBeatSeconds = std::max(0.0, (finePhase * hop + fftSize * 0.9) / sr);
    const double period = 60.0 / fineBpm;
    result.firstBeatSeconds = std::fmod(result.firstBeatSeconds, period);
    result.confidence = std::clamp((fineScore - meanOnset) / (fineScore + 1e-9), 0.0, 1.0);
    return result;
}

// ---------------------------------------------------------------------------
// Key
// ---------------------------------------------------------------------------

namespace {
constexpr std::array<const char*, 12> kNoteNames = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
}

std::string KeyEstimate::name() const
{
    return std::string(kNoteNames[std::size_t(tonic % 12)]) + (minor ? " minor" : " major");
}

std::string KeyEstimate::shortName() const
{
    return std::string(kNoteNames[std::size_t(tonic % 12)]) + (minor ? "m" : "");
}

std::string KeyEstimate::camelot() const
{
    // Camelot wheel: A minor = 8A, C major = 8B, one step per fifth.
    const int t = ((tonic % 12) + 12) % 12;
    const int fifths = minor ? ((7 * (t - 9)) % 12 + 12) % 12 : ((7 * t) % 12 + 12) % 12;
    const int number = (7 + fifths) % 12 + 1;
    return std::to_string(number) + (minor ? "A" : "B");
}

KeyEstimate estimateKey(const AudioData& audio)
{
    KeyEstimate result;
    if (audio.empty())
        return result;

    const auto mono = audio.mono();
    const double sr = audio.sampleRate;
    const int fftOrder = nextPow2(sr * 0.18); // ~5 Hz resolution
    const int fftSize = 1 << fftOrder;

    std::array<double, 12> chroma {};
    forEachSpectrum(mono, fftOrder, fftSize / 2, [&](std::int64_t, const float* mag, int bins) {
        std::array<double, 12> frame {};
        for (int b = 1; b < bins; ++b) {
            const double f = b * sr / fftSize;
            if (f < 55.0 || f > 2000.0)
                continue;
            const double midi = 69.0 + 12.0 * std::log2(f / 440.0);
            const int pc = ((int(std::lround(midi)) % 12) + 12) % 12;
            // Upper partials (3rd harmonic = a fifth above) pull the estimate towards
            // the dominant: favour the low register, where fundamentals live.
            const double weight = f < 300.0 ? 1.0 : 300.0 / f;
            frame[std::size_t(pc)] += weight * std::log1p(100.0 * mag[b]);
        }
        const double sum = std::accumulate(frame.begin(), frame.end(), 0.0);
        if (sum > 0.0)
            for (int i = 0; i < 12; ++i)
                chroma[std::size_t(i)] += frame[std::size_t(i)] / sum;
    });

    static constexpr std::array<double, 12> major = { 5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0 };
    static constexpr std::array<double, 12> minor = { 5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0 };

    auto pearson = [&](const std::array<double, 12>& profile, int tonic) {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) {
            mx += chroma[std::size_t((i + tonic) % 12)];
            my += profile[std::size_t(i)];
        }
        mx /= 12;
        my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i) {
            const double x = chroma[std::size_t((i + tonic) % 12)] - mx;
            const double y = profile[std::size_t(i)] - my;
            sxy += x * y;
            sxx += x * x;
            syy += y * y;
        }
        return sxx > 0 && syy > 0 ? sxy / std::sqrt(sxx * syy) : 0.0;
    };

    double best = -2.0, second = -2.0;
    for (int tonic = 0; tonic < 12; ++tonic) {
        for (bool isMinor : { false, true }) {
            const double r = pearson(isMinor ? minor : major, tonic);
            if (r > best) {
                second = best;
                best = r;
                result.tonic = tonic;
                result.minor = isMinor;
            } else if (r > second) {
                second = r;
            }
        }
    }
    result.confidence = std::clamp((best - second) / std::max(1e-9, std::abs(best)) * 4.0, 0.0, 1.0);
    return result;
}

// ---------------------------------------------------------------------------
// Loudness (ITU-R BS.1770-4)
// ---------------------------------------------------------------------------

namespace {

struct Biquad {
    double b0, b1, b2, a1, a2;
    double z1 = 0, z2 = 0;
    double process(double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// K-weighting coefficients for any sample rate (same derivation as libebur128).
std::array<Biquad, 2> kWeighting(double fs)
{
    std::array<Biquad, 2> f {};
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(std::numbers::pi * f0 / fs);
        const double Vh = std::pow(10.0, G / 20.0);
        const double Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        f[0] = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan(std::numbers::pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        f[1] = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }
    return f;
}

double truePeak(const AudioData& audio)
{
    // 4x oversampling with a 48-tap (12 per phase) windowed-sinc interpolator.
    constexpr int kTaps = 12, kPhases = 4;
    std::array<std::array<double, kTaps>, kPhases> h {};
    for (int p = 0; p < kPhases; ++p) {
        for (int k = 0; k < kTaps; ++k) {
            const double x = double(k - kTaps / 2 + 1) - double(p) / kPhases; // distance to output point
            const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
            const double w = 0.5 + 0.5 * std::cos(std::numbers::pi * x / (kTaps / 2.0));
            h[std::size_t(p)][std::size_t(k)] = sinc * w;
        }
    }
    double peak = 0.0;
    for (const auto& ch : audio.channels) {
        const auto n = std::int64_t(ch.size());
        for (std::int64_t i = 0; i < n; ++i) {
            peak = std::max(peak, double(std::abs(ch[std::size_t(i)])));
            for (int p = 1; p < kPhases; ++p) {
                double acc = 0.0;
                for (int k = 0; k < kTaps; ++k) {
                    const auto idx = i + k - kTaps / 2 + 1;
                    if (idx >= 0 && idx < n)
                        acc += ch[std::size_t(idx)] * h[std::size_t(p)][std::size_t(k)];
                }
                peak = std::max(peak, std::abs(acc));
            }
        }
    }
    return peak;
}

} // namespace

LoudnessResult measureLoudness(const AudioData& audio)
{
    LoudnessResult r;
    if (audio.empty())
        return r;

    r.samplePeakDb = samplePeakDb(audio);
    const double tp = truePeak(audio);
    r.truePeakDb = tp > 0 ? 20.0 * std::log10(tp) : -144.0;

    const double fs = audio.sampleRate;
    const auto frames = audio.numFrames();
    const auto step = std::size_t(std::lround(fs * 0.1)); // 100 ms
    const std::size_t numSteps = frames / step;
    if (numSteps < 4)
        return r; // shorter than one 400 ms gating block

    // Mean square of the K-weighted signal per 100 ms step, summed over channels
    // (channel weights are 1.0 for L/R/C; surround channels are not handled).
    std::vector<double> stepPower(numSteps, 0.0);
    for (const auto& ch : audio.channels) {
        auto filters = kWeighting(fs);
        for (std::size_t s = 0; s < numSteps; ++s) {
            double acc = 0.0;
            for (std::size_t i = s * step; i < (s + 1) * step; ++i) {
                const double y = filters[1].process(filters[0].process(ch[i]));
                acc += y * y;
            }
            stepPower[s] += acc / double(step);
        }
    }

    // 400 ms blocks with 75 % overlap.
    std::vector<double> blocks;
    for (std::size_t s = 0; s + 4 <= numSteps; ++s)
        blocks.push_back((stepPower[s] + stepPower[s + 1] + stepPower[s + 2] + stepPower[s + 3]) / 4.0);

    auto loudness = [](double power) { return power > 0 ? -0.691 + 10.0 * std::log10(power) : -144.0; };
    auto gatedMean = [&](double thresholdLufs) {
        double acc = 0.0;
        std::size_t n = 0;
        for (double b : blocks)
            if (loudness(b) > thresholdLufs) {
                acc += b;
                ++n;
            }
        return n > 0 ? acc / double(n) : 0.0;
    };

    const double absGated = gatedMean(-70.0);
    if (absGated <= 0.0)
        return r;
    const double relativeGate = loudness(absGated) - 10.0;
    r.integratedLufs = loudness(gatedMean(std::max(-70.0, relativeGate)));
    return r;
}

} // namespace rmx
