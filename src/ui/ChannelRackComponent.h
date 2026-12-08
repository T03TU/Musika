#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"

namespace musika::ui
{

/**
 * FL Studio-style Channel Rack with 16-step sequencer buttons per channel.
 */
class ChannelRackComponent : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::FileDragAndDropTarget
{
public:
    explicit ChannelRackComponent(musika::engine::Pattern& pattern);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override { seeking = false; }

    int getSelectedChannelIndex() const noexcept { return selectedChannel; }
    void selectChannel(int index) { selectedChannel = index; repaint(); }
    int contentHeight() const { return 46 + static_cast<int>(currentPattern.getChannels().size()) * rowHeight; }
    std::function<void(int)> onChannelSelected;
    std::function<void()> onEdit;
    std::function<void(double)> onSeek;
    std::function<void(const juce::File&)> onImport;
    int contentWidth() const { return labelWidth + currentPattern.stepCount() * 30 + 16; }
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;
    double playhead { -1.0 };

private:
    int stepAreaWidth() const noexcept { return std::max(1, getWidth() - labelWidth - 16); }
    void seekFromHeader(int x);
    musika::engine::Pattern& currentPattern;
    int selectedChannel { 0 };
    bool seeking {};

    static constexpr int rowHeight = 36;
    static constexpr int labelWidth = 140;

};

} // namespace musika::ui
