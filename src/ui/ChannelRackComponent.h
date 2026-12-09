#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include <optional>

namespace musika::ui
{

class ChannelRackComponent : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::FileDragAndDropTarget
{
public:
    ChannelRackComponent(engine::Pattern& pattern, engine::Project& state);
    ~ChannelRackComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override { seeking = false; }
    void refreshRows();
    bool isEditingMix() const noexcept;

    int getSelectedChannelIndex() const noexcept { return selectedChannel; }
    void selectChannel(int index) { selectedChannel = index; repaint(); }
    int contentHeight() const { return 46 + static_cast<int>(currentPattern.getChannels().size()) * rowHeight; }
    std::function<void(int)> onChannelSelected;
    std::function<void(int, engine::Tick)> onOpenPiano;
    std::function<void(int)> onEdit;
    std::function<void(int, bool)> onMixEdit;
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
    struct RowControls;
    int timelineWidth() const;
    engine::Tick tickAt(int x) const;
    void openPiano(int channel, std::optional<engine::Tick> tick);
    std::vector<std::unique_ptr<RowControls>> controls;
    engine::Pattern& currentPattern;
    engine::Project& project;
    int selectedChannel { 0 };
    bool seeking {};

    static constexpr int rowHeight = 58;
    static constexpr int labelWidth = 208;
    static constexpr int nameX = 77;
    static constexpr int openButtonWidth = 30;
    static constexpr int previewTop = 3;
    static constexpr int previewHeight = rowHeight - 12;
    static constexpr int stepButtonTop = 12;
    static constexpr int stepButtonHeight = 28;

};

} // namespace musika::ui
