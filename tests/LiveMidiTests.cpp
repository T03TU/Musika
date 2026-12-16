// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "engine/Sequencer.h"
#include "ui/PatternRecording.h"
#include "ui/StepEntry.h"
#include "ui/TypingPiano.h"

using namespace musika::engine;
using namespace musika::ui;

namespace
{
LiveMidiEvent note(unsigned source, int key, int pitch, int velocity)
{
    return { LiveMidiEvent::Kind::note, source, 1, key, pitch, velocity };
}

juce::AudioBuffer<float> renderLive(Sequencer& sequencer, LiveMidi& midi)
{
    juce::AudioBuffer<float> result(2, 40);
    sequencer.render(result.getArrayOfWritePointers(), 2, 40, 4000, &midi);
    return result;
}
}

TEST_CASE("Rescanning preserves a saved MIDI input when its device is disconnected")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    const juce::String identifier = "musika-test-disconnected-input";
    midi.restoreEnabled({ identifier });
    midi.refreshDevices();
    const auto inputs = midi.inputStatuses();
    const auto saved = std::find_if(inputs.begin(), inputs.end(),
        [&](const auto& input) { return input.identifier == identifier; });
    REQUIRE(saved != inputs.end());
    CHECK(saved->state == LiveMidi::InputStatus::State::disconnected);
    CHECK(saved->isEnabled());
    CHECK(saved->notesReceived == 0);

    midi.setEnabled(identifier, false);
    const auto remaining = midi.inputStatuses();
    CHECK(std::none_of(remaining.begin(), remaining.end(),
        [&](const auto& input) { return input.identifier == identifier; }));
}

TEST_CASE("Typing piano resolves the chromatic layout, triads, pads and pitch bounds")
{
    const auto mapped = [](int code)
    {
        return *std::find_if(typingPianoKeys.begin(), typingPianoKeys.end(), [=](const auto& key) { return key.code == code; });
    };
    const auto chromatic = midiScales[0].mask;
    const auto major = midiScales[1].mask;
    CHECK(typingPitches(mapped('Z'), 4, TypingLayout::chromatic, 0, chromatic, false)[0] == 60);
    CHECK(typingPitches(mapped('Q'), 4, TypingLayout::chromatic, 0, chromatic, false)[0] == 72);
    CHECK(typingPitches(mapped('S'), 4, TypingLayout::chromatic, 0, major, true)[0] == 60);
    CHECK(typingPitches(mapped('Z'), 4, TypingLayout::minorTriads, 2, major, true)
          == std::array<int, 3> { 62, 65, 69 });
    CHECK(typingPitches(mapped('4'), 2, TypingLayout::pads, 11, major, true)[0] == 39);
    CHECK(typingPitches(mapped(']'), 8, TypingLayout::chromatic, 0, major, false)[0] == -1);
}

TEST_CASE("Live input renders while stopped and releases the voice on its original instrument")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    Project project;
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 4000;
    sample->audio.setSize(1, 256);
    for (int i = 0; i < sample->audio.getNumSamples(); ++i)
        sample->audio.setSample(0, i, 0.15f);
    project.addChannel("Right", {}, sample);
    project.addChannel("Left", {}, sample);
    project.channels[0].mix.pan = 1.0f;
    project.channels[1].mix.pan = -1.0f;
    Sequencer sequencer;
    sequencer.publish(project, 1);
    midi.setTarget(project.channels[0].id);
    midi.submit(note(2, 60, 60, 100));
    auto sounding = renderLive(sequencer, midi);
    CHECK(sounding.getMagnitude(0, 0, 40) == 0.0f);
    CHECK(sounding.getMagnitude(1, 0, 40) > 0.0f);
    CHECK(sequencer.position() == 0.0);
    midi.setTarget(project.channels[1].id);
    midi.submit(note(3, 60, 60, 100));
    midi.submit(note(2, 60, 0, 0));
    renderLive(sequencer, midi);
    sounding = renderLive(sequencer, midi);
    CHECK(sounding.getMagnitude(0, 0, 40) > 0.0f);
    CHECK(sounding.getMagnitude(1, 0, 40) == 0.0f);
    midi.submit({ LiveMidiEvent::Kind::releaseSource, 3 });
    renderLive(sequencer, midi);
    CHECK(renderLive(sequencer, midi).getMagnitude(0, 0, 40) == 0.0f);
}

TEST_CASE("Hardware routing and scale transforms retain the original press identity")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    midi.setTarget(3);
    midi.setRoutes({ { "keys", 1, 4 }, { "keys", 0, 5 } });
    midi.setPitchScale(0, midiScales[1].mask);
    midi.submit(note(2, 61, 61, 100), "keys");
    midi.submit(note(2, 61, 61, 0), "keys");
    LiveMidiEvent event, release;
    REQUIRE(midi.readAudio(event));
    REQUIRE(midi.readAudio(release));
    CHECK(event.target == 4);
    CHECK(event.pitch == 60);
    CHECK(event.sameKey(release));
    auto onAnotherChannel = note(2, 62, 62, 100);
    onAnotherChannel.channel = 2;
    midi.submit(onAnotherChannel, "keys");
    REQUIRE(midi.readAudio(event));
    CHECK(event.target == 5);
    midi.submit(note(LiveMidiEvent::keyboard, 0, 60, 100));
    REQUIRE(midi.readAudio(event));
    CHECK(event.target == 3);
}

TEST_CASE("Releasing a live pitch preserves a sequenced sampler note at the same pitch")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    Project project;
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 4000;
    sample->audio.setSize(1, 512);
    for (int i = 0; i < sample->audio.getNumSamples(); ++i)
        sample->audio.setSample(0, i, 0.25f);
    project.addChannel("Sampler", {}, sample);
    project.patterns.front().data.addNote(0, { 60, 0, ticksPerBeat });
    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    midi.setTarget(project.channels.front().id);
    midi.submit(note(2, 60, 60, 127));
    const auto layered = renderLive(sequencer, midi).getMagnitude(0, 0, 40);
    midi.submit(note(2, 60, 0, 0));
    renderLive(sequencer, midi);
    const auto scheduled = renderLive(sequencer, midi).getMagnitude(0, 0, 40);
    CHECK(scheduled > 0.0f);
    CHECK(scheduled < layered);
}

TEST_CASE("Overflow invalidates pending MIDI events in both consumers")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    for (int i = 0; i < 2049; ++i)
        midi.submit(note(2, 60, 60, 100));
    LiveMidiEvent event;
    REQUIRE(midi.readAudio(event));
    CHECK(event.kind == LiveMidiEvent::Kind::reset);
    CHECK_FALSE(midi.readAudio(event));
    REQUIRE(midi.readEditor(event));
    CHECK(event.kind == LiveMidiEvent::Kind::reset);
    CHECK_FALSE(midi.readEditor(event));
    midi.submit(note(2, 61, 61, 100));
    REQUIRE(midi.readAudio(event));
    CHECK(event.pitch == 61);
}

TEST_CASE("Step entry commits held chords, ties, rests and backtracking on the grid")
{
    StepEntry entry;
    entry.seek(1, 1, ticksPerBar);
    CHECK(entry.position() == 0);
    entry.forward();
    CHECK(entry.position() == ticksPerStep);
    entry.backward();
    CHECK(entry.position() == 0);
    CHECK(entry.input(note(1, 1, 60, 100)).empty());
    CHECK(entry.input(note(1, 2, 64, 95)).empty());
    CHECK(entry.input(note(1, 2, 0, 0)).empty());
    entry.forward();
    const auto group = entry.input(note(1, 1, 0, 0));
    REQUIRE(group.size() == 2);
    CHECK(group[0].duration == 2 * ticksPerStep);
    CHECK(group[1].duration == ticksPerStep);
    CHECK(entry.position() == 2 * ticksPerStep);
    entry.seek(ticksPerBar, ticksPerStep, ticksPerBar);
    CHECK(entry.input(note(1, 1, 60, 100)).empty());
    CHECK(entry.pending().empty());
}

TEST_CASE("Pattern takes split held notes across loops and quantize legal onsets")
{
    PatternRecording take(1, 2, ticksPerBar, ticksPerStep);
    auto press = note(1, 3, 64, 90);
    press.target = 2;
    take.input({ press, 1, 3.8 });
    take.finish(4.2);
    REQUIRE(take.notes.size() == 2);
    CHECK(take.notes[0].start == ticksPerBar - ticksPerStep);
    CHECK(take.notes[0].duration == 192);
    CHECK(take.notes[1].start == 0);
    CHECK(take.notes[1].duration == 192);
}

TEST_CASE("The audio transport supplies Pattern recording timestamps")
{
    juce::ScopedJuceInitialiser_GUI juce;
    LiveMidi midi;
    Project project;
    project.addChannel("Synth", {}, makeTone());
    project.channels.front().instrument.kind = ProcessorKind::tone;
    Sequencer sequencer;
    sequencer.publish(project, 1);
    midi.setTarget(project.channels.front().id);
    midi.setRecordingTake(9);
    midi.submit(note(2, 60, 60, 100));
    renderLive(sequencer, midi);
    LiveMidi::RecordedEvent event;
    CHECK_FALSE(midi.readRecorded(event));
    sequencer.togglePlay();
    midi.submit(note(2, 61, 61, 100));
    renderLive(sequencer, midi);
    REQUIRE(midi.readRecorded(event));
    CHECK(event.take == 9);
    CHECK(event.input.pitch == 61);
    CHECK(event.beat == 0.0);
    for (int i = 0; i < 200; ++i)
        renderLive(sequencer, midi);
    midi.submit(note(2, 61, 61, 0));
    renderLive(sequencer, midi);
    REQUIRE(midi.readRecorded(event));
    CHECK(event.beat > 4.0);
    CHECK(midi.recordedThrough() >= event.beat);
}
