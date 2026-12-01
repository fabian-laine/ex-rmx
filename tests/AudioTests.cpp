// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include "rmx/Audio.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace rmx;
using Catch::Approx;

TEST_CASE("Resampling keeps frequency, level and duration", "[audio]")
{
    const auto in = test::sine(1000.0, 0.5, 2.0, 44100.0);
    const auto out = resample(in, 48000.0);
    CHECK(out.sampleRate == 48000.0);
    CHECK(out.numFrames() == 96000);
    CHECK(test::zeroCrossingFrequency(out) == Approx(1000.0).epsilon(0.001));
    CHECK(test::rms(out.channels[0], 4800, 91200) == Approx(0.5 / std::sqrt(2.0)).epsilon(0.002));
}

TEST_CASE("Downsampling removes content above the new Nyquist", "[audio]")
{
    const auto in = test::sine(30000.0, 0.5, 1.0, 96000.0, 1);
    const auto out = resample(in, 44100.0);
    CHECK(test::rms(out.channels[0], 4410, 39690) < 0.005);
}

TEST_CASE("WAV and FLAC round trip", "[audio]")
{
    const auto dir = test::tempDir("audio-roundtrip");
    const auto in = test::sine(440.0, 0.5, 0.5, 48000.0);

    writeWav(dir / "f32.wav", in, SampleFormat::Float32);
    const auto f32 = loadAudio(dir / "f32.wav");
    REQUIRE(f32.numFrames() == in.numFrames());
    CHECK(f32.channels[1][1234] == in.channels[1][1234]);

    writeWav(dir / "i24.wav", in, SampleFormat::Int24);
    const auto i24 = loadAudio(dir / "i24.wav");
    CHECK(std::abs(i24.channels[0][777] - in.channels[0][777]) < 1e-6f);

    writeFlac(dir / "x.flac", in, 24);
    const auto flac = loadAudio(dir / "x.flac");
    CHECK(flac.sampleRate == 48000.0);
    CHECK(std::abs(flac.channels[0][4321] - in.channels[0][4321]) < 1e-6f);
}

TEST_CASE("Loading a missing file throws", "[audio]")
{
    CHECK_THROWS_AS(loadAudio("/definitely/not/here.wav"), Error);
}
