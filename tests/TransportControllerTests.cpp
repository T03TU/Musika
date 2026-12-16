// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "engine/TransportController.h"

using musika::engine::PlaybackMode;
using musika::engine::TransportController;

TEST_CASE("TransportController play/stop and beat calculation", "[transport]")
{
    TransportController transport;
    transport.prepare(44100.0);
    transport.setBpm(120.0);

    REQUIRE_FALSE(transport.isPlaying());
    REQUIRE(transport.getPositionInSamples() == 0);

    transport.play();
    REQUIRE(transport.isPlaying());

    // At 120 BPM (2 beats/sec) and 44100 Hz, 44100 samples = 2.0 beats.
    transport.advance(44100);
    REQUIRE(transport.getPositionInSamples() == 44100);
    REQUIRE(transport.getPositionInBeats() == Catch::Approx(2.0).margin(1e-6));

    transport.stop();
    REQUIRE_FALSE(transport.isPlaying());
    REQUIRE(transport.getPositionInSamples() == 0);
}

TEST_CASE("TransportController clamps BPM and switches playback mode", "[transport]")
{
    TransportController transport;
    transport.setBpm(5.0);
    REQUIRE(transport.getBpm() == Catch::Approx(20.0));

    transport.setBpm(1500.0);
    REQUIRE(transport.getBpm() == Catch::Approx(999.0));

    transport.setPlaybackMode(PlaybackMode::Song);
    REQUIRE(transport.getPlaybackMode() == PlaybackMode::Song);
}
