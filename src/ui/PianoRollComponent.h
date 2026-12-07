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
    struct ChordPreset
    {
        const char* name;
        std::array<int, 3> upperIntervals;
    };
    inline static constexpr std::array chordPresets {
        ChordPreset { "Single note", {} },
        ChordPreset { "Major", { 4, 7 } },
        ChordPreset { "Minor", { 3, 7 } },
        ChordPreset { "Diminished", { 3, 6 } },
        ChordPreset { "Augmented", { 4, 8 } },
        ChordPreset { "Suspended 2nd", { 2, 7 } },
        ChordPreset { "Suspended 4th", { 5, 7 } },
        ChordPreset { "Major 7th", { 4, 7, 11 } },
        ChordPreset { "Minor 7th", { 3, 7, 10 } },
        ChordPreset { "Dominant 7th", { 4, 7, 10 } }
    };

    explicit PianoRollComponent(engine::Pattern& pattern, juce::Viewport& viewport);
    void setChannelIndex(int channelIndex);
    void reveal(engine::Tick tick);
    void setTool(Tool next);
    void setChordPreset(int index);
    void selectAll();
    void clearSelection();
    void copySelected();
    void pasteNotes();
    void deleteSelected();
    void duplicateSelected();
    void splitSelected();
    int selectionSize() const noexcept { return static_cast<int>(selected.size()); }
    bool isEditing() const noexcept { return gesture != Gesture::none || editingNote >= 0; }

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void paintRuler(juce::Graphics&, int height) const;
    void paintNoteControls(juce::Graphics&, int height);
    void changeNoteControl(juce::Point<int> position, int height, bool start);
    void finishNoteControl();
    void setNoteControl(NoteControl control) noexcept { noteControl = control; }

    std::function<void()> onEdit, onFirstNote, onSelectionChanged;
    std::function<void(const juce::String&)> onStatus;
    double playhead { -1.0 };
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
    void insertNotes(std::span<const engine::MidiNoteEvent> additions);
    engine::MidiNoteEvent makeDrawnNote(int pitch, engine::Tick tick) const;
    void drawChord(int pitch, engine::Tick tick);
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
    explicit PianoRuler(PianoRollComponent& editor) : piano(editor) {}
    void paint(juce::Graphics& g) override { piano.paintRuler(g, getHeight()); }
private:
    PianoRollComponent& piano;
};
}
