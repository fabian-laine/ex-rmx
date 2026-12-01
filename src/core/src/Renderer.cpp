// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "rmx/Renderer.h"

#include "rmx/Stretch.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace rmx {

Renderer::Renderer(Project project, std::filesystem::path baseDir, double sampleRate)
    : project_(std::move(project)), baseDir_(std::move(baseDir)), rate_(sampleRate > 0 ? sampleRate : project_.sampleRate)
{
    masterGain_ = dbToGain(project_.masterGainDb);
    for (const auto& t : project_.tracks) {
        auto live = std::make_unique<LiveTrack>();
        live->gain = dbToGain(t.gainDb);
        live->pan = float(t.pan);
        live->mute = t.mute;
        live->solo = t.solo;
        tracks_.push_back(std::move(live));
    }
}

Renderer::~Renderer() = default;

void Renderer::prepare(const ProgressFn& progress)
{
    std::map<std::filesystem::path, AudioData> sources;
    std::size_t totalClips = 0, done = 0;
    for (const auto& t : project_.tracks)
        totalClips += t.clips.size();

    lengthFrames_ = 0;
    const double spb = project_.secondsPerBeat();

    for (std::size_t ti = 0; ti < project_.tracks.size(); ++ti) {
        auto& live = *tracks_[ti];
        live.clips.clear();
        for (const auto& clip : project_.tracks[ti].clips) {
            const auto path = clip.file.is_absolute() ? clip.file : baseDir_ / clip.file;
            auto it = sources.find(path);
            if (it == sources.end())
                it = sources.emplace(path, loadAudio(path, rate_).toStereo()).first;
            const AudioData& src = it->second;

            const double sourceBpm = clip.sourceBpm > 0 ? clip.sourceBpm : project_.bpm;
            const auto srcStart = std::int64_t(std::llround(clip.sourceStart * rate_));
            const auto srcLen = std::size_t(std::llround(clip.length * 60.0 / sourceBpm * rate_));
            const auto outLen = std::size_t(std::llround(clip.length * spb * rate_));

            AudioData region(2, srcLen, rate_);
            for (int c = 0; c < 2; ++c) {
                const auto& s = src.channels[std::size_t(c)];
                for (std::size_t i = 0; i < srcLen; ++i) {
                    const auto idx = srcStart + std::int64_t(i);
                    region.channels[std::size_t(c)][i] = idx < std::int64_t(s.size()) ? s[std::size_t(idx)] : 0.0f;
                }
            }

            PreparedClip prepared;
            prepared.start = std::llround(clip.position * spb * rate_);
            prepared.audio = stretch(region, { outLen, clip.transpose });

            // Clip gain and fades (linear, at least 1 sample to avoid clicks).
            const float gain = dbToGain(clip.gainDb);
            const auto fadeIn = std::max<std::size_t>(1, std::size_t(clip.fadeInMs * 0.001 * rate_));
            const auto fadeOut = std::max<std::size_t>(1, std::size_t(clip.fadeOutMs * 0.001 * rate_));
            for (auto& ch : prepared.audio.channels) {
                const auto n = ch.size();
                for (std::size_t i = 0; i < n; ++i) {
                    float g = gain;
                    if (i < fadeIn)
                        g *= float(i) / float(fadeIn);
                    if (n - i <= fadeOut)
                        g *= float(n - 1 - i) / float(fadeOut);
                    ch[i] *= g;
                }
            }

            lengthFrames_ = std::max(lengthFrames_, prepared.start + std::int64_t(prepared.audio.numFrames()));
            live.clips.push_back(std::move(prepared));

            ++done;
            if (progress && !progress(double(done) / double(std::max<std::size_t>(1, totalClips))))
                throw Error("Cancelled");
        }
    }
}

void Renderer::mix(float* left, float* right, std::int64_t start, int numFrames) const noexcept
{
    bool anySolo = false;
    for (const auto& t : tracks_)
        anySolo = anySolo || t->solo.load(std::memory_order_relaxed);

    const std::int64_t end = start + numFrames;
    for (const auto& t : tracks_) {
        if (t->mute.load(std::memory_order_relaxed) || (anySolo && !t->solo.load(std::memory_order_relaxed)))
            continue;
        const float g = t->gain.load(std::memory_order_relaxed) * masterGain_;
        const float pan = t->pan.load(std::memory_order_relaxed);
        // Balance law: centre = unity on both sides, suitable for stereo stems.
        const float gl = g * (pan > 0.0f ? 1.0f - pan : 1.0f);
        const float gr = g * (pan < 0.0f ? 1.0f + pan : 1.0f);

        for (const auto& clip : t->clips) {
            const std::int64_t clipEnd = clip.start + std::int64_t(clip.audio.numFrames());
            const std::int64_t from = std::max(start, clip.start);
            const std::int64_t to = std::min(end, clipEnd);
            if (from >= to)
                continue;
            const float* srcL = clip.audio.channels[0].data() + (from - clip.start);
            const float* srcR = clip.audio.channels[1].data() + (from - clip.start);
            float* dstL = left + (from - start);
            float* dstR = right + (from - start);
            const auto n = to - from;
            for (std::int64_t i = 0; i < n; ++i) {
                dstL[i] += srcL[i] * gl;
                dstR[i] += srcR[i] * gr;
            }
        }
    }
}

AudioData Renderer::renderAll() const
{
    AudioData out(2, std::size_t(lengthFrames_), rate_);
    constexpr int block = 8192;
    for (std::int64_t pos = 0; pos < lengthFrames_; pos += block) {
        const int n = int(std::min<std::int64_t>(block, lengthFrames_ - pos));
        mix(out.channels[0].data() + pos, out.channels[1].data() + pos, pos, n);
    }
    return out;
}

void Renderer::setTrackMute(std::size_t track, bool mute)
{
    if (track < tracks_.size())
        tracks_[track]->mute = mute;
}

void Renderer::setTrackSolo(std::size_t track, bool solo)
{
    if (track < tracks_.size())
        tracks_[track]->solo = solo;
}

void Renderer::setTrackGainDb(std::size_t track, double gainDb)
{
    if (track < tracks_.size())
        tracks_[track]->gain = dbToGain(gainDb);
}

} // namespace rmx
