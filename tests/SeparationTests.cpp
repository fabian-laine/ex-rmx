// SPDX-FileCopyrightText: 2026 ex-rmx contributors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "TestSignals.h"

#include "rmx/Separation.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

using namespace rmx;

// Needs a model file, which ex-rmx does not ship: set RMX_TEST_MODEL to run it.
TEST_CASE("Separation splits a mix into four stems that add up to the mix", "[separation][slow]")
{
    const char* model = std::getenv("RMX_TEST_MODEL");
    if (model == nullptr || !std::filesystem::exists(model))
        SKIP("RMX_TEST_MODEL not set");

    const auto mix = test::technoLoop(124.0, 10.0, 48000.0);
    const auto stems = separateStems(mix, model);
    REQUIRE(stems.size() == 4);
    CHECK(stems[0].name == "drums");
    for (const auto& s : stems) {
        CHECK(s.audio.sampleRate == 48000.0);
        CHECK(s.audio.numFrames() == mix.numFrames());
    }
    // A drum loop goes to the drum stem.
    CHECK(test::rms(stems[0].audio.channels[0]) > 4.0 * test::rms(stems[3].audio.channels[0]));
    // Stems sum back to (roughly) the mix.
    std::vector<float> residual(mix.numFrames());
    for (std::size_t i = 0; i < residual.size(); ++i) {
        float sum = 0.0f;
        for (const auto& s : stems)
            sum += s.audio.channels[0][i];
        residual[i] = sum - mix.channels[0][i];
    }
    CHECK(test::rms(residual) < 0.1 * test::rms(mix.channels[0]));
}

TEST_CASE("Separation reports a missing model clearly", "[separation]")
{
    const auto mix = test::sine(440.0, 0.5, 1.0);
    CHECK_THROWS_AS(separateStems(mix, "/nope/model.bin"), Error);
}
