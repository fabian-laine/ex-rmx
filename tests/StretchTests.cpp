// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include "rmx/Analysis.h"
#include "rmx/Stretch.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace rmx;
using Catch::Approx;

TEST_CASE("Tempo change keeps the pitch and gives an exact length", "[stretch]")
{
    const auto in = test::sine(440.0, 0.5, 4.0, 48000.0);
    const auto out = changeTempo(in, 124.0, 128.0);
    CHECK(out.numFrames() == std::size_t(std::llround(4.0 * 48000.0 * 124.0 / 128.0)));
    CHECK(test::zeroCrossingFrequency(out) == Approx(440.0).epsilon(0.005));
    CHECK(test::rms(out.channels[0], out.numFrames() / 4, out.numFrames() * 3 / 4) == Approx(0.5 / std::sqrt(2.0)).epsilon(0.1));
}

TEST_CASE("Pitch shift without tempo change", "[stretch]")
{
    const auto in = test::sine(220.0, 0.5, 3.0, 48000.0);
    const auto up = stretch(in, { in.numFrames(), 12.0 });
    CHECK(up.numFrames() == in.numFrames());
    CHECK(test::zeroCrossingFrequency(up) == Approx(440.0).epsilon(0.01));
}

TEST_CASE("Warped loop is detected at the new tempo", "[stretch][analysis]")
{
    const auto loop = test::technoLoop(124.0, 20.0, 44100.0);
    const auto faster = changeTempo(loop, 124.0, 130.0);
    CHECK(estimateTempo(faster).bpm == Approx(130.0).margin(0.1));
}

TEST_CASE("Very short buffers fall back gracefully", "[stretch]")
{
    const auto in = test::sine(440.0, 0.5, 0.005, 48000.0);
    const auto out = stretch(in, { 300, 0.0 });
    CHECK(out.numFrames() == 300);
}
