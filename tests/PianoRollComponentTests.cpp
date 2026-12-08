#include "ui/PianoRollComponent.h"
#include "ui/ChordPresets.h"
#include <catch2/catch_test_macros.hpp>

namespace
{
using namespace musika;
using namespace musika::engine;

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
