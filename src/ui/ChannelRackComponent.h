#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Pattern.h"
#include <optional>

namespace musika::ui
{

class ChannelRackComponent : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::FileDragAndDropTarget
{
public:
    explicit ChannelRackComponent(musika::engine::Pattern& pattern);
    ~ChannelRackComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override { seeking = false; }
    void refreshRows();

    int getSelectedChannelIndex() const noexcept { return selectedChannel; }
    void selectChannel(int index) { selectedChannel = index; repaint(); }
    int contentHeight() const { return 46 + static_cast<int>(currentPattern.getChannels().size()) * rowHeight; }
    std::function<void(int)> onChannelSelected;
    std::function<void(int, engine::Tick)> onOpenPiano;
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
    void seekFromHeader(int x);
    struct PreviewButton;
    int timelineWidth() const;
    engine::Tick tickAt(int x) const;
    void openPiano(int channel, std::optional<engine::Tick> tick);
    std::vector<std::unique_ptr<PreviewButton>> previews;
    musika::engine::Pattern& currentPattern;
    int selectedChannel { 0 };
    bool seeking {};

    static constexpr int rowHeight = 58;
    static constexpr int labelWidth = 140;
    static constexpr int previewTop = 3;
    static constexpr int previewHeight = 26;
    static constexpr int stepButtonTop = 33;
    static constexpr int stepButtonBottom = rowHeight - 5;

};

} // namespace musika::ui
