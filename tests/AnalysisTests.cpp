// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include "rmx/Analysis.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <numbers>

using namespace rmx;
using Catch::Approx;

TEST_CASE("Tempo of a four-on-the-floor loop", "[analysis][tempo]")
{
    const double bpm = GENERATE(122.0, 124.0, 128.0, 132.5, 140.0, 174.0);
    const double rate = GENERATE(44100.0, 48000.0);
    const double offset = 0.137;
    const auto loop = test::technoLoop(bpm, 30.0, rate, offset);
    const auto t = estimateTempo(loop);
    INFO("rate " << rate << " bpm " << bpm << " -> " << t.bpm << ", first beat " << t.firstBeatSeconds);
    CHECK(t.bpm == Approx(bpm).margin(0.05));
    // Grid phase within 15 ms (modulo one beat).
    const double period = 60.0 / bpm;
    double err = std::fmod(std::abs(t.firstBeatSeconds - offset), period);
    err = std::min(err, period - err);
    CHECK(err < 0.015);
    CHECK(t.confidence > 0.5);
}

TEST_CASE("Tempo of silence is unknown", "[analysis][tempo]")
{
    AudioData silence(2, 44100 * 10, 44100.0);
    CHECK(estimateTempo(silence).bpm == 0.0);
}

TEST_CASE("Camelot notation", "[analysis][key]")
{
    CHECK(KeyEstimate { 9, true }.camelot() == "8A");  // A minor
    CHECK(KeyEstimate { 0, false }.camelot() == "8B"); // C major
    CHECK(KeyEstimate { 4, true }.camelot() == "9A");  // E minor
    CHECK(KeyEstimate { 7, false }.camelot() == "9B"); // G major
    CHECK(KeyEstimate { 8, true }.camelot() == "1A");  // Ab minor
    CHECK(KeyEstimate { 11, false }.camelot() == "1B"); // B major
    CHECK(KeyEstimate { 1, true }.camelot() == "12A"); // C# minor
    CHECK(KeyEstimate { 4, false }.camelot() == "12B"); // E major
    CHECK(KeyEstimate { 9, true }.name() == "A minor");
}

TEST_CASE("Key of simple chord progressions", "[analysis][key]")
{
    // A minor: Am - Dm - E (harmonic minor dominant), bass on the root.
    const auto aMinor = test::chords({ { 45, 57, 60, 64 }, { 50, 62, 65, 69 }, { 40, 56, 59, 64 }, { 45, 57, 60, 64 } }, 16.0);
    const auto k1 = estimateKey(aMinor);
    CHECK(k1.shortName() == "Am");
    CHECK(k1.camelot() == "8A");

    // G major: G - C - D - G.
    const auto gMajor = test::chords({ { 43, 55, 59, 62 }, { 48, 60, 64, 67 }, { 50, 62, 66, 69 }, { 43, 55, 59, 62 } }, 16.0);
    const auto k2 = estimateKey(gMajor);
    CHECK(k2.shortName() == "G");
    CHECK(k2.camelot() == "9B");
}

TEST_CASE("Loudness of a 1 kHz stereo sine (EBU Tech 3341)", "[analysis][loudness]")
{
    // A stereo 1 kHz sine at -23 dBFS must read -23.0 LUFS (+/- 0.1).
    const double amp = std::pow(10.0, -23.0 / 20.0);
    const auto s = test::sine(1000.0, amp, 20.0, 48000.0, 2);
    const auto l = measureLoudness(s);
    CHECK(l.integratedLufs == Approx(-23.0).margin(0.1));
    CHECK(l.samplePeakDb == Approx(-23.0).margin(0.05));
    CHECK(l.truePeakDb == Approx(-23.0).margin(0.2));

    const auto s44 = test::sine(1000.0, amp, 20.0, 44100.0, 2);
    CHECK(measureLoudness(s44).integratedLufs == Approx(-23.0).margin(0.1));
}

TEST_CASE("True peak catches inter-sample overs", "[analysis][loudness]")
{
    // fs/4 sine with a 45 degree phase: samples at 0.707 of the real peak.
    AudioData a(1, 48000, 48000.0);
    for (std::size_t i = 0; i < a.numFrames(); ++i)
        a.channels[0][i] = float(std::sin(std::numbers::pi / 2.0 * double(i) + std::numbers::pi / 4.0));
    const auto l = measureLoudness(a);
    CHECK(l.samplePeakDb == Approx(-3.01).margin(0.05));
    CHECK(l.truePeakDb > -0.6);
}
