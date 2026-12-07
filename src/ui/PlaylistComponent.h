#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"

namespace musika::ui
{
class PlaylistComponent : public juce::Component
{
public:
    explicit PlaylistComponent(engine::Project& state) : project(state) {}
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

    int patternId { 1 };
    std::function<void()> onEdit;
    double playhead { -1.0 };
    static constexpr int headerWidth = 86;
    static constexpr int barWidth = 106;
    static constexpr int rulerHeight = 32;
    static constexpr int laneHeight = 54;

private:
    engine::Project& project;
};
}
