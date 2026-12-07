#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"

namespace musika::ui
{

/**
 * FL Studio-style Piano Roll MIDI note editor.
 * Left-click to add a note, right-click to remove a note.
 */
class PianoRollComponent : public juce::Component
{
public:
    explicit PianoRollComponent(musika::engine::Pattern& pattern);

    void setChannelIndex(int channelIndex);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    std::function<void()> onEdit;
    double playhead { -1.0 };

private:
    musika::engine::Pattern& currentPattern;
    int activeChannel { 0 };
    int resizingNote { -1 };

    static constexpr int lowestNote = 0;
    static constexpr int highestNote = 127;
    static constexpr int totalBeats = 4;
    static constexpr double snapBeats = 0.25; // 1/16th note
    static constexpr int keyWidth = 52;
};

} // namespace musika::ui
