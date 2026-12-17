// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/AudioEngine.h"
#include "../engine/Sequencer.h"
#include "AutomationUiHelper.h"
#include <optional>
#include <utility>
#include <vector>

namespace musika::ui
{
class MixerComponent : public juce::Component,
                       public juce::DragAndDropTarget
{
public:
    MixerComponent(engine::Project& state, engine::Sequencer& source);
    ~MixerComponent() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    void refreshEffects();
    void refreshMeters();
    void revealLastInsert();
    void invalidateMenus(bool newProject);
    void clearSolo();
    void setAvailableInputs(std::vector<engine::AudioInputChannelInfo> inputs);
    void setSampleRate(double rate) noexcept;
    void setRecordingLocked(bool locked);
    int selectedBus() const noexcept { return selected; }
    bool isEditing() const { return dragging != nullptr; }
    engine::SoloTracks soloTracks() const { return solo; }
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    void animateTarget(const engine::AutomationTarget&);
    void repaintAutomationIndicators();

    std::function<void(bool commit)> onEdit;
    std::function<void()> onLiveMixEdit;
    std::function<void()> onSoloChange;
    std::function<void()> onArmChange;
    std::function<void()> onBusNameChanged;
    std::function<void(int bus, int slot, juce::Component&)> onEffects;
    std::function<void(int bus, const juce::String& payload)> onDropEffect;
    std::function<void(const juce::String&)> onStatus;

    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;

private:
    struct Strip;
    struct Inspector;
    struct StripContainer final : juce::Component
    {
        StripContainer() { setOpaque(true); }
        void paint(juce::Graphics& g) override;
    };
    void select(int index);
    void bindSlider(juce::Slider&, std::function<bool(float)>, bool isBusMix = false);
    void showRoutes(int source, int destination, juce::Component& anchor);
    void promptRenameBus(int busIndex);
    void showStripNameMenu(int busIndex, juce::Component& anchor);
    void changeRoute(int source, int destination, engine::RouteEdit, float gain = 1.0f);
    void editSend(int source, int destination);
    void toggleSolo(int index);
    void syncInspector();
    engine::Project& project;
    engine::Sequencer& sequencer;
    StripContainer stripContents;
    juce::Viewport stripView;
    std::unique_ptr<Inspector> inspector;
    std::vector<std::unique_ptr<Strip>> tracks;
    std::vector<engine::AudioInputChannelInfo> availableInputs;
    double sampleRate { 44100.0 };
    bool recordingLocked { false };
    engine::SoloTracks solo;
    juce::Slider* dragging {};
    bool dragChanged {}, narrowInspector {};
    int selected {};
    unsigned menuEpoch {};
    AutomationFlashState flashState;
};
}
