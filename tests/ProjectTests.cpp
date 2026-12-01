// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include "rmx/Project.h"
#include "rmx/Renderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <fstream>

using namespace rmx;
using Catch::Approx;

namespace {

Project twoTrackProject()
{
    Project p;
    p.name = "Test remix é";
    p.bpm = 128.0;
    p.sampleRate = 48000.0;

    Track drums;
    drums.name = "drums";
    drums.clips.push_back({ "loop.wav", 0.0, 0.0, 16.0, 124.0 });
    Track tone;
    tone.name = "tone";
    tone.pan = -0.5;
    tone.clips.push_back({ "tone.wav", 8.0, 0.5, 8.0, 0.0, 0.0, -6.0 });
    p.tracks = { drums, tone };
    return p;
}

} // namespace

TEST_CASE("Project JSON round trip", "[project]")
{
    const auto dir = test::tempDir("project-roundtrip");
    const auto p = twoTrackProject();
    saveProject(p, dir / "remix.rmx.json");
    const auto q = loadProject(dir / "remix.rmx.json");
    CHECK(q.name == p.name);
    CHECK(q.bpm == 128.0);
    REQUIRE(q.tracks.size() == 2);
    CHECK(q.tracks[1].pan == -0.5);
    REQUIRE(q.tracks[1].clips.size() == 1);
    CHECK(q.tracks[1].clips[0].file == "tone.wav");
    CHECK(q.tracks[1].clips[0].position == 8.0);
    CHECK(q.tracks[1].clips[0].sourceStart == 0.5);
    CHECK(q.tracks[1].clips[0].gainDb == -6.0);
    CHECK(q.lengthBeats() == 16.0);
}

TEST_CASE("Invalid projects are rejected", "[project]")
{
    const auto dir = test::tempDir("project-invalid");
    std::ofstream(dir / "a.json") << "{\"format\": \"something-else\", \"version\": 1}";
    CHECK_THROWS_AS(loadProject(dir / "a.json"), Error);
    std::ofstream(dir / "b.json") << "{\"format\": \"ex-rmx.project\", \"version\": 99}";
    CHECK_THROWS_AS(loadProject(dir / "b.json"), Error);
    std::ofstream(dir / "c.json") << "{not json";
    CHECK_THROWS_AS(loadProject(dir / "c.json"), Error);
}

TEST_CASE("Renderer warps clips onto the project grid and mixes tracks", "[renderer]")
{
    const auto dir = test::tempDir("renderer");
    writeWav(dir / "loop.wav", test::technoLoop(124.0, 10.0, 44100.0), SampleFormat::Float32);
    writeWav(dir / "tone.wav", test::sine(440.0, 0.5, 5.0, 44100.0), SampleFormat::Float32);

    Renderer r(twoTrackProject(), dir);
    r.prepare();
    // 16 beats at 128 BPM.
    CHECK(r.lengthFrames() == std::llround(16.0 * 60.0 / 128.0 * 48000.0));

    const auto mix = r.renderAll();
    REQUIRE(mix.numChannels() == 2);
    const auto beat = std::size_t(60.0 / 128.0 * 48000.0);

    // The tone starts on beat 8 and is panned left (right side attenuated by half).
    const auto toneFrom = beat * 9, toneTo = beat * 15;
    r.setTrackMute(0, true);
    const auto toneOnly = r.renderAll();
    const double left = test::rms(toneOnly.channels[0], toneFrom, toneTo);
    const double right = test::rms(toneOnly.channels[1], toneFrom, toneTo);
    CHECK(left == Approx(0.5 * 0.5012 / std::sqrt(2.0)).epsilon(0.05)); // -6 dB clip gain
    CHECK(right == Approx(left * 0.5).epsilon(0.05));
    CHECK(test::rms(toneOnly.channels[0], 0, beat * 7) < 1e-6);   // silent before its position

    // Solo overrides: only the drums.
    r.setTrackMute(0, false);
    r.setTrackSolo(0, true);
    const auto drumsOnly = r.renderAll();
    CHECK(test::rms(drumsOnly.channels[0], 0, beat * 7) > 0.01);
    CHECK(test::rms(mix.channels[0], toneFrom, toneTo) > test::rms(drumsOnly.channels[0], toneFrom, toneTo));
}
