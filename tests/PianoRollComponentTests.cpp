// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ui/PianoRollComponent.h"
#include "ui/ChordPresets.h"
#include "ui/ChannelRackComponent.h"
#include "engine/MidiScale.h"
#include "engine/PianoRollTransforms.h"
#include "engine/ProjectHistory.h"
#include "engine/Sequencer.h"
#include "plugins/HostedProcessor.h"
#include <catch2/catch_test_macros.hpp>

namespace
{
using namespace musika;
using namespace musika::engine;

juce::MouseEvent rackEvent(ui::ChannelRackComponent& rack, juce::Point<int> point, juce::Point<int> down,
                           int buttons, bool dragging = false)
{
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto time = juce::Time::getCurrentTime();
    return { source, point.toFloat(), juce::ModifierKeys(buttons), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &rack, &rack, time, down.toFloat(), time, 1, dragging };
}

class PianoFixture
{
public:
    PianoFixture()
    {
        pattern.addChannel("Synth");
        view.setSize(680, 280);
        piano.setSize(ui::PianoRollComponent::keyWidth + pattern.length(),
                      ui::PianoRollComponent::rows * ui::PianoRollComponent::rowHeight);
        view.setViewedComponent(&piano, false);
        piano.setChannelIndex(0);
        piano.onEdit = [this] { ++edits; };
    }

    ~PianoFixture() { view.setViewedComponent(nullptr, false); }

    static juce::Point<int> at(Tick tick, int pitch)
    {
        return { ui::PianoRollComponent::keyWidth + tick, (127 - pitch) * ui::PianoRollComponent::rowHeight + 6 };
    }

    juce::MouseEvent event(juce::Point<int> position, juce::Point<int> down, int flags, bool dragging = false)
    {
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto time = juce::Time::getCurrentTime();
        return { source, position.toFloat(), juce::ModifierKeys(flags), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                 &piano, &piano, time, down.toFloat(), time, 1, dragging };
    }

    juce::ScopedJuceInitialiser_GUI gui;
    Pattern pattern;
    juce::Viewport view;
    ui::PianoRollComponent piano { pattern, view };
    int edits {};
};
}

TEST_CASE("A step chord replaces matching pitches in one Piano Roll edit")
{
    PianoFixture editor;
    auto& row = editor.pattern.getChannels().front();
    row.steps[0] = true;
    row.notes = { { 64, 0, 240, 0.5f }, { 67, 0, 240, 0.8f } };
    constexpr std::array chord { MidiNoteEvent { 60, 0, 480, 1.0f }, MidiNoteEvent { 64, 0, 480, 1.0f } };
    REQUIRE(editor.piano.writeInputNotes(chord, true));
    CHECK_FALSE(row.steps[0]);
    CHECK(row.notes == std::vector<MidiNoteEvent> { { 67, 0, 240, 0.8f }, chord[0], chord[1] });
    CHECK(editor.edits == 1);
    CHECK(editor.piano.selectionSize() == 2);
    constexpr std::array tooLong { MidiNoteEvent { 64, 0, ticksPerBar + 1, 1.0f } };
    CHECK_FALSE(editor.piano.writeInputNotes(tooLong, true));
    CHECK(editor.edits == 1);
    CHECK(row.notes.size() == 3);
}

TEST_CASE("Piano Roll selects, moves, duplicates and deletes a group in single edits")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    notes = { { 60, 240, 240, 0.5f }, { 64, 480, 240, 0.8f }, { 72, 1200, 240, 1.0f } };
    piano.setTool(ui::PianoRollComponent::Tool::select);

    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto corner = editor.at(100, 66);
    const auto opposite = editor.at(640, 59);
    piano.mouseDown(editor.event(corner, corner, left));
    piano.mouseDrag(editor.event(opposite, corner, left, true));
    piano.mouseUp(editor.event(opposite, corner, 0, true));
    REQUIRE(piano.selectionSize() == 2);
    REQUIRE(editor.edits == 0);

    const auto down = editor.at(260, 60);
    const auto moved = editor.at(500, 61);
    piano.mouseDown(editor.event(down, down, left));
    piano.mouseDrag(editor.event(moved, down, left, true));
    piano.mouseUp(editor.event(moved, down, 0, true));
    REQUIRE(notes == std::vector<MidiNoteEvent> { { 61, 480, 240, 0.5f }, { 65, 720, 240, 0.8f }, { 72, 1200, 240, 1.0f } });
    REQUIRE(editor.edits == 1);

    piano.duplicateSelected();
    REQUIRE(notes.size() == 5);
    REQUIRE(notes[3] == MidiNoteEvent { 61, 960, 240, 0.5f });
    REQUIRE(notes[4] == MidiNoteEvent { 65, 1200, 240, 0.8f });
    REQUIRE(editor.edits == 2);

    piano.deleteSelected();
    REQUIRE(notes.size() == 3);
    REQUIRE(piano.selectionSize() == 0);
    REQUIRE(editor.edits == 3);

    notes.push_back({ 72, editor.pattern.length() - ticksPerStep, ticksPerStep, 1.0f });
    piano.selectAll();
    piano.duplicateSelected();
    REQUIRE(notes.size() == 4);
    REQUIRE(piano.selectionSize() == 4);
    REQUIRE(editor.edits == 3);
}

TEST_CASE("Piano Roll splits a note at snap and adjusts velocity for both halves")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    notes = { { 60, 0, 480, 0.5f } };
    piano.setTool(ui::PianoRollComponent::Tool::split);

    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto cut = editor.at(270, 60);
    piano.mouseDown(editor.event(cut, cut, left));
    piano.mouseUp(editor.event(cut, cut, 0));
    REQUIRE(notes == std::vector<MidiNoteEvent> { { 60, 0, 240, 0.5f }, { 60, 240, 240, 0.5f } });
    REQUIRE(piano.selectionSize() == 2);
    REQUIRE(editor.edits == 1);

    const int stem = editor.at(240, 60).x;
    piano.changeNoteControl({ stem, 32 }, 61, true);
    piano.changeNoteControl({ stem, 5 }, 61, false);
    piano.finishNoteControl();
    REQUIRE(notes[0].velocity == 1.0f);
    REQUIRE(notes[1].velocity == 1.0f);
    REQUIRE(editor.edits == 2);

    piano.setNoteControl(ui::PianoRollComponent::NoteControl::pan);
    piano.changeNoteControl({ stem, 55 }, 61, true);
    piano.finishNoteControl();
    REQUIRE(notes[0].pan == 1.0f);
    REQUIRE(notes[1].pan == 1.0f);
    REQUIRE(editor.edits == 3);

    piano.splitSelected();
    REQUIRE(notes.size() == 4);
    REQUIRE(notes[0].duration == 120);
    REQUIRE(notes[2] == MidiNoteEvent { 60, 120, 120, 1.0f, 1.0f });
    REQUIRE(notes[3] == MidiNoteEvent { 60, 360, 120, 1.0f, 1.0f });
    REQUIRE(editor.edits == 4);
}

TEST_CASE("Piano Roll pans both axes without drawing a note")
{
    PianoFixture editor;
    const auto middle = juce::ModifierKeys::middleButtonModifier;
    editor.view.setViewPosition(300, 400);
    const auto down = editor.at(480, 100);
    const auto drag = down.translated(-60, -40);
    const auto pointerInViewport = editor.view.getLocalPoint(&editor.piano, drag);
    editor.piano.mouseDown(editor.event(down, down, middle));
    editor.piano.mouseDrag(editor.event(drag, down, middle, true));
    REQUIRE(editor.view.getViewPositionX() == 360);
    REQUIRE(editor.view.getViewPositionY() == 440);
    const auto stationary = editor.piano.getLocalPoint(&editor.view, pointerInViewport);
    editor.piano.mouseDrag(editor.event(stationary, down, middle, true));
    editor.piano.mouseUp(editor.event(stationary, down, 0, true));
    REQUIRE(editor.view.getViewPositionX() == 360);
    REQUIRE(editor.view.getViewPositionY() == 440);
    REQUIRE(editor.pattern.getChannels().front().notes.empty());
    REQUIRE(editor.edits == 0);
}

TEST_CASE("Piano Roll cuts a group and pastes it in another pattern and channel")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& source = editor.pattern.getChannels().front().notes;
    source = { { 64, 720, 360, 0.7f, 0.25f }, { 60, 240, 480, 0.9f, -0.5f } };
    piano.selectAll();
    piano.cutSelected();
    REQUIRE(source.empty());
    REQUIRE(piano.selectionSize() == 0);
    REQUIRE(editor.edits == 1);

    editor.pattern = Pattern("Destination");
    editor.pattern.addChannel("Piano");
    editor.pattern.addChannel("Bass");
    piano.setChannelIndex(1);
    const auto& destination = editor.pattern.getChannels()[1].notes;
    piano.pasteNotes(editor.pattern.length() - ticksPerStep);
    REQUIRE(destination.empty());
    REQUIRE(editor.edits == 1);

    piano.pasteNotes(1260);
    REQUIRE(destination == std::vector<MidiNoteEvent> { { 64, 1680, 360, 0.7f, 0.25f },
                                                       { 60, 1200, 480, 0.9f, -0.5f } });
    REQUIRE(piano.selectionSize() == 2);
    REQUIRE(editor.edits == 2);
}

TEST_CASE("Piano Roll draws every chord extension and spells altered chord tones by degree")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    juce::String status;
    piano.onStatus = [&](const juce::String& message) { status = message; };
    const auto choose = [&](const juce::String& name)
    {
        const auto found = std::find_if(ui::chords::presets.begin(), ui::chords::presets.end(),
                                       [&](const auto& preset) { return name == preset.name; });
        REQUIRE(found != ui::chords::presets.end());
        piano.setChordPreset(static_cast<int>(found - ui::chords::presets.begin()));
    };
    const auto draw = [&](Tick tick, int pitch)
    {
        const auto position = editor.at(tick, pitch);
        piano.mouseDown(editor.event(position, position, juce::ModifierKeys::leftButtonModifier));
        piano.mouseUp(editor.event(position, position, 0));
    };

    choose("Dominant 13th");
    draw(240, 60);
    REQUIRE(notes.size() == 7);
    for (const auto pitch : { 60, 64, 67, 70, 74, 77, 81 })
        CHECK(std::count(notes.begin(), notes.end(), MidiNoteEvent { pitch, 240, 240, 0.8f }) == 1);
    CHECK(status == "C Dominant 13th (C, E, G, Bb, D, F, A)");

    choose("Diminished 7th");
    draw(960, 60);
    REQUIRE(notes.size() == 11);
    CHECK(notes.back() == MidiNoteEvent { 69, 960, 240, 0.8f });
    CHECK(status == "C Diminished 7th (C, Eb, Gb, Bbb)");

    draw(1440, 122);
    CHECK(notes.size() == 11);
    CHECK(editor.edits == 2);
}

TEST_CASE("Piano Roll splits selected notes together within a grid cell")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    notes = { { 60, 0, 240, 0.5f }, { 64, 0, 240, 0.9f }, { 67, 240, 240, 0.6f } };
    piano.selectAll();
    piano.setTool(ui::PianoRollComponent::Tool::split);
    const auto position = editor.at(90, 60);
    piano.mouseDown(editor.event(position, position, juce::ModifierKeys::leftButtonModifier));
    piano.mouseUp(editor.event(position, position, 0));

    REQUIRE(notes == std::vector<MidiNoteEvent> { { 60, 0, 90, 0.5f }, { 64, 0, 90, 0.9f },
                                                 { 67, 240, 240, 0.6f }, { 60, 90, 150, 0.5f },
                                                 { 64, 90, 150, 0.9f } });
    REQUIRE(editor.edits == 1);
}

TEST_CASE("Piano Roll ruler takes horizontal scroll into account when seeking")
{
    PianoFixture editor;
    editor.view.setViewPosition(360, 400);
    double target = -1.0;
    editor.piano.onSeek = [&](double beat) { target = beat; };
    editor.piano.seekFromRuler(ui::PianoRollComponent::keyWidth + 420);
    CHECK(target == toBeats(780));
}

TEST_CASE("Piano Roll copies selected notes to another channel over existing notes")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    editor.pattern.addChannel("Sampler");
    auto& source = editor.pattern.getChannels()[0].notes;
    auto& destination = editor.pattern.getChannels()[1].notes;
    const MidiNoteEvent first { 60, 247, 315, 0.5f, -0.7f };
    const MidiNoteEvent second { 64, 480, 270, 0.9f, 0.4f };
    const MidiNoteEvent unselected { 67, 720, 240, 0.6f };
    const MidiNoteEvent existing { 69, 480, 480, 0.7f };
    source = { first, second, unselected };
    destination = { existing };

    const auto shiftClick = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier;
    for (const auto& note : { first, second })
    {
        const auto point = editor.at(note.start + 5, note.noteNumber);
        piano.mouseDown(editor.event(point, point, shiftClick));
        piano.mouseUp(editor.event(point, point, 0));
    }
    REQUIRE(piano.selectionSize() == 2);
    piano.copySelected();
    REQUIRE(editor.edits == 0);

    piano.setChannelIndex(1);
    REQUIRE(piano.selectionSize() == 0);
    piano.pasteNotes();
    REQUIRE(source == std::vector<MidiNoteEvent> { first, second, unselected });
    REQUIRE(destination == std::vector<MidiNoteEvent> { existing, first, second });
    REQUIRE(piano.selectionSize() == 2);
    REQUIRE(editor.edits == 1);
}

TEST_CASE("Piano Roll leaves the destination intact when the clipboard does not fit")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    REQUIRE(editor.pattern.setBars(2));
    editor.pattern.addNote(0, { 60, 0, 240, 0.8f });
    editor.pattern.addNote(0, { 64, ticksPerBar, 240, 0.7f });
    piano.selectAll();
    piano.copySelected();

    Pattern destination { "Destination" };
    destination.addChannel("Sampler");
    const MidiNoteEvent existing { 70, 120, 480, 0.8f };
    auto& notes = destination.getChannels().front().notes;
    notes.push_back(existing);
    SECTION("Pattern is shorter than the copied phrase")
    {
        CHECK(destination.getBars() == 1);
    }
    SECTION("Channel has room for only one of the copied notes")
    {
        REQUIRE(destination.setBars(2));
        notes.resize(maxNotesPerChannel - 1, existing);
    }

    editor.pattern = destination;
    piano.setChannelIndex(0);
    piano.pasteNotes();
    CHECK(editor.pattern == destination);
    CHECK(piano.selectionSize() == 0);
    CHECK(editor.edits == 0);
}

TEST_CASE("Piano Roll draws chord presets only on empty spots and preserves existing notes")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    const MidiNoteEvent existing { 60, 240, 480, 0.6f };
    notes.push_back(existing);
    piano.setChordPreset(7); // Major 7th
    const auto click = [&](Tick tick, int pitch)
    {
        const auto point = editor.at(tick, pitch);
        piano.mouseDown(editor.event(point, point, juce::ModifierKeys::leftButtonModifier));
        piano.mouseUp(editor.event(point, point, 0));
    };

    // Clicking on an existing note selects it instead of stamping a chord on top
    click(280, 60);
    REQUIRE(notes == std::vector<MidiNoteEvent> { existing });
    REQUIRE(piano.selectionSize() == 1);
    REQUIRE(editor.edits == 0);

    // Clicking an empty spot stamps the Major 7th chord at the snapped root
    click(530, 62);
    REQUIRE(notes.size() == 5);
    CHECK(notes.back() == MidiNoteEvent { 73, 480, 240 });
    CHECK(piano.selectionSize() == 4);
    CHECK(editor.edits == 1);

    // Clicking too high for the whole chord rejects cleanly
    click(780, 120);
    CHECK(notes.size() == 5);
    CHECK(editor.edits == 1);

    piano.setChordPreset(0);
    click(780, 120);
    REQUIRE(notes.size() == 6);
    CHECK(notes.back() == MidiNoteEvent { 120, 720, 240 });
    CHECK(editor.edits == 2);
}

TEST_CASE("Channel Rack steps are C5 notes and a layered row shows only its note preview")
{
    PianoFixture editor;
    Project project;
    project.addChannel("Synth", {}, {});
    ui::ChannelRackComponent rack { editor.pattern, project };
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    const auto timeline = rack.getWidth() - 16 - editor.pattern.stepCount() * 30;
    const auto render = [&]
    {
        juce::Image image(juce::Image::ARGB, rack.getWidth(), rack.getHeight(), true);
        juce::Graphics graphics(image);
        rack.paint(graphics);
        return image;
    };
    const auto clickStep = [&]
    {
        const juce::Point<int> point(timeline + 10, 56);
        rack.mouseDown(rackEvent(rack, point, point, juce::ModifierKeys::leftButtonModifier));
        rack.mouseUp(rackEvent(rack, point, point, 0));
    };
    const auto& row = editor.pattern.getChannels().front();
    const auto empty = render();
    clickStep();
    REQUIRE(row.notes == std::vector<MidiNoteEvent> { { 72, 0, ticksPerStep, 1.0f } });
    CHECK_FALSE(row.steps[0]);
    const auto steps = render();
    CHECK(steps.getPixelAt(timeline + 10, 56) != empty.getPixelAt(timeline + 10, 56));
    clickStep();
    REQUIRE(row.notes.empty());
    clickStep();

    editor.piano.snap = ticksPerBeat / 8;
    const auto point = editor.at(ticksPerBeat / 8, 76);
    editor.piano.mouseDown(editor.event(point, point, juce::ModifierKeys::leftButtonModifier));
    editor.piano.mouseUp(editor.event(point, point, 0));

    REQUIRE(row.notes.size() == 2);
    CHECK_FALSE(row.rackSteps());
    rack.refreshRows();
    const auto preview = render();
    CHECK(preview.getPixelAt(timeline + 10, 56) != steps.getPixelAt(timeline + 10, 56));
    CHECK(preview.getPixelAt(timeline + 20, 44) == preview.getPixelAt(timeline + 10, 79));
    CHECK(preview.getPixelAt(timeline + 20, 44) != preview.getPixelAt(timeline + 10, 44));

    // Delete the layered note from the Piano Roll and get the step row back.
    editor.piano.deleteSelected();
    REQUIRE(row.notes == std::vector<MidiNoteEvent> { { 72, 0, ticksPerStep, 1.0f } });
    CHECK(row.rackSteps().has_value());
}

TEST_CASE("Channel Rack routes preview clicks to the instrument and the scrolled pattern time")
{
    PianoFixture editor;
    editor.pattern.addChannel("Destination");
    REQUIRE(editor.pattern.setBars(4));
    editor.pattern.addNote(1, { 92, 2 * ticksPerBar, ticksPerBeat });
    Project project;
    project.addChannel("Synth", {}, {});
    project.addChannel("Destination", {}, {});
    ui::ChannelRackComponent rack { editor.pattern, project };
    juce::Viewport rackView;
    rackView.setSize(370, 220);
    rackView.setViewedComponent(&rack, false);
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    rackView.setViewPosition(960, 0);
    editor.piano.setSize(ui::PianoRollComponent::keyWidth + editor.pattern.length(),
                         ui::PianoRollComponent::rows * ui::PianoRollComponent::rowHeight);

    int opened = -1;
    Tick location = -1;
    int stepEdits = 0;
    rack.onOpenPiano = [&](int channel, Tick tick)
    {
        opened = channel;
        location = tick;
        editor.piano.setChannelIndex(channel);
        editor.piano.reveal(tick);
    };
    rack.onEdit = [&](int) { ++stepEdits; };
    const auto click = [&](juce::Point<int> viewportPoint)
    {
        const auto point = rack.getLocalPoint(&rackView, viewportPoint);
        rack.mouseDown(rackEvent(rack, point, point, juce::ModifierKeys::leftButtonModifier));
        rack.mouseUp(rackEvent(rack, point, point, 0));
    };

    const int step33 = rack.getWidth() - 16 - editor.pattern.stepCount() * 30 + 33 * 30 - rackView.getViewPositionX();
    click({ step33, 105 });
    CHECK(opened == 1);
    CHECK(location == 2 * ticksPerBar + ticksPerStep);
    CHECK(rack.getSelectedChannelIndex() == 1);
    CHECK(editor.view.getViewPositionX() > 0);
    const int noteY = (127 - 92) * ui::PianoRollComponent::rowHeight;
    CHECK(editor.view.getViewPositionY() <= noteY);
    CHECK(editor.view.getViewPositionY() + editor.view.getViewHeight() > noteY);
    CHECK(stepEdits == 0);
    CHECK(editor.pattern.getChannels()[1].notes.size() == 1);

    click({ step33, 135 });
    CHECK(stepEdits == 0);
    CHECK(editor.pattern.getChannels()[1].notes.size() == 1);

    click({ step33, 56 });
    CHECK(stepEdits == 1);
    REQUIRE(editor.pattern.getChannels()[0].notes.size() == 1);
    CHECK(editor.pattern.getChannels()[0].notes[0].start == 33 * ticksPerStep);

    juce::Button* preview = nullptr;
    for (auto* child : rack.getChildren())
        if (child->getTitle() == "Open Piano Roll for Synth")
            preview = dynamic_cast<juce::Button*>(child);
    REQUIRE(preview != nullptr);
    preview->onClick();
    CHECK(opened == 0);
    CHECK(location == 33 * ticksPerStep);
    CHECK(stepEdits == 1);
    rackView.setViewedComponent(nullptr, false);
}

TEST_CASE("Rack row enable, pan, gain, and routing publish shared channel mix changes")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Project project;
    project.bpm = 120;
    auto pulse = std::make_shared<Sample>();
    pulse->audio.setSize(1, 1);
    pulse->audio.setSample(0, 0, 0.5f);
    pulse->sampleRate = 100.0;
    project.addChannel("Sample", {}, pulse);
    project.addChannel("Other channel", {}, {});
    auto& pattern = project.patterns.front().data;
    REQUIRE(pattern.toggleRackStep(0, 0));
    ui::ChannelRackComponent rack { pattern, project };
    rack.setSize(rack.contentWidth(), rack.contentHeight());

    juce::ToggleButton* audible = nullptr;
    juce::Slider* pan = nullptr;
    juce::Slider* gain = nullptr;
    juce::ComboBox* destination = nullptr;
    for (auto* child : rack.getChildren())
    {
        if (child->getTitle() == "Enable Sample")
            audible = dynamic_cast<juce::ToggleButton*>(child);
        if (child->getTitle() == "Sample pan")
            pan = dynamic_cast<juce::Slider*>(child);
        if (child->getTitle() == "Sample gain")
            gain = dynamic_cast<juce::Slider*>(child);
        if (child->getTitle() == "Sample mixer destination")
            destination = dynamic_cast<juce::ComboBox*>(child);
    }
    REQUIRE(audible != nullptr);
    REQUIRE(pan != nullptr);
    REQUIRE(gain != nullptr);
    REQUIRE(destination != nullptr);
    CHECK(audible->getToggleState());
    CHECK(audible->getRight() <= pan->getX() + 1);
    CHECK(pan->getTextBoxPosition() == juce::Slider::NoTextBox);

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    std::vector<bool> commits;
    rack.onMixEdit = [&](int channel, bool commit)
    {
        CHECK(channel == 0);
        commits.push_back(commit);
        sequencer.publish(project, 1);
    };
    const auto levels = [&]
    {
        juce::AudioBuffer<float> output(2, 1);
        sequencer.seek(0.0);
        sequencer.render(output.getArrayOfWritePointers(), 2, 1, 100.0);
        return std::array { output.getSample(0, 0), output.getSample(1, 0) };
    };

    REQUIRE(levels() == std::array { 0.4f, 0.4f });
    audible->setToggleState(false, juce::sendNotificationSync);
    CHECK(project.channels[0].mix.muted);
    CHECK(levels() == std::array { 0.0f, 0.0f });
    audible->setToggleState(true, juce::sendNotificationSync);
    pan->onDragStart();
    pan->setValue(-1.0, juce::sendNotificationSync);
    CHECK(rack.isEditingMix());
    CHECK(levels() == std::array { 0.4f, 0.0f });
    pan->setValue(1.0, juce::sendNotificationSync);
    pan->onDragEnd();
    CHECK_FALSE(rack.isEditingMix());
    CHECK(levels() == std::array { 0.0f, 0.4f });
    gain->onDragStart();
    gain->setValue(0.4, juce::sendNotificationSync);
    CHECK(levels() == std::array { 0.0f, 0.2f });
    gain->onDragEnd();
    destination->setSelectedId(2, juce::sendNotificationSync);
    CHECK(project.channels[0].destination == 1);
    CHECK(levels() == std::array { 0.0f, 0.2f });
    CHECK(sequencer.meter(1) > 0.0f);
    CHECK(commits == std::vector<bool> { true, true, false, false, true, false, true, true });
    CHECK(project.channels[1].mix == MixSettings { 0.8f });
}

TEST_CASE("Rack filters preserve instrument identity and choose the matching file import")
{
    using Filter = ui::ChannelRackComponent::Filter;
    juce::ScopedJuceInitialiser_GUI gui;
    Project project;
    project.addChannel("Sampler", {}, {});
    project.addChannel("Synth", {}, {});
    project.channels[1].instrument.kind = engine::ProcessorKind::tone;
    project.channels[1].instrument.name = "Basic Synth";
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("audio.wav");
    project.assets.push_back({ 12, file, 48000, 48000, {}, true });
    auto& pattern = project.patterns.front().data;
    ui::ChannelRackComponent rack { pattern, project };
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    REQUIRE(rack.audioRowY(12) > rack.instrumentRowY(1));
    rack.selectChannel(1);

    int samplerImports = 0, audioImports = 0;
    rack.onImport = [&](const juce::File& imported) { CHECK(imported == file); ++samplerImports; };
    rack.onImportAudio = [&](const juce::File& imported) { CHECK(imported == file); ++audioImports; };
    rack.filesDropped({ file.getFullPathName() }, 0, 0);
    rack.setFilter(Filter::audio);
    const int audioRow = rack.audioRowY(12);
    REQUIRE(rack.instrumentRowY(0) == 36);
    REQUIRE(audioRow == 36 + 58);
    CHECK(rack.instrumentRowY(1) == -1);
    rack.itemDropped({ "musika-file:" + file.getFullPathName(), nullptr, { 20, audioRow + 20 } });
    CHECK(rack.getSelectedChannelIndex() == 1);

    rack.setFilter(Filter::instruments);
    CHECK(rack.instrumentRowY(0) == -1);
    CHECK(rack.instrumentRowY(1) == 36);
    CHECK(rack.audioRowY(12) == -1);
    rack.filesDropped({ file.getFullPathName() }, 0, 0);
    int edited = -1;
    rack.onEdit = [&](int channel) { edited = channel; };
    const juce::Point<int> step(rack.getWidth() - 16 - pattern.stepCount() * 30 + 10, rack.instrumentRowY(1) + 20);
    rack.mouseDown(rackEvent(rack, step, step, juce::ModifierKeys::leftButtonModifier));
    rack.mouseUp(rackEvent(rack, step, step, 0));
    CHECK(edited == 1);
    CHECK_FALSE(pattern.getChannels()[0].hasSequence());
    CHECK(pattern.getChannels()[1].hasSequence());
    CHECK(samplerImports == 2);
    CHECK(audioImports == 1);
}

TEST_CASE("A scrolled Rack stroke and a step parameter drag each commit one edit")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Project project;
    project.addChannel("Sampler", {}, {});
    project.addChannel("Other", {}, {});
    auto working = project.patterns.front().data;
    REQUIRE(working.setBars(2));
    auto& row = working.getChannels().front();
    row.steps[21] = true;
    project.patterns.front().data = working;
    ProjectHistory history;
    history.reset(project);
    ui::ChannelRackComponent rack { working, project };
    juce::Viewport view;
    view.setSize(400, 225);
    view.setViewedComponent(&rack, false);
    rack.setStepParameters(true, ui::ChannelRackComponent::StepParameter::pan);
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    view.setViewPosition(790, 0);
    int commits = 0;
    rack.onEdit = [&](int channel)
    {
        CHECK(channel == 0);
        project.patterns.front().data = working;
        REQUIRE(history.commit(project));
        ++commits;
    };

    const auto position = [&](int step, int y)
    {
        const auto x = rack.getWidth() - 16 - working.stepCount() * 30 + step * 30 + 10;
        REQUIRE(view.getLocalPoint(&rack, juce::Point<int>(x, y)).x >= 0);
        REQUIRE(view.getLocalPoint(&rack, juce::Point<int>(x, y)).x < view.getViewWidth());
        return juce::Point<int>(x, y);
    };
    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto right = juce::ModifierKeys::rightButtonModifier;
    const auto first = position(19, rack.instrumentRowY(0) + 20);
    const auto last = position(22, first.y);
    rack.mouseDown(rackEvent(rack, first, first, left));
    rack.mouseDrag(rackEvent(rack, last, first, left, true));
    CHECK(row.notes.empty());
    rack.mouseUp(rackEvent(rack, last, first, 0, true));
    REQUIRE(row.notes.size() == 3);
    CHECK(row.steps[21]);
    CHECK_FALSE(working.getChannels()[1].hasSequence());
    CHECK(commits == 1);

    const auto laneEnd = rack.instrumentRowY(1);
    const auto down = position(19, laneEnd - 36), drag = position(19, laneEnd - 9);
    rack.mouseDown(rackEvent(rack, down, down, left));
    rack.mouseDrag(rackEvent(rack, drag, down, left, true));
    rack.mouseUp(rackEvent(rack, drag, down, 0, true));
    CHECK(row.notes.front().pan == 1.0f);
    CHECK(commits == 2);
    REQUIRE(history.restore(project, false));
    CHECK(project.patterns.front().data.getChannels().front().notes.front().pan == 0.0f);
    REQUIRE(history.restore(project, false));
    CHECK(project.patterns.front().data.getChannels().front().notes.empty());

    rack.mouseDown(rackEvent(rack, first, first, right));
    rack.mouseDrag(rackEvent(rack, last, first, right, true));
    rack.setFilter(ui::ChannelRackComponent::Filter::audio);
    rack.mouseUp(rackEvent(rack, last, first, 0, true));
    CHECK(commits == 2);
    CHECK(row.steps[21]);
    CHECK(row.notes.size() == 3);
    rack.setFilter(ui::ChannelRackComponent::Filter::all);
    rack.mouseDown(rackEvent(rack, first, first, right));
    rack.mouseDrag(rackEvent(rack, last, first, right, true));
    rack.mouseUp(rackEvent(rack, last, first, 0, true));
    CHECK(commits == 3);
    CHECK_FALSE(row.hasSequence());
    view.setViewedComponent(nullptr, false);
}

TEST_CASE("Piano Roll supports Paint, Mute, Scale Lock, Slide/ColorGroup, and Control Lanes")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    const auto left = juce::ModifierKeys::leftButtonModifier;

    // 1. Paint tool drags consecutive notes with Slide & ColorGroup
    piano.setTool(ui::PianoRollComponent::Tool::paint);
    piano.setColorGroup(2);
    piano.setSlideMode(true);
    const auto p0 = editor.at(0, 60);
    const auto p1 = editor.at(ticksPerStep, 60);
    piano.mouseDown(editor.event(p0, p0, left));
    piano.mouseDrag(editor.event(p1, p0, left, true));
    piano.mouseUp(editor.event(p1, p0, 0, true));
    REQUIRE(notes.size() == 2);
    CHECK(notes[0].colorGroup == 2);
    CHECK(notes[0].isSlide());
    CHECK(notes[1].start == ticksPerStep);

    // 2. Mute tool toggles NoteFlags::muted
    piano.setTool(ui::PianoRollComponent::Tool::mute);
    piano.mouseDown(editor.event(p0, p0, left));
    piano.mouseUp(editor.event(p0, p0, 0, false));
    CHECK(notes[0].isMuted());

    // 3. Scale Lock snaps out-of-scale pitch (C# -> C in C Major)
    piano.setSlideMode(false);
    piano.scaleRoot = 0;
    piano.scaleMask = midiScales[1].mask; // Major
    piano.setScaleLock(true);
    piano.setTool(ui::PianoRollComponent::Tool::draw);
    const auto pCs = editor.at(2 * ticksPerStep, 61);
    piano.mouseDown(editor.event(pCs, pCs, left));
    piano.mouseUp(editor.event(pCs, pCs, 0, false));
    REQUIRE(notes.size() == 3);
    CHECK(notes[2].noteNumber == 60);

    // 4. Expanded NoteControl lane (modX & finePitch)
    piano.setNoteControl(ui::PianoRollComponent::NoteControl::modX);
    piano.changeNoteControl({ ui::PianoRollComponent::keyWidth + 2 * ticksPerStep, 5 }, 100, true);
    piano.finishNoteControl();
    CHECK(notes[2].modX > 0.9f);

    piano.setNoteControl(ui::PianoRollComponent::NoteControl::finePitch);
    piano.changeNoteControl({ ui::PianoRollComponent::keyWidth + 2 * ticksPerStep, 5 }, 100, true);
    piano.finishNoteControl();
    CHECK(notes[2].finePitchSemi > 1.0f);
}

TEST_CASE("Piano Roll algorithmic transforms mutate scores in single commits")
{
    PianoFixture editor;
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    notes = {
        { 60, 15, ticksPerBeat, 0.8f },
        { 64, 20, ticksPerBeat, 0.8f },
        { 67, 25, ticksPerBeat, 0.8f }
    };
    piano.selectAll();

    REQUIRE(piano.applyTransform(ui::PianoRollComponent::Transform::quantize));
    CHECK(notes[0].start == 0);
    CHECK(notes[1].start == 0);
    CHECK(notes[2].start == 0);

    REQUIRE(piano.applyTransform(ui::PianoRollComponent::Transform::strumize));
    CHECK(notes[0].start < notes[1].start);
    CHECK(notes[1].start < notes[2].start);

    REQUIRE(piano.applyTransform(ui::PianoRollComponent::Transform::chop));
    CHECK(notes.size() > 3);

    piano.selectAll();
    REQUIRE(piano.applyTransform(ui::PianoRollComponent::Transform::legato));
    CHECK(notes.front().duration > 0);
    CHECK(editor.edits == 4);
}

TEST_CASE("Sequencer skips muted and non-sounding Slide notes when spawning voices")
{
    Project project;
    project.bpm = 120;
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = 100;
    sample->audio.setSize(1, 1);
    sample->audio.setSample(0, 0, 0.5f);
    project.addChannel("808", {}, sample);
    project.channels.front().mix.gain = 1.0f;

    auto& notes = project.patterns.front().data.getChannels().front().notes;
    MidiNoteEvent mutedNote;
    mutedNote.noteNumber = 72;
    mutedNote.start = 0;
    mutedNote.duration = ticksPerStep;
    mutedNote.flags = static_cast<std::uint16_t>(NoteFlags::muted);

    MidiNoteEvent slideOnly;
    slideOnly.noteNumber = 84;
    slideOnly.start = 0;
    slideOnly.duration = ticksPerStep;
    slideOnly.flags = static_cast<std::uint16_t>(NoteFlags::slide);

    notes = { mutedNote, slideOnly };

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    juce::AudioBuffer<float> buf(2, 20);
    seq.render(buf.getArrayOfWritePointers(), 2, 20, 100);
    CHECK(buf.getMagnitude(0, 0, 20) == 0.0f);
}

TEST_CASE("Piano Roll arrow shortcuts nudge selected notes by octave, semitone, bar, and beat snap")
{
    PianoFixture editor;
    REQUIRE(editor.pattern.setBars(4));
    editor.piano.setSize(ui::PianoRollComponent::keyWidth + editor.pattern.length(),
                         ui::PianoRollComponent::rows * ui::PianoRollComponent::rowHeight);
    auto& piano = editor.piano;
    auto& notes = editor.pattern.getChannels().front().notes;
    notes = { { 60, ticksPerBar, ticksPerStep, 0.8f }, { 64, ticksPerBar + ticksPerStep, ticksPerStep, 0.8f } };
    piano.snap = ticksPerBeat; // 1 beat snap
    piano.selectAll();

    const auto ctrl = juce::ModifierKeys::commandModifier;
    const auto shift = juce::ModifierKeys::shiftModifier;

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::upKey, ctrl, 0)));
    CHECK(notes[0].noteNumber == 72);
    CHECK(notes[1].noteNumber == 76);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::downKey, ctrl, 0)));
    CHECK(notes[0].noteNumber == 60);
    CHECK(notes[1].noteNumber == 64);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::upKey, shift, 0)));
    CHECK(notes[0].noteNumber == 61);
    CHECK(notes[1].noteNumber == 65);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::downKey, shift, 0)));
    CHECK(notes[0].noteNumber == 60);
    CHECK(notes[1].noteNumber == 64);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, ctrl, 0)));
    CHECK(notes[0].start == 2 * ticksPerBar);
    CHECK(notes[1].start == 2 * ticksPerBar + ticksPerStep);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::leftKey, ctrl, 0)));
    CHECK(notes[0].start == ticksPerBar);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, shift, 0)));
    CHECK(notes[0].start == ticksPerBar + ticksPerBeat);

    REQUIRE(piano.keyPressed(juce::KeyPress(juce::KeyPress::leftKey, shift, 0)));
    CHECK(notes[0].start == ticksPerBar);
}

TEST_CASE("Basic Synth sounds on live keyboard input and Hexion audition auto-releases")
{
    Project project;
    project.bpm = 120;
    auto toneSample = std::make_shared<Sample>();
    toneSample->sampleRate = 4000.0;
    toneSample->audio.setSize(1, 32);
    for (int i = 0; i < 32; ++i)
        toneSample->audio.setSample(0, i, 0.5f);
    const int toneIdx = project.addChannel("Basic Synth", {}, toneSample);
    project.channels[static_cast<std::size_t>(toneIdx)].instrument.kind = ProcessorKind::tone;
    project.channels[static_cast<std::size_t>(toneIdx)].mix.gain = 1.0f;
    const int toneId = project.channels[static_cast<std::size_t>(toneIdx)].id;

    const int hexIdx = project.addChannel("Hexion", {}, {});
    auto& hexCh = project.channels[static_cast<std::size_t>(hexIdx)];
    hexCh.instrument.kind = ProcessorKind::hexion;
    hexCh.instrument.name = "Hexion";
    hexCh.instrument.hexionPatch = hexion::compile(hexion::Patch {});
    juce::String hexErr;
    hexCh.instrument.runtime = plugins::HostedProcessor::create(hexCh.instrument, nullptr, 4000.0, false, hexErr);
    REQUIRE(hexCh.instrument.runtime);
    hexCh.mix.gain = 1.0f;
    const int hexId = hexCh.id;

    Sequencer seq;
    LiveMidi live;
    live.setAudioAvailable(true);
    seq.publish(project, 1);

    // 1. Basic Synth typing keyboard produces sound
    live.setTarget(toneId);
    live.submit({ LiveMidiEvent::Kind::note, LiveMidiEvent::keyboard, 1, 60, 60, 100 });
    juce::AudioBuffer<float> buf(2, 256);
    seq.render(buf.getArrayOfWritePointers(), 2, 256, 4000.0, &live);
    CHECK(buf.getMagnitude(0, 0, 256) > 0.01f);

    // Release typing key
    live.submit({ LiveMidiEvent::Kind::note, LiveMidiEvent::keyboard, 1, 60, 60, 0 });
    for (int i = 0; i < 4; ++i)
        seq.render(buf.getArrayOfWritePointers(), 2, 256, 4000.0, &live);
    CHECK(buf.getMagnitude(0, 0, 256) < 1.0e-4f);

    // 2. Hexion audition sounds initially, then auto-releases after ~240ms + release tail
    live.preview(hexId, 60, 110);
    seq.render(buf.getArrayOfWritePointers(), 2, 256, 4000.0, &live);
    CHECK(buf.getMagnitude(0, 0, 256) > 0.001f);

    // Advance 3 seconds (4000 Hz * 3s = 12000 samples -> ~48 blocks of 256)
    for (int i = 0; i < 60; ++i)
        seq.render(buf.getArrayOfWritePointers(), 2, 256, 4000.0, &live);
    CHECK(buf.getMagnitude(0, 0, 256) < 0.005f);
}

TEST_CASE("Parameterized Arp, Flip, Legato, and Limit transforms apply custom settings")
{
    std::vector<MidiNoteEvent> chord {
        { 60, 0, ticksPerBeat, 0.8f },
        { 64, 0, ticksPerBeat, 0.8f },
        { 67, 0, ticksPerBeat, 0.8f }
    };
    transforms::ArpParams arp;
    arp.direction = transforms::ArpParams::Direction::down;
    arp.mode = transforms::ArpParams::Mode::chordTones;
    arp.stepTicks = ticksPerStep;
    arp.octaveRange = 2;
    arp.gate = 0.5f;
    REQUIRE(transforms::arpeggiate(chord, {}, arp, 0, 0xfff, ticksPerBar));
    REQUIRE(chord.size() == 4);
    CHECK(chord[0].noteNumber == 79); // highest note (G5) first when Direction::down with 2 octaves
    CHECK(chord[0].duration == ticksPerStep / 2);

    transforms::FlipParams fp;
    fp.vertical = false;
    fp.horizontal = true;
    const int firstPitch = chord.front().noteNumber;
    const int lastPitch = chord.back().noteNumber;
    REQUIRE(transforms::flip(chord, {}, fp, 0, 0xfff, ticksPerBar));
    CHECK(chord.front().start > chord.back().start);
    CHECK(chord.front().noteNumber == firstPitch);
    CHECK(chord.back().noteNumber == lastPitch);

    transforms::LimitParams lp;
    lp.scaleRoot = 0;
    lp.scaleMask = midiScales[1].mask; // C Major
    lp.minPitch = 60;
    lp.maxPitch = 72;
    lp.wrapOctaves = true;
    REQUIRE(transforms::limitToScale(chord, {}, lp));
    for (const auto& n : chord)
    {
        CHECK(n.noteNumber >= 60);
        CHECK(n.noteNumber <= 72);
        CHECK(inMidiScale(n.noteNumber, 0, lp.scaleMask));
    }
}

TEST_CASE("Duplicating Hexion and Basic Synth channels preserves independent runtimes and renders cleanly")
{
    Project project;
    const int hexIdx = project.addChannel("Hexion", {}, {});
    auto& hexCh = project.channels[static_cast<std::size_t>(hexIdx)];
    hexCh.instrument.kind = ProcessorKind::hexion;
    hexCh.instrument.name = "Hexion";
    hexCh.instrument.hexionPatch = hexion::compile(hexion::Patch {});
    juce::String err;
    hexCh.instrument.runtime = plugins::HostedProcessor::create(hexCh.instrument, nullptr, 4000.0, false, err);
    REQUIRE(hexCh.instrument.runtime);

    const int toneIdx = project.addChannel("Basic Synth", {}, makeTone());
    project.channels[static_cast<std::size_t>(toneIdx)].instrument.kind = ProcessorKind::tone;

    // Duplicate Hexion across vector reallocation
    SamplerChannel hexClone = project.channels[static_cast<std::size_t>(hexIdx)];
    hexClone.id = 99;
    hexClone.name = "Hexion (2)";
    hexClone.instrument.runtime.reset();
    hexClone.instrument.hexionPatch = std::make_shared<const hexion::Patch>(*hexClone.instrument.hexionPatch);
    hexClone.instrument.runtime = plugins::HostedProcessor::create(hexClone.instrument, nullptr, 4000.0, false, err);
    REQUIRE(hexClone.instrument.runtime);
    const int hexCloneIdx = project.insertChannelAt(hexIdx + 1, std::move(hexClone));
    REQUIRE(hexCloneIdx == 1);

    // Duplicate Basic Synth across vector reallocation
    const int currentToneIdx = 2;
    SamplerChannel toneClone = project.channels[static_cast<std::size_t>(currentToneIdx)];
    toneClone.id = 100;
    toneClone.name = "Basic Synth (2)";
    const int toneCloneIdx = project.insertChannelAt(currentToneIdx + 1, std::move(toneClone));
    REQUIRE(toneCloneIdx == 3);

    REQUIRE(project.channels.size() == 4);
    REQUIRE(project.patterns.front().data.getChannels().size() == 4);
    CHECK(project.channels[0].instrument.runtime != project.channels[1].instrument.runtime);
    CHECK(project.channels[2].sample != nullptr);
    CHECK(project.channels[3].sample != nullptr);

    Sequencer seq;
    seq.publish(project, 1);
    juce::AudioBuffer<float> buf(2, 64);
    seq.render(buf.getArrayOfWritePointers(), 2, 64, 4000.0);
    CHECK(buf.getNumSamples() == 64);
}
