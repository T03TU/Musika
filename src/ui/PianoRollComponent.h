// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"
#include <optional>
#include <span>

namespace musika::ui
{
class PianoRollComponent : public juce::Component
{
public:
    enum class Tool { draw, select, split };
    enum class NoteControl { velocity, pan };
    explicit PianoRollComponent(engine::Pattern& pattern, juce::Viewport& viewport);
    void setChannelIndex(int channelIndex);
    void reveal(engine::Tick tick);
    void setTool(Tool next);
    void setChordPreset(int index);
    void selectAll();
    void clearSelection();
    void copySelected();
    void cutSelected();
    void pasteNotes(std::optional<engine::Tick> at = {});
    void deleteSelected();
    void duplicateSelected();
    void splitSelected();
    bool writeInputNotes(std::span<const engine::MidiNoteEvent>, bool replace);
    void finishInteraction();
    int selectionSize() const noexcept { return static_cast<int>(selected.size()); }
    bool isEditing() const noexcept { return gesture != Gesture::none || editingNote >= 0; }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void paintRuler(juce::Graphics&, int height) const;
    void seekFromRuler(int x);
    void paintNoteControls(juce::Graphics&, int height);
    void changeNoteControl(juce::Point<int> position, int height, bool start);
    void finishNoteControl();
    void setNoteControl(NoteControl control) noexcept { noteControl = control; }

    std::function<void()> onEdit, onFirstNote, onSelectionChanged;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(double)> onSeek;
    double playhead { -1.0 };
    std::optional<engine::Tick> stepCursor;
    std::vector<engine::MidiNoteEvent> stepPreview;
    int scaleRoot {};
    std::uint16_t scaleMask { 0xfff };
    engine::Tick snap { engine::ticksPerStep };
    int pixelsPerBeat { 115 };
    static constexpr int keyWidth = 58;
    static constexpr int rows = 128;
    static constexpr int rowHeight = 18;

private:
    enum class Gesture { none, move, resize, marquee, pan };
    std::vector<engine::MidiNoteEvent>* notes();
    bool isSelected(int index) const;
    float xAt(engine::Tick) const noexcept;
    engine::Tick tickAt(int x) const noexcept;
    engine::Tick snapNearest(engine::Tick tick) const noexcept;
    float controlY(const engine::MidiNoteEvent&, int height) const noexcept;
    juce::Rectangle<float> noteBounds(const engine::MidiNoteEvent&) const noexcept;
    void setSelection(std::vector<int> indices);
    bool copySelection();
    bool appendNotes(std::span<const engine::MidiNoteEvent> additions);
    void drawNotesAt(int pitch, engine::Tick tick);
    void eraseNotes(const std::vector<int>& indices);
    void splitNotes(const std::vector<int>& indices, std::optional<engine::Tick> cut);
    void commit();

    engine::Pattern& currentPattern;
    juce::Viewport& view;
    int activeChannel { -1 };
    int chordPreset {};
    Tool tool { Tool::draw };
    NoteControl noteControl { NoteControl::velocity };
    Gesture gesture {};
    std::vector<int> selected, marqueeBase;
    std::vector<engine::MidiNoteEvent> noteClipboard;
    engine::Tick clipboardStart {};
    bool clipboardWasCut {};
    std::vector<std::pair<int, engine::MidiNoteEvent>> originals;
    juce::Rectangle<int> marquee;
    juce::Point<int> panStart, panPointerStart;
    engine::Tick grabTick {};
    int grabPitch {}, editingNote { -1 };
    bool changed {};
};

class PianoNoteLane : public juce::Component
{
public:
    explicit PianoNoteLane(PianoRollComponent& editor) : piano(editor)
    {
        setTitle("Piano Roll note controls");
    }
    void paint(juce::Graphics& g) override { piano.paintNoteControls(g, getHeight()); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown())
        {
            piano.grabKeyboardFocus();
            edit(e, true);
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override { edit(e, false); }
    void mouseUp(const juce::MouseEvent&) override { piano.finishNoteControl(); repaint(); }
private:
    void edit(const juce::MouseEvent& e, bool start)
    {
        piano.changeNoteControl(e.getPosition(), getHeight(), start);
        repaint();
    }
    PianoRollComponent& piano;
};

class PianoRuler : public juce::Component
{
public:
    explicit PianoRuler(PianoRollComponent& editor) : piano(editor)
    {
        setTitle("Piano Roll timeline");
    }
    void paint(juce::Graphics& g) override { piano.paintRuler(g, getHeight()); }
    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(e.x >= PianoRollComponent::keyWidth ? juce::MouseCursor::LeftRightResizeCursor
                                                          : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        seeking = e.mods.isLeftButtonDown() && e.x >= PianoRollComponent::keyWidth;
        if (seeking)
        {
            piano.grabKeyboardFocus();
            piano.seekFromRuler(e.x);
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (seeking) piano.seekFromRuler(e.x); }
    void mouseUp(const juce::MouseEvent&) override { seeking = false; }
private:
    PianoRollComponent& piano;
    bool seeking {};
};
}
