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
    enum class Tool { draw, select, split, paint, drum, mute, scrub, zoom };
    enum class NoteControl { velocity, pan, release, modX, modY, finePitch };
    enum class Transform { quantize, arpeggiate, strumize, chop, randomize, flipVertical, legato, limitToScale, humanize };
    explicit PianoRollComponent(engine::Pattern& pattern, juce::Viewport& viewport);
    void setChannelIndex(int channelIndex);
    void reveal(engine::Tick tick);
    void setTool(Tool next);
    Tool getTool() const noexcept { return tool; }
    void setChordPreset(int index);
    int getChordPreset() const noexcept { return chordPreset; }
    void setSlideMode(bool enabled) noexcept { slideMode = enabled; repaint(); }
    void setPortaMode(bool enabled) noexcept { portaMode = enabled; repaint(); }
    void setColorGroup(std::uint8_t group) noexcept;
    void setGhostChannels(bool enabled) noexcept { ghostChannels = enabled; repaint(); }
    void setScaleLock(bool enabled) noexcept { scaleLock = enabled; repaint(); }
    static juce::Colour colorForGroup(std::uint8_t group) noexcept;
    void selectAll();
    void clearSelection();
    void copySelected();
    void cutSelected();
    void pasteNotes(std::optional<engine::Tick> at = {});
    void deleteSelected();
    void duplicateSelected();
    void splitSelected();
    bool nudgeSelected(int deltaSemitones, engine::Tick deltaTicks);
    bool applyTransform(Transform kind);
    std::vector<engine::MidiNoteEvent>* activeNotes() { return notes(); }
    const std::vector<int>& activeSelection() const noexcept { return selected; }
    engine::Tick patternLength() const noexcept { return currentPattern.length(); }
    void restorePreviewState(const std::vector<engine::MidiNoteEvent>& snapshot, const std::vector<int>& sel)
    {
        if (auto* list = notes())
            *list = snapshot;
        setSelection(sel);
    }
    void commitExternalEdit() { commit(); }
    bool writeInputNotes(std::span<const engine::MidiNoteEvent>, bool replace);
    void finishInteraction();
    int selectionSize() const noexcept { return static_cast<int>(selected.size()); }
    bool isEditing() const noexcept { return gesture != Gesture::none || editingNote >= 0; }

    void paint(juce::Graphics&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void paintRuler(juce::Graphics&, int height) const;
    void repaintPlayhead(double prevBeat, double nextBeat, juce::Component* ruler = nullptr);
    void seekFromRuler(int x);
    void paintNoteControls(juce::Graphics&, int height);
    void changeNoteControl(juce::Point<int> position, int height, bool start);
    void finishNoteControl();
    void setNoteControl(NoteControl control) noexcept { noteControl = control; }

    std::function<void()> onEdit, onFirstNote, onSelectionChanged, onZoomChanged;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(double)> onSeek;
    std::function<void(int pitch, float velocity)> onAuditionNote;
    std::function<void(int channelIndex)> onSwitchChannel;
    double playhead { -1.0 };
    double startMarkerBeat { 0.0 };
    std::optional<engine::Tick> stepCursor;
    std::vector<engine::MidiNoteEvent> stepPreview;
    int scaleRoot {};
    std::uint16_t scaleMask { 0xfff };
    bool ghostChannels { true };
    bool scaleLock { false };
    bool slideMode { false };
    bool portaMode { false };
    std::uint8_t activeColorGroup { 0 };
    engine::Tick snap { engine::ticksPerStep };
    int pixelsPerBeat { 115 };
    int rowHeight { defaultRowHeight };
    static constexpr int keyWidth = 58;
    static constexpr int rows = 128;
    static constexpr int defaultRowHeight = 18;

private:
    enum class Gesture { none, move, resize, marquee, pan, paint, slice, scrub };
    std::vector<engine::MidiNoteEvent>* notes();
    const std::vector<engine::MidiNoteEvent>* notes() const;
    bool isSelected(int index) const;
    float xAt(engine::Tick) const noexcept;
    engine::Tick tickAt(int x) const noexcept;
    engine::Tick snapNearest(engine::Tick tick) const noexcept;
    int applyScaleLock(int pitch) const noexcept;
    int hitTestNote(juce::Point<int> pos) const noexcept;
    float controlY(const engine::MidiNoteEvent&, int height) const noexcept;
    juce::Rectangle<float> noteBounds(const engine::MidiNoteEvent&) const noexcept;
    void setSelection(std::vector<int> indices);
    bool copySelection();
    bool appendNotes(std::span<const engine::MidiNoteEvent> additions);
    void drawNotesAt(int pitch, engine::Tick tick, bool startResize = true);
    void eraseNotes(const std::vector<int>& indices);
    void splitNotes(const std::vector<int>& indices, std::optional<engine::Tick> cut);
    void applySliceLine(juce::Point<int> start, juce::Point<int> end);
    void openNotePropertiesPopover(int noteIndex, juce::Point<int> anchor);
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
    juce::Point<int> panStart, panPointerStart, sliceStart, sliceEnd;
    engine::Tick grabTick {}, lastScrubTick { -1 };
    int grabPitch {}, editingNote { -1 }, lastScrubPitch { -1 };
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
