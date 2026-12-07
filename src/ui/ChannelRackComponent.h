#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"

namespace musika::ui
{

/**
 * FL Studio-style Channel Rack with 16-step sequencer buttons per channel.
 */
class ChannelRackComponent : public juce::Component
{
public:
    explicit ChannelRackComponent(musika::engine::Pattern& pattern);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

    int getSelectedChannelIndex() const noexcept { return selectedChannel; }
    void selectChannel(int index) { selectedChannel = index; repaint(); }
    int contentHeight() const { return 46 + static_cast<int>(currentPattern.getChannels().size()) * rowHeight; }
    std::function<void(int)> onChannelSelected;
    std::function<void()> onEdit;
    double playhead { -1.0 };

private:
    musika::engine::Pattern& currentPattern;
    int selectedChannel { 0 };

    static constexpr int rowHeight = 36;
    static constexpr int labelWidth = 140;
    static constexpr int numSteps = 16;
};

} // namespace musika::ui
