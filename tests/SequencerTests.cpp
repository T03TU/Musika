// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <juce_audio_formats/juce_audio_formats.h>
#include "engine/Sequencer.h"
#include "engine/StreamSource.h"
#include "engine/LiveMidi.h"

using namespace musika::engine;

TEST_CASE("Rack fill and rotate carry step attributes and preserve legacy triggers")
{
    Project project;
    project.addChannel("Sampler", {}, {});
    auto& pattern = project.patterns.front().data;
    REQUIRE(pattern.setBars(2));
    auto& row = pattern.getChannels().front();
    row.steps[31] = true;
    row.notes.push_back({ rackStepPitch, 16 * ticksPerStep, ticksPerStep, 0.35f, -0.7f });
    REQUIRE(row.fillRackSteps(pattern.stepCount(), 8));
    CHECK_FALSE(row.fillRackSteps(pattern.stepCount(), 8));
    REQUIRE(row.notes.size() == 4);
    const auto filled = row;
    REQUIRE(row.rotateRackSteps(pattern.stepCount(), 1));
    CHECK(row.steps[0]);
    CHECK_FALSE(row.steps[31]);
    CHECK(row.notes.front() == MidiNoteEvent { rackStepPitch, 17 * ticksPerStep, ticksPerStep, 0.35f, -0.7f });
    REQUIRE(row.rotateRackSteps(pattern.stepCount(), -1));
    CHECK(row == filled);
    pattern.addNote(0, { 63, 3 * ticksPerStep, ticksPerStep });
    const auto preview = row;
    CHECK_FALSE(row.fillRackSteps(pattern.stepCount(), 2));
    CHECK_FALSE(row.rotateRackSteps(pattern.stepCount(), 1));
    CHECK(row == preview);
}
using Catch::Approx;

namespace
{
Project oneShot()
{
    Project project;
    project.bpm = 120;
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 100;
    sample->audio.setSize(1, 1);
    sample->audio.setSample(0, 0, 0.25f);
    project.addChannel("Pulse", {}, sample);
    project.channels.front().mix.gain = 1.0f;
    return project;
}

juce::AudioBuffer<float> render(Sequencer& sequencer, int frames)
{
    juce::AudioBuffer<float> result(2, frames);
    sequencer.render(result.getArrayOfWritePointers(), 2, frames, 100);
    return result;
}
}

TEST_CASE("Sixteenth notes are scheduled across render blocks and loop wraps")
{
    auto project = oneShot();
    auto& row = project.patterns.front().data.getChannels().front();
    row.steps[0] = row.steps[1] = row.steps[2] = true;
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    const auto first = render(sequencer, 13);
    CHECK(first.getSample(0, 0) == Approx(0.25f));
    CHECK(first.getMagnitude(0, 1, 12) == 0.0f);

    const auto second = render(sequencer, 188);
    CHECK(second.getSample(0, 0) == Approx(0.25f));   // frame 13, after the beat-0.25 crossing
    CHECK(second.getSample(0, 12) == Approx(0.25f));  // frame 25
    CHECK(second.getSample(0, 187) == Approx(0.25f)); // frame 200, start of the loop
    CHECK(second.getMagnitude(0, 13, 174) == 0.0f);
}

TEST_CASE("Song mode layers pattern instances, uses mixer routing and stops after the final bar")
{
    auto project = oneShot();
    auto& row = project.patterns.front().data.getChannels().front();
    row.steps[0] = true;
    project.channels.front().destination = 1;
    project.clips = { { 1, 0, ticksPerBar, 1 }, { 2, 1, ticksPerBar, 1 } };
    static_cast<MixSettings&>(project.buses[1]) = { 0.5f, 1.0f, false };

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    sequencer.setLoopEnabled(false);
    sequencer.togglePlay();

    const auto output = render(sequencer, 402);
    CHECK(output.getMagnitude(0, 0, 402) == 0.0f);
    CHECK(output.getMagnitude(1, 0, 200) == 0.0f);
    CHECK(output.getSample(1, 200) == Approx(0.25f));
    CHECK(output.getMagnitude(1, 201, 201) == 0.0f);
    CHECK(sequencer.meter(1) == Approx(0.25f));
    CHECK_FALSE(sequencer.isPlaying());
    CHECK(sequencer.position() == 0.0);

    project.buses[1].muted = true;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    CHECK(render(sequencer, 402).getMagnitude(1, 0, 402) == 0.0f);
}

TEST_CASE("Tempo changes preserve the beat position and pause holds the playhead")
{
    auto project = oneShot();
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    render(sequencer, 50);
    CHECK(sequencer.position() == Approx(1.0));

    project.bpm = 60;
    sequencer.publish(project, 1);
    render(sequencer, 25);
    CHECK(sequencer.position() == Approx(1.25));
    sequencer.togglePlay();
    render(sequencer, 25);
    CHECK(sequencer.position() == Approx(1.25));

    sequencer.stop();
    render(sequencer, 25);
    CHECK(sequencer.position() == 0.0);
}

TEST_CASE("Seeking across editors keeps playback and can park past the song's last clip")
{
    auto project = oneShot();
    project.clips = { { 1, 0, 0, 1 } };
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    sequencer.seek(1.5, true);
    CHECK(sequencer.isSongMode());
    CHECK(sequencer.isPlaying());
    render(sequencer, 10);
    CHECK(sequencer.position() == Approx(1.7));

    sequencer.seek(6.25, true);
    CHECK(render(sequencer, 10).getMagnitude(0, 0, 10) == 0.0f);
    CHECK_FALSE(sequencer.isPlaying());
    render(sequencer, 10);
    CHECK(sequencer.position() == Approx(6.25));

    sequencer.seek(2.75, false);
    CHECK_FALSE(sequencer.isSongMode());
    sequencer.togglePlay();
    render(sequencer, 10);
    CHECK(sequencer.position() == Approx(2.95));
}

TEST_CASE("Output volume attenuates live audio before clipping and leaves mixer meters intact")
{
    auto project = oneShot();
    project.patterns.front().data.getChannels().front().steps[0] = true;
    project.channels.front().mix.gain = 8.0f;
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setOutputGain(0.25f);
    sequencer.togglePlay();
    CHECK(render(sequencer, 1).getSample(0, 0) == Approx(0.5f));
    CHECK(sequencer.meter(0) == Approx(2.0f));

    sequencer.setOutputGain(0.0f);
    sequencer.seek(0.0);
    CHECK(render(sequencer, 1).getMagnitude(0, 0, 1) == 0.0f);
}

TEST_CASE("Piano Roll voices transpose samples and honour note duration")
{
    auto project = oneShot();
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 100;
    sample->audio.setSize(1, 64);
    for (int i = 0; i < 64; ++i)
        sample->audio.setSample(0, i, static_cast<float>(i + 1) / 64.0f);

    project.channels.front().sample = sample;
    auto& row = project.patterns.front().data.getChannels().front();
    row.notes.push_back({ 84, 0, ticksPerStep, 0.5f });
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    const auto audio = render(sequencer, 32);

    CHECK(audio.getSample(0, 0) == Approx(0.5f / 64.0f));
    CHECK(audio.getSample(0, 1) == Approx(1.5f / 64.0f));
    CHECK(audio.getSample(0, 12) == Approx(12.5f / 64.0f));
    CHECK(audio.getMagnitude(0, 13, 19) == 0.0f);
}

TEST_CASE("Simultaneous Piano Roll notes can pan independently")
{
    auto project = oneShot();
    auto& notes = project.patterns.front().data.getChannels().front().notes;
    notes = { { 60, 0, ticksPerStep, 1.0f, -1.0f }, { 60, 0, ticksPerStep, 0.5f, 1.0f } };
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    const auto audio = render(sequencer, 1);

    CHECK(audio.getSample(0, 0) == Approx(0.25f));
    CHECK(audio.getSample(1, 0) == Approx(0.125f));
}

TEST_CASE("Moving a sequence changes its instrument in Pattern and linked Song playback")
{
    auto project = oneShot();
    project.addChannel("Destination", {}, project.channels.front().sample);
    project.channels[0].mix = { 1.0f, -1.0f, false };
    project.channels[1].mix = { 1.0f, 1.0f, false };
    auto& pattern = project.patterns.front().data;
    auto& source = pattern.getChannels()[0];
    auto& destination = pattern.getChannels()[1];
    const MidiNoteEvent moved { 60, 0, ticksPerStep, 0.5f };
    const MidiNoteEvent existing { 60, 4 * ticksPerStep, ticksPerStep, 0.75f };
    source.notes = { moved };
    destination.notes = { existing };
    source.steps[2] = source.steps[3] = true;
    destination.steps[3] = destination.steps[5] = true;
    project.clips = { { 1, 0, ticksPerBar, 1 } };

    REQUIRE(pattern.moveChannelSequence(0, 1) == Pattern::MoveResult::moved);
    CHECK_FALSE(source.hasSequence());
    CHECK(source.name == "Pulse");
    CHECK(destination.name == "Destination");
    CHECK(destination.notes == std::vector<MidiNoteEvent> { existing, moved });
    CHECK(destination.steps[2]);
    CHECK(destination.steps[3]);
    CHECK(destination.steps[5]);
    CHECK(project.clips.front().patternId == 1);

    for (const bool songMode : { false, true })
    {
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(songMode);
        sequencer.togglePlay();
        const int offset = songMode ? 200 : 0;
        const auto audio = render(sequencer, offset + 64);
        CHECK(audio.getMagnitude(0, 0, offset + 64) == 0.0f);
        CHECK(audio.getSample(1, offset) == Approx(0.125f));
        CHECK(audio.getSample(1, offset + 25) == Approx(0.25f));
        CHECK(audio.getSample(1, offset + 50) == Approx(0.1875f));
    }
}

TEST_CASE("Moving a sequence past the destination note limit preserves both rows")
{
    Pattern pattern;
    pattern.addChannel("Source");
    pattern.addChannel("Destination");
    pattern.toggleStep(0, 1);
    pattern.addNote(0, { 60, 1, ticksPerStep });
    pattern.getChannels()[1].notes.resize(maxNotesPerChannel);
    const Pattern original = pattern;

    CHECK(pattern.moveChannelSequence(0, 1) == Pattern::MoveResult::noteLimit);
    CHECK(pattern == original);
}

TEST_CASE("Sequencer live atomic mix overrides apply immediately without republishing")
{
    auto project = oneShot();
    project.channels.front().mix = { 1.0f, 0.0f, false };
    project.patterns.front().data.getChannels().front().steps[0] = true;

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setLiveChannelMix(0, 0.5f, 0.0f, false);
    sequencer.setLiveBusMix(0, 0.5f, 0.0f, false, 1.0f);
    sequencer.togglePlay();
    const auto audio = render(sequencer, 1);
    CHECK(audio.getSample(0, 0) == Approx(0.0625f));
}

TEST_CASE("Sequencer preserves user start point across stop and resets on resetToStartOfProject")
{
    auto project = oneShot();
    project.patterns.front().data.setBars(4);
    project.clips = { { 1, 0, 0, 1 } };

    Sequencer sequencer;
    sequencer.publish(project, 1);

    // Pattern mode start point
    sequencer.seek(5.0, false);
    CHECK(sequencer.startPosition(false) == Approx(5.0));
    sequencer.togglePlay();
    render(sequencer, 64);
    sequencer.stop();
    CHECK_FALSE(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(5.0));
    CHECK(sequencer.startPosition(false) == Approx(5.0));
    sequencer.resetToStartOfProject();
    CHECK(sequencer.position() == Approx(0.0));
    CHECK(sequencer.startPosition(false) == Approx(0.0));

    // Song mode start point
    sequencer.seek(8.0, true);
    CHECK(sequencer.startPosition(true) == Approx(8.0));
    sequencer.togglePlay();
    render(sequencer, 64);
    sequencer.stop();
    CHECK(sequencer.position() == Approx(8.0));
    sequencer.resetToStartOfProject();
    CHECK(sequencer.position() == Approx(0.0));
    CHECK(sequencer.startPosition(true) == Approx(0.0));
}

TEST_CASE("Song mode loops back to 0 when looper is enabled")
{
    auto project = oneShot();
    project.patterns.front().data.getChannels().front().steps[0] = true;
    project.clips = { { 1, 0, 0, 1 } }; // 1 bar = 4 beats = 200 frames at 120 bpm, 100 Hz

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    REQUIRE(sequencer.isLoopEnabled());
    sequencer.togglePlay();

    const auto first = render(sequencer, 150);
    CHECK(first.getSample(0, 0) == Approx(0.25f));
    CHECK(first.getMagnitude(0, 1, 149) == 0.0f);

    const auto second = render(sequencer, 100); // straddles beat 4.0 at offset 50
    CHECK(second.getMagnitude(0, 0, 50) == 0.0f);
    CHECK(second.getSample(0, 50) == Approx(0.25f));
    CHECK(second.getMagnitude(0, 51, 49) == 0.0f);
    CHECK(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(1.0));
}

TEST_CASE("Song mode loops back to start marker when no loop range is set")
{
    auto project = oneShot();
    project.addChannel("StartPulse", {}, project.channels.front().sample);
    project.channels[0].destination = 0;
    project.channels[0].mix = { 1.0f, -1.0f, false };
    project.channels[1].destination = 1;
    project.channels[1].mix = { 1.0f, 1.0f, false };

    // Pattern 1 fires bus 0 at bar 0 (before start marker)
    project.patterns[0].data.getChannels()[0].steps[0] = true;

    // Pattern 2 fires bus 1 at bar 1 (at start marker, beat 4.0)
    NamedPattern p2 { 2, Pattern("Bar 2") };
    p2.data.addChannel("Pulse");
    p2.data.addChannel("StartPulse");
    p2.data.getChannels()[1].steps[0] = true;
    project.patterns.push_back(std::move(p2));

    // Pattern 3 is silent at bar 2 (songEnd = 12.0 beats = 600 frames at 120 bpm, 100 Hz)
    NamedPattern p3 { 3, Pattern("Bar 3") };
    p3.data.addChannel("Pulse");
    p3.data.addChannel("StartPulse");
    project.patterns.push_back(std::move(p3));

    project.clips = {
        { 1, 0, 0, 1 },
        { 2, 0, ticksPerBar, 2 },
        { 3, 0, 2 * ticksPerBar, 3 }
    };

    SECTION("Wraps across a block straddling songEnd")
    {
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(true);
        REQUIRE(sequencer.isLoopEnabled());
        REQUIRE_FALSE(sequencer.getLoopRange().has_value());

        sequencer.seek(4.0, true);
        sequencer.togglePlay();

        const auto first = render(sequencer, 350);  // beats [4.0, 11.0)
        const auto second = render(sequencer, 100); // beats [11.0, 12.0) -> wraps to 4.0 -> [4.0, 5.0)
        const auto third = render(sequencer, 400);  // beats [5.0, 12.0) -> wraps to 4.0 -> [4.0, 5.0)

        // Bar 0 (before start marker) never triggers
        CHECK(first.getMagnitude(0, 0, 350) == 0.0f);
        CHECK(second.getMagnitude(0, 0, 100) == 0.0f);
        CHECK(third.getMagnitude(0, 0, 400) == 0.0f);

        // Bar 1 fires at start, wraps 12->4 at offset 50 of second block, and again at offset 350 of third block
        CHECK(first.getSample(1, 0) == Approx(0.25f));
        CHECK(first.getMagnitude(1, 1, 349) == 0.0f);
        CHECK(second.getMagnitude(1, 0, 50) == 0.0f);
        CHECK(second.getSample(1, 50) == Approx(0.25f));
        CHECK(second.getMagnitude(1, 51, 49) == 0.0f);
        CHECK(third.getMagnitude(1, 0, 350) == 0.0f);
        CHECK(third.getSample(1, 350) == Approx(0.25f));
        CHECK(third.getMagnitude(1, 351, 49) == 0.0f);
        CHECK(sequencer.isPlaying());
        CHECK(sequencer.position() == Approx(5.0));
    }

    SECTION("Wraps cleanly when a block ends right on songEnd")
    {
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(true);
        sequencer.seek(4.0, true);
        sequencer.togglePlay();

        const auto pass1 = render(sequencer, 400); // beats [4.0, 12.0] ending exactly at songEnd
        const auto pass2 = render(sequencer, 100); // wraps 12.0 -> 4.0 -> [4.0, 6.0)

        CHECK(pass1.getMagnitude(0, 0, 400) == 0.0f);
        CHECK(pass1.getSample(1, 0) == Approx(0.25f));
        CHECK(pass1.getMagnitude(1, 1, 399) == 0.0f);
        CHECK(pass2.getMagnitude(0, 0, 100) == 0.0f);
        CHECK(pass2.getSample(1, 0) == Approx(0.25f));
        CHECK(pass2.getMagnitude(1, 1, 99) == 0.0f);
        CHECK(sequencer.isPlaying());
        CHECK(sequencer.position() == Approx(6.0));
    }
}

TEST_CASE("Song mode loops within specified ruler range")
{
    auto project = oneShot();
    project.addChannel("LoopPulse", {}, project.channels.front().sample);
    project.channels[0].destination = 0;
    project.channels[0].mix = { 1.0f, -1.0f, false };
    project.channels[1].destination = 1;
    project.channels[1].mix = { 1.0f, 1.0f, false };

    // Pattern 1 fires bus 0 (placed at bars 0 and 2, outside [4, 8))
    project.patterns[0].data.getChannels()[0].steps[0] = true;

    // Pattern 2 fires bus 1 (placed at bar 1, inside [4, 8))
    NamedPattern p2 { 2, Pattern("Bar 2") };
    p2.data.addChannel("Pulse");
    p2.data.addChannel("LoopPulse");
    p2.data.getChannels()[1].steps[0] = true;
    project.patterns.push_back(std::move(p2));

    project.clips = {
        { 1, 0, 0, 1 },
        { 2, 0, ticksPerBar, 2 },
        { 3, 0, 2 * ticksPerBar, 1 }
    };

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    sequencer.setLoopRange(4.0, 8.0);
    REQUIRE(sequencer.getLoopRange() == std::optional<std::pair<double, double>> { { 4.0, 8.0 } });

    sequencer.seek(4.0, true);
    sequencer.togglePlay();

    const auto first = render(sequencer, 150);  // beats [4.0, 7.0)
    const auto second = render(sequencer, 100); // beats [7.0, 8.0) -> wraps -> [4.0, 5.0)
    const auto third = render(sequencer, 200);  // beats [5.0, 8.0) -> wraps -> [4.0, 5.0)

    // Clips outside [4, 8) never trigger
    CHECK(first.getMagnitude(0, 0, 150) == 0.0f);
    CHECK(second.getMagnitude(0, 0, 100) == 0.0f);
    CHECK(third.getMagnitude(0, 0, 200) == 0.0f);

    // Clip inside [4, 8) fires at start, wraps 8->4 at offset 50 of second block, and again at offset 150 of third block
    CHECK(first.getSample(1, 0) == Approx(0.25f));
    CHECK(first.getMagnitude(1, 1, 149) == 0.0f);
    CHECK(second.getMagnitude(1, 0, 50) == 0.0f);
    CHECK(second.getSample(1, 50) == Approx(0.25f));
    CHECK(second.getMagnitude(1, 51, 49) == 0.0f);
    CHECK(third.getMagnitude(1, 0, 150) == 0.0f);
    CHECK(third.getSample(1, 150) == Approx(0.25f));
    CHECK(third.getMagnitude(1, 151, 49) == 0.0f);
    CHECK(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(5.0));
}

TEST_CASE("Song mode jumps to loopStart when starting past loopEnd with active range and preserves parking without range")
{
    auto project = oneShot();
    auto& row = project.patterns.front().data.getChannels().front();
    row.steps[4] = true; // beat 1.0
    project.clips = { { 1, 0, 0, 1 } }; // songEnd = 4.0

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);

    // Without a loop range: starting past songEnd parks cleanly
    sequencer.seek(6.25, true);
    sequencer.togglePlay();
    const auto parked = render(sequencer, 25);
    CHECK(parked.getMagnitude(0, 0, 25) == 0.0f);
    CHECK_FALSE(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(6.25));

    // With an active loop range [1.0, 3.0): starting past loopEnd jumps immediately to loopStart
    sequencer.setLoopRange(1.0, 3.0);
    sequencer.seek(6.25, true);
    sequencer.togglePlay();
    const auto jumped = render(sequencer, 50); // 1 beat from loopStart (1.0 -> 2.0)
    CHECK(jumped.getSample(0, 0) == Approx(0.25f));
    CHECK(jumped.getMagnitude(0, 1, 49) == 0.0f);
    CHECK(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(2.0));
}

TEST_CASE("Pattern mode respects loop range clamped to patternEnd and clears cleanly")
{
    auto project = oneShot();
    auto& pattern = project.patterns.front().data;
    REQUIRE(pattern.setBars(2)); // 8 beats = 400 frames
    auto& row = pattern.getChannels().front();
    row.steps[0] = true;  // beat 0.0 (before loopStart)
    row.steps[8] = true;  // beat 2.0 (at loopStart)
    row.steps[16] = true; // beat 4.0 (inside range)

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(false);
    sequencer.setLoopRange(2.0, 12.0); // clamped to [2.0, 8.0)

    sequencer.seek(0.0, false);
    sequencer.togglePlay();

    // First pass plays 0..8 (400 frames), then wraps to beat 2.0 (skipping beat 0.0)
    const auto pass1AndWrap = render(sequencer, 550);
    CHECK(pass1AndWrap.getSample(0, 0) == Approx(0.25f));   // beat 0.0 (initial pass)
    CHECK(pass1AndWrap.getSample(0, 100) == Approx(0.25f)); // beat 2.0
    CHECK(pass1AndWrap.getSample(0, 200) == Approx(0.25f)); // beat 4.0
    CHECK(pass1AndWrap.getMagnitude(0, 201, 199) == 0.0f);
    CHECK(pass1AndWrap.getSample(0, 400) == Approx(0.25f)); // wrapped 8.0 -> 2.0 (step 8, NOT step 0)
    CHECK(pass1AndWrap.getSample(0, 500) == Approx(0.25f)); // beat 4.0 on second pass
    CHECK(sequencer.position() == Approx(5.0));

    // Clearing restores full [0.0, 8.0) pattern loop
    sequencer.clearLoopRange();
    CHECK_FALSE(sequencer.getLoopRange().has_value());
    sequencer.seek(0.0, false);
    const auto fullLoop = render(sequencer, 401);
    CHECK(fullLoop.getSample(0, 0) == Approx(0.25f));   // beat 0.0
    CHECK(fullLoop.getSample(0, 100) == Approx(0.25f)); // beat 2.0
    CHECK(fullLoop.getSample(0, 200) == Approx(0.25f)); // beat 4.0
    CHECK(fullLoop.getSample(0, 400) == Approx(0.25f)); // wrapped 8.0 -> 0.0
}

TEST_CASE("Loop range is ignored in offline render mode")
{
    auto project = oneShot();
    project.patterns.front().data.getChannels().front().steps[0] = true;
    project.clips = { { 1, 0, 0, 1 }, { 2, 0, ticksPerBar, 1 } }; // songEnd = 8.0 (400 frames)

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    sequencer.setLoopEnabled(true);
    sequencer.setLoopRange(0.0, 4.0);
    sequencer.setRenderMode(true);
    sequencer.togglePlay();

    const auto offline = render(sequencer, 450);
    CHECK(offline.getSample(0, 0) == Approx(0.25f));
    CHECK(offline.getMagnitude(0, 1, 199) == 0.0f);
    CHECK(offline.getSample(0, 200) == Approx(0.25f)); // beat 4.0 played (loop range ignored)
    CHECK(offline.getMagnitude(0, 201, 249) == 0.0f);  // stopped at songEnd (full loop ignored)
    CHECK_FALSE(sequencer.isPlaying());
    CHECK(sequencer.position() == Approx(0.0));
    sequencer.setRenderMode(false);
}

TEST_CASE("Invalid loop ranges clear cleanly without crashing")
{
    auto project = oneShot();
    project.patterns.front().data.getChannels().front().steps[0] = true;
    project.clips = { { 1, 0, 0, 1 } };

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);

    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const std::pair<double, double> invalidRanges[] = {
        { 4.0, 4.0 },
        { 6.0, 2.0 },
        { -1.0, 4.0 },
        { -4.0, -1.0 },
        { qnan, 4.0 },
        { 2.0, qnan },
        { inf, 8.0 },
        { 2.0, inf },
        { -inf, 4.0 }
    };

    for (const auto& [start, end] : invalidRanges)
    {
        sequencer.setLoopRange(1.0, 3.0);
        REQUIRE(sequencer.getLoopRange().has_value());
        sequencer.setLoopRange(start, end);
        CHECK_FALSE(sequencer.getLoopRange().has_value());
    }

    sequencer.togglePlay();
    const auto audio = render(sequencer, 250);
    CHECK(audio.getSample(0, 0) == Approx(0.25f));
    CHECK(audio.getSample(0, 200) == Approx(0.25f));
    CHECK(sequencer.isPlaying());
}

TEST_CASE("Song mode wrap with non-divisor block size and BPM triggers the first note at loopStart on every iteration")
{
    constexpr double sampleRate = 44100.0;
    constexpr double bpm = 130.0;
    constexpr int blockSize = 127;

    Project project;
    project.bpm = bpm;
    auto pulse = std::make_shared<Sample>();
    pulse->sampleRate = sampleRate;
    pulse->audio.setSize(1, 1);
    pulse->audio.setSample(0, 0, 0.5f);
    project.addChannel("Pulse", {}, pulse);
    project.channels.front().mix = { 1.0f, 0.0f, false };
    project.patterns.front().data.getChannels().front().steps[0] = true; // note at exact beat 0.0 of pattern
    // Place clips at bar 0 (beats 0..4) and bar 1 (beats 4..8)
    project.clips = { { 1, 0, 0, 1 }, { 2, 0, ticksPerBar, 1 } };

    auto countPulsesAcross = [&](Sequencer& seq, int totalFrames)
    {
        std::vector<int> triggerFrames;
        juce::AudioBuffer<float> block(2, blockSize);
        for (int pos = 0; pos < totalFrames; pos += blockSize)
        {
            const int n = std::min(blockSize, totalFrames - pos);
            seq.render(block.getArrayOfWritePointers(), 2, n, sampleRate);
            for (int f = 0; f < n; ++f)
            {
                if (std::abs(block.getSample(0, f)) > 0.1f)
                    triggerFrames.push_back(pos + f);
            }
        }
        return triggerFrames;
    };

    const double framesPerBar = 4.0 * 60.0 / bpm * sampleRate;

    // 1. Full-song wrap [0, 8): render 3 full song iterations (6 bars)
    {
        Sequencer seq;
        seq.publish(project, 1);
        seq.setSongMode(true);
        seq.togglePlay();

        const int totalFrames = static_cast<int>(std::ceil(framesPerBar * 6.0)) - 2000;
        const auto hits = countPulsesAcross(seq, totalFrames);
        REQUIRE(hits.size() == 6);
        CHECK(hits[0] == 0);
        // Every bar (including the wrapped bar 0 on iterations 2 & 3) triggers at its exact sample position
        for (int i = 1; i < 6; ++i)
        {
            const double expected = i * framesPerBar;
            CHECK(hits[static_cast<std::size_t>(i)] == Approx(expected).margin(2.0));
        }
        CHECK(seq.isPlaying());
    }

    // 2. Ranged Song wrap [4.0, 8.0): render 3 iterations of bar 1
    {
        Sequencer seq;
        seq.publish(project, 1);
        seq.setSongMode(true);
        seq.setLoopRange(4.0, 8.0);
        seq.seek(4.0, true);
        seq.togglePlay();

        const int totalFrames = static_cast<int>(std::ceil(framesPerBar * 3.0)) - 2000;
        const auto hits = countPulsesAcross(seq, totalFrames);
        REQUIRE(hits.size() == 3);
        CHECK(hits[0] == 0);
        CHECK(hits[1] == Approx(framesPerBar).margin(2.0));
        CHECK(hits[2] == Approx(2.0 * framesPerBar).margin(2.0));
        CHECK(seq.isPlaying());
    }
}

TEST_CASE("Sampler and AudioClip stop/play never leak audio from paused position")
{
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0; // 24000 frames/beat
    constexpr int blockSize = 512;

    auto renderWithGarbage = [&](Sequencer& seq, int totalFrames, LiveMidi* live)
    {
        juce::AudioBuffer<float> out(2, totalFrames);
        juce::AudioBuffer<float> block(2, blockSize);
        for (int pos = 0; pos < totalFrames; pos += blockSize)
        {
            const int n = std::min(blockSize, totalFrames - pos);
            std::fill_n(block.getWritePointer(0), n, 0.77f);
            std::fill_n(block.getWritePointer(1), n, -0.77f);
            seq.render(block.getArrayOfWritePointers(), 2, n, sr, live);
            out.copyFrom(0, pos, block, 0, 0, n);
            out.copyFrom(1, pos, block, 1, 0, n);
        }
        return out;
    };

    auto makeToneSample = [&](double freqHz, int numFrames)
    {
        auto s = std::make_shared<Sample>();
        s->sampleRate = sr;
        s->audio.setSize(2, numFrames);
        for (int i = 0; i < numFrames; ++i)
        {
            const float v = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freqHz * i / sr));
            s->audio.setSample(0, i, v);
            s->audio.setSample(1, i, v);
        }
        return s;
    };

    SECTION("Sampler with long ADSR release, loop points, filter, and declick")
    {
        Project project;
        project.bpm = bpm;
        // Channel 0: 220 Hz triggered at beat 0..2; Channel 1: 880 Hz triggered at beat 4..8
        project.addChannel("Low", {}, makeToneSample(220.0, 48000));
        project.addChannel("High", {}, makeToneSample(880.0, 48000));
        for (auto& ch : project.channels)
        {
            ch.mix = { 1.0f, 0.0f, false };
            ch.destination = 0;
            ch.sampler.useLoopPoints = true;
            ch.sampler.loopStart = 0.0f;
            ch.sampler.loopEnd = 1.0f;
            ch.sampler.declickMode = DeclickMode::smoothBleeding;
            ch.sampler.instrument.volume.env.enabled = true;
            ch.sampler.instrument.volume.env.attackMs = 0.0f;
            ch.sampler.instrument.volume.env.decayMs = 0.0f;
            ch.sampler.instrument.volume.env.sustain = 1.0f;
            ch.sampler.instrument.volume.env.releaseMs = 2000.0f;
            ch.sampler.instrument.filterEnabled = true;
            ch.sampler.instrument.filterCutoff = 0.7f;
            ch.sampler.instrument.filterResonance = 0.5f;
        }
        auto& pat = project.patterns.front().data;
        REQUIRE(pat.setBars(2)); // 8 beats
        pat.addNote(0, { 60, 0, 2 * ticksPerBeat, 0.9f });
        pat.addNote(1, { 60, 4 * ticksPerBeat, 4 * ticksPerBeat, 0.9f });
        project.clips = { { 1, 0, 0, 1 } };

        for (const bool songMode : { false, true })
        {
            for (const bool waitWhileStopped : { false, true })
            {
                CAPTURE(songMode, waitWhileStopped);
                auto seq = std::make_unique<Sequencer>();
                auto live = std::make_unique<LiveMidi>();
                seq->publish(project, 1);
                seq->setSongMode(songMode);
                seq->togglePlay();

                // Play to beat 5.5 (ch 1 880 Hz is loud, ch 0 220 Hz is in release tail)
                const auto played = renderWithGarbage(*seq, static_cast<int>(5.5 * 24000), live.get());
                REQUIRE(played.getMagnitude(0, 4 * 24000, 24000) > 0.1f);

                seq->stop();
                if (waitWhileStopped)
                {
                    const auto stopped = renderWithGarbage(*seq, static_cast<int>(3.0 * sr), live.get());
                    CHECK(stopped.getMagnitude(0, 0, stopped.getNumSamples()) == 0.0f);
                }
                seq->togglePlay();

                // Measure high-frequency energy in first 4096 frames. Verify exact match to fresh start!
                const auto resumed = renderWithGarbage(*seq, 4096, live.get());
                auto fresh = std::make_unique<Sequencer>();
                auto freshLive = std::make_unique<LiveMidi>();
                fresh->publish(project, 1);
                fresh->setSongMode(songMode);
                fresh->togglePlay();
                const auto expected = renderWithGarbage(*fresh, 4096, freshLive.get());
                float maxDiff = 0.0f;
                for (int i = 0; i < 4096; ++i)
                    maxDiff = std::max(maxDiff, std::abs(resumed.getSample(0, i) - expected.getSample(0, i)));
                CHECK(maxDiff < 1.0e-5f);
            }
        }
    }

    SECTION("Playlist AudioClip (StreamSource and samplerSample) strictly matches fresh start after stop/play")
    {
        const juce::TemporaryFile wavFile(".wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> fos(wavFile.getFile().createOutputStream());
            REQUIRE(fos != nullptr);
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(fos.get(), sr, 2, 16, {}, 0));
            REQUIRE(writer != nullptr);
            fos.release();
            const int total = static_cast<int>(8 * 24000); // 8 beats
            juce::AudioBuffer<float> buf(2, total);
            for (int i = 0; i < total; ++i)
            {
                const double beatPos = static_cast<double>(i) / 24000.0;
                const float v = beatPos < 2.0
                    ? 0.0f
                    : 0.6f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 880.0 * i / sr));
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
            REQUIRE(writer->writeFromAudioSampleBuffer(buf, 0, total));
        }

        auto stream = StreamSource::open(wavFile.getFile(), false);
        REQUIRE(stream != nullptr);

        for (const bool withSampler : { false, true })
        {
            for (const bool waitWhileStopped : { false, true })
            {
                CAPTURE(withSampler, waitWhileStopped);
                Project project;
                project.bpm = bpm;
                AudioAsset asset;
                asset.id = 1;
                asset.file = wavFile.getFile();
                asset.sampleRate = sr;
                asset.frames = stream->length();
                asset.stream = stream;
                if (withSampler)
                {
                    auto sample = makeToneSample(880.0, static_cast<int>(8 * 24000));
                    for (int i = 0; i < 2 * 24000; ++i)
                    {
                        sample->audio.setSample(0, i, 0.0f);
                        sample->audio.setSample(1, i, 0.0f);
                    }
                    const auto idx = project.addChannel("ClipSampler", wavFile.getFile(), sample);
                    auto& ch = project.channels[static_cast<std::size_t>(idx)];
                    ch.mix = { 1.0f, 0.0f, false };
                    ch.destination = 0;
                    ch.sampler.instrument.volume.env.enabled = true;
                    ch.sampler.instrument.volume.env.releaseMs = 2000.0f;
                    ch.sampler.instrument.filterEnabled = true;
                    ch.sampler.instrument.filterCutoff = 0.6f;
                    ch.sampler.instrument.filterResonance = 0.6f;
                }
                project.assets.push_back(asset);
                Clip clip;
                clip.id = 1;
                clip.assetId = 1;
                clip.start = 0;
                clip.sourceStart = 0;
                clip.sourceLength = asset.frames;
                clip.destination = 0;
                project.clips.push_back(clip);

                auto seq = std::make_unique<Sequencer>();
                auto live = std::make_unique<LiveMidi>();
                seq->publish(project, 1);
                seq->setSongMode(true);
                seq->togglePlay();

                // Play into beat 5.0 (880 Hz loud)
                const auto played = renderWithGarbage(*seq, static_cast<int>(5.0 * 24000), live.get());
                REQUIRE(played.getMagnitude(0, 3 * 24000, 24000) > 0.1f);

                seq->stop();
                if (waitWhileStopped)
                {
                    const auto stopped = renderWithGarbage(*seq, static_cast<int>(3.0 * sr), live.get());
                    CHECK(stopped.getMagnitude(0, 0, stopped.getNumSamples()) == 0.0f);
                }
                seq->togglePlay();

                // Beats 0.0..1.0 (24000 frames) are strictly silent in the WAV
                const auto resumed = renderWithGarbage(*seq, 24000, live.get());
                CHECK(resumed.getMagnitude(0, 0, 24000) == 0.0f);
                CHECK(resumed.getMagnitude(1, 0, 24000) == 0.0f);
            }
        }
    }
}

TEST_CASE("Sequencer channelMeter and laneMeter track playback, ignore muted/stopped state, and decay ~140ms")
{
    constexpr double sr = 1000.0;
    constexpr double bpm = 120.0; // 500 frames per beat

    Project project;
    project.bpm = bpm;
    auto pulse = std::make_shared<Sample>();
    pulse->sampleRate = sr;
    pulse->audio.setSize(1, 1);
    pulse->audio.setSample(0, 0, 0.5f);
    project.addChannel("Kick", {}, pulse);
    project.addChannel("MutedHat", {}, pulse);
    project.channels[0].mix = { 1.0f, 0.0f, false };
    project.channels[1].mix = { 1.0f, 0.0f, true };

    auto& pat = project.patterns.front().data;
    pat.getChannels()[0].steps[0] = true; // beat 0.0
    pat.getChannels()[1].steps[0] = true; // beat 0.0 (muted)
    project.clips = { { 1, 2, 0, 1 } };   // lane 2

    Sequencer seq;
    seq.publish(project, 1);
    seq.setSongMode(true);

    // Out-of-bounds indices always return 0.0f
    CHECK(seq.channelMeter(-1) == 0.0f);
    CHECK(seq.channelMeter(maxChannels) == 0.0f);
    CHECK(seq.laneMeter(-1) == 0.0f);
    CHECK(seq.laneMeter(maxLanes) == 0.0f);

    // Stopped state keeps meters strictly at 0.0f even after rendering
    juce::AudioBuffer<float> buf(2, 16);
    seq.render(buf.getArrayOfWritePointers(), 2, 16, sr);
    CHECK(seq.channelMeter(0) == 0.0f);
    CHECK(seq.laneMeter(2) == 0.0f);

    // Song-mode playback triggers channel 0 and lane 2, while muted channel 1 stays 0.0f
    seq.togglePlay();
    juce::AudioBuffer<float> triggerBuf(2, 1);
    seq.render(triggerBuf.getArrayOfWritePointers(), 2, 1, sr);
    const float chPeak = seq.channelMeter(0);
    const float lanePeak = seq.laneMeter(2);
    CHECK(chPeak > 0.2f);
    CHECK(lanePeak > 0.2f);
    CHECK(seq.channelMeter(1) == 0.0f);
    CHECK(seq.laneMeter(0) == 0.0f);
    CHECK(seq.laneMeter(1) == 0.0f);

    // Exponential decay ~140ms during play (140 silent frames at 1000 Hz -> exp(-1) ~ 0.368)
    juce::AudioBuffer<float> silenceBuf(2, 140);
    seq.render(silenceBuf.getArrayOfWritePointers(), 2, 140, sr);
    const float expectedRatio = std::exp(-1.0f);
    CHECK((seq.channelMeter(0) / chPeak) == Approx(expectedRatio).margin(0.05f));
    CHECK((seq.laneMeter(2) / lanePeak) == Approx(expectedRatio).margin(0.05f));

    // Stopping drops both meters immediately to 0.0f on the next render block
    seq.stop();
    seq.render(buf.getArrayOfWritePointers(), 2, 16, sr);
    CHECK(seq.channelMeter(0) == 0.0f);
    CHECK(seq.laneMeter(2) == 0.0f);
}

TEST_CASE("Sequencer meters remain strictly zero while stopped even with live MIDI input")
{
    auto project = oneShot();
    project.patterns.front().data.getChannels().front().steps[0] = true;

    Sequencer seq;
    LiveMidi live;
    seq.publish(project, 1);
    live.preview(project.channels.front().id, 60, 127);

    juce::AudioBuffer<float> buf(2, 16);
    seq.render(buf.getArrayOfWritePointers(), 2, 16, 100.0, &live);
    CHECK(seq.channelMeter(0) == 0.0f);
    CHECK(seq.laneMeter(0) == 0.0f);
}

TEST_CASE("Sequencer laneMeter tracks Song-mode AudioClip playback on its lane")
{
    constexpr double sr = 8000.0;
    const juce::TemporaryFile wavFile(".wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> fos(wavFile.getFile().createOutputStream());
        REQUIRE(fos != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(fos.get(), sr, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        fos.release();
        juce::AudioBuffer<float> audio(2, 800);
        audio.clear();
        for (int i = 0; i < 800; ++i)
        {
            audio.setSample(0, i, 0.5f);
            audio.setSample(1, i, 0.5f);
        }
        REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, 800));
    }

    auto stream = StreamSource::open(wavFile.getFile(), false);
    REQUIRE(stream != nullptr);

    Project project;
    project.bpm = 120.0;
    AudioAsset asset;
    asset.id = 1;
    asset.file = wavFile.getFile();
    asset.sampleRate = sr;
    asset.frames = stream->length();
    asset.stream = stream;
    project.assets.push_back(asset);

    Clip clip;
    clip.id = 1;
    clip.lane = 3;
    clip.assetId = 1;
    clip.start = 0;
    clip.sourceStart = 0;
    clip.sourceLength = asset.frames;
    clip.destination = 0;
    project.clips.push_back(clip);

    Sequencer seq;
    seq.publish(project, 1);
    seq.setSongMode(true);
    seq.togglePlay();

    juce::AudioBuffer<float> buf(2, 64);
    seq.render(buf.getArrayOfWritePointers(), 2, 64, sr);
    CHECK(seq.laneMeter(3) > 0.25f);
    CHECK(seq.laneMeter(0) == 0.0f);

    seq.stop();
    seq.render(buf.getArrayOfWritePointers(), 2, 64, sr);
    CHECK(seq.laneMeter(3) == 0.0f);
}
