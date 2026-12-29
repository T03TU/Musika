// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include "AutomationUiHelper.h"
#include <optional>
#include <utility>
#include <vector>

namespace musika::ui
{

class ChannelRackComponent : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::FileDragAndDropTarget
{
public:
    enum class Filter { all = 1, instruments, audio, automation };
    enum class StepParameter { velocity = 1, pan };
    ChannelRackComponent(engine::Pattern& pattern, engine::Project& state);
    ~ChannelRackComponent() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;
    void refreshRows();
    bool isEditingMix() const noexcept;
    void cancelInteraction();
    void setFilter(Filter);
    Filter getFilter() const noexcept { return filter; }
    void setStepParameters(bool expanded, StepParameter parameter);
    bool canEditStepPan() const noexcept;

    int getSelectedChannelIndex() const noexcept { return selectedChannel; }
    void selectChannel(int index);
    int contentHeight() const;
    int contentWidth() const;
    int instrumentRowY(int index) const;
    int audioRowY(int id) const;

    void animateTarget(const engine::AutomationTarget& target);
    void repaintAutomationIndicators();
    void refreshActivityMeters();
    void repaintPlayhead(double prevBeat, double nextBeat);

    std::function<void(int)> onChannelSelected;
    std::function<void(int)> onOpenSampler;
    std::function<void(int)> onOpenAudioSampler;
    std::function<void(int channelId)> onOpenAutomationEditor;
    std::function<void(int channelId)> onPlaceAutomation;
    std::function<void(int channelId)> onDeleteAutomation;
    std::function<void(int, engine::Tick)> onOpenPiano;
    std::function<void(int)> onEdit;
    std::function<void(int, bool)> onMixEdit;
    std::function<void(double)> onSeek;
    std::function<void(const juce::File&)> onImport;
    std::function<void(const juce::File&)> onImportAudio;
    std::function<void(const juce::String&)> onAddInstrument;
    std::function<void(int)> onRelinkAudio, onRemoveAudio;
    std::function<void(int channelId)> onRemoveChannel;
    std::function<void(int channelId)> onDuplicateChannel;
    std::function<void(int channelId, const juce::String& payload)> onReplaceChannel;
    std::function<void(int channelId)> onOpenInstrument;
    std::function<void(int channelId, const juce::String& name, std::uint32_t colourArgb, std::uint16_t iconId)> onCustomizeChannel;
    std::function<void(int channelIndex, int newBus)> onChannelDestinationChanged;
    std::function<void(int channelIndex)> onCopyChannelPattern;
    std::function<void(int channelIndex)> onPasteChannelPattern;
    std::function<bool()> canPasteChannelPattern;
    std::function<std::vector<std::pair<juce::String, juce::String>>()> listReplaceableInstruments;
    std::function<bool()> canEditSequence;

    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;
    std::function<float(int channelIndex)> queryChannelActivity;
    std::function<void(int channelId)> onSoloChannel;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;
    double playhead { -1.0 };

private:
    void seekFromHeader(int x);
    struct PreviewButton;
    struct RowControls;
    struct SequenceDrag
    {
        enum class Kind { steps, velocity, pan };
        Kind kind;
        int channelId;
        int lastStep;
        bool activate;
        engine::ChannelData original, draft;
    };
    int totalChannelCount() const noexcept;
    bool isChannelVisible(int index) const noexcept;
    int visibleChannelCount() const noexcept;
    int channelAtY(int y) const noexcept;
    bool showsAudioRows() const noexcept { return filter == Filter::all || filter == Filter::audio; }
    bool isAssetVisibleInAudioRows(const engine::AudioAsset& asset) const noexcept;
    int visibleAssetCount() const noexcept;
    int audioStartY() const;
    int parameterY() const;
    int channelIndex(int id) const;
    int timelineWidth() const;
    engine::Tick tickAt(int x) const;
    void openPiano(int channel, std::optional<engine::Tick> tick);
    void showChannelMenu(int channelId, juce::Component* anchor);
    void toggleChannelSolo(int channelId);
    void showAutomationActions(int channelId, juce::Component& anchor);
    void showAudioActions(int assetId);
    void drawStepParameters(juce::Graphics&) const;
    void drawAudioRows(juce::Graphics&) const;
    void editDraggedParameter(int y);
    void paintStepsThrough(int step);
    std::vector<std::unique_ptr<RowControls>> controls;
    engine::Pattern& currentPattern;
    engine::Project& project;
    int selectedChannel { 0 };
    int soloedChannelId { 0 };
    std::vector<float> lastChannelActivity;
    int audioDragId {};
    int samplerDragId {};
    int autoDragId {};
    std::uint64_t interactionRevision {};
    std::optional<SequenceDrag> sequenceDrag;
    Filter filter { Filter::all };
    StepParameter stepParameter { StepParameter::velocity };
    bool seeking {}, stepParametersExpanded {};
    AutomationFlashState flashState;

    static constexpr int headerHeight = 36;
    static constexpr int rowHeight = 58;
    static constexpr int parameterHeight = 72;
    static constexpr int labelWidth = 348;
    static constexpr int nameX = 184;
    static constexpr int openButtonWidth = 30;
    static constexpr int previewTop = 3;
    static constexpr int previewHeight = rowHeight - 12;
    static constexpr int stepButtonTop = 12;
    static constexpr int stepButtonHeight = 28;

};

} // namespace musika::ui
