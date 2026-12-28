// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../hexion/Patch.h"
#include "AutomationUiHelper.h"
#include "PluginWindowFrame.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>
#include <vector>

namespace musika::ui
{
class HexionEditor final : public juce::Component, private juce::Timer, private juce::MidiKeyboardState::Listener
{
public:
    struct Performance
    {
        std::optional<double> audioLoad;
        std::optional<std::size_t> residentBytes;
    };

    explicit HexionEditor(std::shared_ptr<const hexion::Patch>, double sampleRate);
    ~HexionEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void applyTheme(const WorkspaceTheme& theme);
    void finishGesture();
    void releaseKeys();
    bool isEditing() const noexcept { return dragging; }

    void setChannelId(int id);
    int getChannelId() const noexcept { return channelId; }
    void animateTarget(const engine::AutomationTarget&);
    void repaintAutomationIndicators();

    std::function<void(std::shared_ptr<const hexion::Patch>, bool)> onEdit;
    std::function<void(int pitch, int velocity)> onPreview;
    std::function<Performance()> readPerformance;
    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;

private:
    class Plot;
    class Matrix;
    class Pad;
    struct Field;
    enum class Graph { wave, harmonics, response, transfer, curve };
    void timerCallback() override;
    void handleNoteOn(juce::MidiKeyboardState*, int, int, float) override;
    void handleNoteOff(juce::MidiKeyboardState*, int, int, float) override;
    void beginGesture();
    void change(bool custom = true);
    void submit(bool commit);
    void rebuild();
    void layoutPage();
    void refreshFields();
    void setModule(int);
    void setPreset(int);
    Field& field(const hexion::Control&, std::function<float()>, std::function<void(float)>,
                 std::optional<engine::AutomationTarget> autoTarget = std::nullopt);
    std::optional<engine::AutomationTarget> targetForControl(int moduleIdx, int paneIdx, int controlIdx) const;
    void section(juce::String);
    void selector(juce::String, juce::String, int, std::function<void(int)>);
    void graph(Graph, int height);
    void articulation();
    void editCurvePoint(int, float x, float y);
    void removeCurvePoint(int);
    void setMarker(int type);
    hexion::Articulation& currentArt();
    hexion::Curve& currentCurve();
    hexion::PointList& points(Graph);
    float graphSpan(Graph) const noexcept;
    void syncPresetBox();
    juce::Colour moduleAccent() const noexcept;
    void refreshTabColours();
    void refreshKeyboardColours();
    void styleComboBox(juce::ComboBox&) const;
    void styleSlider(juce::Slider&, juce::Colour trackColour) const;

    workspace::PluginColours colours { workspace::resolvePluginColours(workspace::palettes.front()) };
    std::shared_ptr<const hexion::Patch> published;
    hexion::Patch model;
    const double rate;
    juce::Label title, patchLabel, pageTitle, performance;
    juce::ComboBox presets;
    std::array<juce::TextButton, 11> tabs;
    juce::Viewport viewport;
    juce::Component page;
    std::unique_ptr<Matrix> matrix;
    std::unique_ptr<Pad> pad;
    juce::MidiKeyboardState keys;
    juce::MidiKeyboardComponent keyboard { keys, juce::MidiKeyboardComponent::horizontalKeyboard };
    std::vector<std::unique_ptr<juce::Component>> pageItems;
    std::vector<std::unique_ptr<Field>> fields;
    std::vector<std::pair<juce::Component*, int>> layout;
    std::vector<Plot*> plots;
    int module { 1 }, pane {}, artTarget { 1 }, source {}, partial {}, point { -1 };
    int channelId { 0 };
    AutomationFlashState flashState;
    unsigned viewRevision {};
    juce::uint32 lastPerformanceRead {};
    float envelopeSpan { 1.f };
    bool phaseBars {}, dragging {}, pending {}, changed {}, lastAudioLoadHigh {};
};

class HexionWindow final : public PluginWindowFrame
{
public:
    HexionWindow(const juce::String& name,
                 std::unique_ptr<HexionEditor> content,
                 PluginWindowHost* host = nullptr,
                 const WorkspaceTheme* theme = nullptr);
    ~HexionWindow() override;
    void closeButtonPressed() override;
    void activeWindowStatusChanged() override;
    bool keyPressed(const juce::KeyPress&) override;
    HexionEditor& editor();
    std::function<bool(const juce::KeyPress&)> onShortcut;
    std::function<void()> onDeactivate;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
}
