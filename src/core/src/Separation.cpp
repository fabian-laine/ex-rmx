// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Stem separation backend built on demucs.cpp (MIT, Sevag H.).
// This file must be compiled with the same SIMD flags as the demucs library
// because Eigen object layouts depend on them.

#include "rmx/Separation.h"

#include <model.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

namespace rmx {

namespace {

constexpr double kModelRate = 44100.0;
constexpr const char* kDefaultModelName = "ggml-model-htdemucs-4s-f16.bin";

/// demucs.cpp logs to std::cout; keep the user's terminal clean.
class CoutSilencer {
public:
    CoutSilencer() : old_(std::cout.rdbuf(sink_.rdbuf())) {}
    ~CoutSilencer() { std::cout.rdbuf(old_); }
    CoutSilencer(const CoutSilencer&) = delete;
    CoutSilencer& operator=(const CoutSilencer&) = delete;

private:
    std::ostringstream sink_;
    std::streambuf* old_;
};

struct Cancelled {};

} // namespace

std::filesystem::path defaultSeparationModel()
{
    if (const char* dir = std::getenv("RMX_MODEL_DIR"); dir != nullptr && *dir != '\0')
        return std::filesystem::path(dir) / kDefaultModelName;
#if defined(_WIN32)
    const char* base = std::getenv("APPDATA");
    std::filesystem::path root = base != nullptr ? base : ".";
    return root / "ex-rmx" / "models" / kDefaultModelName;
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home != nullptr ? home : ".") / "Library/Application Support/ex-rmx/models" / kDefaultModelName;
#else
    std::filesystem::path root;
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg != nullptr && *xdg != '\0')
        root = xdg;
    else
        root = std::filesystem::path(std::getenv("HOME") != nullptr ? std::getenv("HOME") : ".") / ".local/share";
    return root / "ex-rmx" / "models" / kDefaultModelName;
#endif
}

std::vector<Stem> separateStems(const AudioData& mix, const std::filesystem::path& modelFile,
                                const ProgressFn& progress, int maxThreads)
{
    if (!std::filesystem::exists(modelFile))
        throw Error("Separation model not found: " + modelFile.string() +
                    "\nex-rmx does not ship this model (its weights have no clear license). "
                    "See docs/separation.md.");
    if (mix.empty())
        throw Error("Nothing to separate: empty audio");

    const AudioData input = resample(mix.toStereo(), kModelRate);
    const auto total = std::int64_t(input.numFrames());

    auto model = std::make_unique<demucscpp::demucs_model>();
    {
        CoutSilencer quiet;
        if (!demucscpp::load_demucs_model(modelFile.string(), model.get()))
            throw Error("Cannot load separation model " + modelFile.string());
    }
    std::vector<std::string> names = { "drums", "bass", "other", "vocals" };
    if (!model->is_4sources)
        names = { "drums", "bass", "other", "vocals", "guitar", "piano" };
    const auto numSources = int(names.size());

    // Split the song in chunks processed in parallel (each needs ~2 GB of RAM),
    // overlapping by 2 s on each side and cross-faded back together.
    const auto overlap = std::int64_t(2.0 * kModelRate);
    const int hw = int(std::max(1u, std::thread::hardware_concurrency()));
    int threads = maxThreads > 0 ? maxThreads : std::clamp(hw / 2, 1, 4);
    threads = int(std::clamp<std::int64_t>(total / std::int64_t(30.0 * kModelRate), 1, threads));
    const std::int64_t chunk = (total + threads - 1) / threads;

    struct Job {
        std::int64_t from = 0, to = 0;       // extended range including overlap
        std::int64_t coreFrom = 0, coreTo = 0;
        Eigen::Tensor3dXf out;
        std::exception_ptr error;
    };
    std::vector<Job> jobs(static_cast<std::size_t>(threads));
    std::vector<std::atomic<float>> fractions(static_cast<std::size_t>(threads));
    std::atomic<bool> cancel { false };

    std::srand(1234); // demucs.cpp draws a random shift with rand(): keep runs reproducible

    std::vector<std::thread> pool;
    {
        CoutSilencer quiet;
        for (int t = 0; t < threads; ++t) {
            auto& job = jobs[std::size_t(t)];
            job.coreFrom = t * chunk;
            job.coreTo = std::min(total, job.coreFrom + chunk);
            job.from = std::max<std::int64_t>(0, job.coreFrom - overlap);
            job.to = std::min(total, job.coreTo + overlap);
            fractions[std::size_t(t)] = 0.0f;

            pool.emplace_back([&, t] {
                auto& j = jobs[std::size_t(t)];
                try {
                    Eigen::MatrixXf audio(2, j.to - j.from);
                    for (int c = 0; c < 2; ++c)
                        for (std::int64_t i = j.from; i < j.to; ++i)
                            audio(c, i - j.from) = input.channels[std::size_t(c)][std::size_t(i)];
                    demucscpp::ProgressCallback cb = [&, t](float f, const std::string&) {
                        fractions[std::size_t(t)] = f;
                        if (cancel.load())
                            throw Cancelled {};
                    };
                    j.out = demucscpp::demucs_inference(*model, audio, cb);
                    fractions[std::size_t(t)] = 1.0f;
                } catch (...) {
                    j.error = std::current_exception();
                }
            });
        }

        // Report progress from the calling thread.
        for (bool running = true; running;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            float sum = 0.0f;
            for (auto& f : fractions)
                sum += f.load();
            if (progress && !cancel.load() && !progress(std::min(0.999, double(sum) / threads)))
                cancel = true;
            running = false;
            for (auto& f : fractions)
                running = running || (f.load() < 1.0f);
            bool failed = false;
            for (auto& j : jobs)
                failed = failed || j.error != nullptr;
            if (failed)
                cancel = true;
            if (cancel.load())
                break;
        }
        for (auto& th : pool)
            th.join();
    }

    for (auto& j : jobs) {
        if (j.error == nullptr)
            continue;
        try {
            std::rethrow_exception(j.error);
        } catch (const Cancelled&) {
            throw Error("Cancelled");
        } catch (const std::exception& e) {
            throw Error(std::string("Separation failed: ") + e.what());
        }
    }
    if (cancel.load())
        throw Error("Cancelled");

    // Cross-fade the chunks: weight 1 in the core range, linear ramps in the overlaps.
    std::vector<Stem> stems(static_cast<std::size_t>(numSources));
    std::vector<float> weightSum(static_cast<std::size_t>(total), 0.0f);
    for (int s = 0; s < numSources; ++s) {
        stems[std::size_t(s)].name = names[std::size_t(s)];
        stems[std::size_t(s)].audio = AudioData(2, std::size_t(total), kModelRate);
    }
    for (const auto& j : jobs) {
        for (std::int64_t i = j.from; i < j.to; ++i) {
            float w = 1.0f;
            if (i < j.coreFrom)
                w = float(i - j.from + 1) / float(j.coreFrom - j.from + 1);
            else if (i >= j.coreTo)
                w = float(j.to - i) / float(j.to - j.coreTo + 1);
            weightSum[std::size_t(i)] += w;
            for (int s = 0; s < numSources; ++s)
                for (int c = 0; c < 2; ++c)
                    stems[std::size_t(s)].audio.channels[std::size_t(c)][std::size_t(i)] += w * j.out(s, c, i - j.from);
        }
    }
    for (auto& stem : stems) {
        for (auto& ch : stem.audio.channels)
            for (std::size_t i = 0; i < ch.size(); ++i)
                if (weightSum[i] > 0.0f)
                    ch[i] /= weightSum[i];
        if (std::abs(mix.sampleRate - kModelRate) > 1e-9)
            stem.audio = resample(stem.audio, mix.sampleRate);
        for (auto& ch : stem.audio.channels)
            ch.resize(mix.numFrames(), 0.0f);
    }
    if (progress)
        progress(1.0);
    return stems;
}

} // namespace rmx
