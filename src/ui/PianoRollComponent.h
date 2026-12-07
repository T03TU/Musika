#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"
#include <optional>

namespace musika::ui
{
class PianoRollComponent : public juce::Component
{
public:
    explicit PianoRollComponent(engine::Pattern& pattern);
    void setChannelIndex(int channelIndex);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void paintVelocity(juce::Graphics&, int offset, int height);
    void changeVelocity(int x, float velocity, bool start);
    void finishVelocity();

    std::function<void()> onEdit;
    std::function<void()> onFirstNote;
    int gridWidth() const noexcept { return getWidth() - keyWidth; }
    double playhead { -1.0 };
    engine::Tick snap { engine::ticksPerStep };
    int pixelsPerBeat { 115 };
    static constexpr int keyWidth = 52;
    static constexpr int rows = 128;
    static constexpr int rowHeight = 18;

private:
    std::vector<engine::MidiNoteEvent>* notes();
    float xAt(engine::Tick) const noexcept;
    engine::Tick tickAt(int x) const noexcept;
    void commit();

    engine::Pattern& currentPattern;
    int activeChannel { -1 };
    int selected { -1 };
    std::optional<engine::MidiNoteEvent> original;
    engine::Tick grabTick {};
    int grabPitch {};
    bool resize {}, changed {};
};

class PianoVelocityLane : public juce::Component
{
public:
    PianoVelocityLane(PianoRollComponent& editor, juce::Viewport& viewport) : piano(editor), view(viewport) {}
    void paint(juce::Graphics& g) override { piano.paintVelocity(g, view.getViewPositionX(), getHeight()); }
    void mouseDown(const juce::MouseEvent& e) override { edit(e, true); }
    void mouseDrag(const juce::MouseEvent& e) override { edit(e, false); }
    void mouseUp(const juce::MouseEvent&) override { piano.finishVelocity(); }
private:
    void edit(const juce::MouseEvent& e, bool start)
    {
        piano.changeVelocity(e.x + view.getViewPositionX(), 1.0f - static_cast<float>(e.y) / getHeight(), start);
        repaint();
    }
    PianoRollComponent& piano;
    juce::Viewport& view;
};
}
