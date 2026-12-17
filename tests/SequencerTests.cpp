// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "engine/Sequencer.h"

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
