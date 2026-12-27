// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/EffectParameters.h"
#include "AutomationUiHelper.h"
#include "PluginWindowFrame.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>
#include <vector>

namespace musika::ui
{
class EffectEditor final : public juce::Component, private juce::Timer
{
public:
    struct State
    {
        std::optional<engine::EffectParameters> parameters;
        float amount {}, mix {}, reduction {};
        bool bypass {};
        double rate { 44100.0 }, bpm { 120.0 };
    };

    EffectEditor(engine::ProcessorKind, const juce::String& name, const juce::String& channel, State);
    ~EffectEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void applyTheme(const WorkspaceTheme& theme);
    void finishGesture();
    bool isEditing() const noexcept { return dragging; }

    void setTargetContext(int busIndex, int slotIndex);
    void animateTarget(const engine::AutomationTarget&);
    void repaintAutomationIndicators();

    std::function<std::optional<State>()> readState;
    std::function<void(const State&, bool commit)> onEdit;
    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;

private:
    class Display;
    struct RightClickHook;
    struct Control
    {
        juce::Label label;
        juce::Slider knob;
        juce::ComboBox choices;
    };

    std::optional<engine::AutomationTarget> targetForParam(int paramIndex, const juce::String& label) const;
    void attachAutoHook(juce::Component& comp, int paramIndex, const juce::String& label);
    void timerCallback() override;
    void updateControls();
    void setParameters(engine::EffectParameters);
    void editParameter(std::size_t index, float value);
    void beginGesture();
    void emitEdit();
    void configureKnob(juce::Slider&, const engine::EffectParameter&);

    engine::ProcessorKind kind;
    State state;
    engine::EffectParameters values;
    juce::Label title, channelLabel;
    juce::TextButton bypass { "Bypass" };
    std::vector<std::unique_ptr<Control>> controls;
    Control mix;
    std::unique_ptr<Display> display;
    std::vector<std::pair<juce::Component*, std::unique_ptr<RightClickHook>>> autoHooks;
    int targetBusIndex { -1 };
    int targetSlotIndex { -1 };
    AutomationFlashState flashState;
    bool dragging {}, changed {};
};

class EffectWindow final : public PluginWindowFrame
{
public:
    EffectWindow(const juce::String& name,
                 std::unique_ptr<EffectEditor> editor,
                 PluginWindowHost* host = nullptr,
                 const WorkspaceTheme* theme = nullptr);
    ~EffectWindow() override;
    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isEditing();
    std::function<bool(const juce::KeyPress&)> onShortcut;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
}
