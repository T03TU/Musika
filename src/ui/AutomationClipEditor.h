// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/AutomationClip.h"
#include "../engine/Project.h"
#include "../engine/Sequencer.h"
#include "PluginWindowFrame.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace musika::ui
{
/**
 * Floating FL-inspired Channel Settings & Target Routing editor for an Automation Clip channel.
 * Edits the channel's AutomationClipData directly on the message thread and notifies via onEdit(commit)
 * so ProjectHistory can coalesce live drags (commit=false) and record discrete undo points (commit=true).
 */
class AutomationClipEditor final : public juce::Component
{
public:
    AutomationClipEditor(int channelId, engine::Project& project);
    ~AutomationClipEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    int getChannelId() const noexcept { return channelId; }
    void applyTheme(const WorkspaceTheme& theme);
    void syncFromProject();
    void updateLiveTelemetry(const engine::AutomationTelemetry& telemetry,
                             double playheadLocalTick,
                             bool playing,
                             const std::vector<double>& targetOutputs);
    bool isEditing() const noexcept { return dragging; }
    void finishGesture();

    // Programmatic & test helpers
    void triggerOptionPreset(const juce::String& presetName);
    void flipVertically();
    void scaleLevels(double multiply, double offset = 0.0, double center = 0.5);
    void normalizeLevels();
    void smoothUp(double amount = 0.5, int passes = 1);
    void decimatePoints(double epsilon = 0.02);
    void createSequence(int stepCount,
                        double highValue = 1.0,
                        double lowValue = 0.0,
                        double gateFraction = 0.5,
                        engine::SequencePreset preset = engine::SequencePreset::pulse);

    bool addTargetLink(const engine::AutomationTarget& target,
                       const juce::String& formula = "Input",
                       float smoothingMs = 10.0f);
    bool removeTargetLink(int idx);
    bool setTargetFormula(int idx, const juce::String& formula, float smoothingMs);
    void selectTargetLink(int idx);
    int getSelectedTargetIndex() const noexcept { return selectedTargetIndex; }
    int getTargetLinkCount() const noexcept;
    void openMappingFormulaDialog(int idx);
    void closeMappingFormulaDialog();

    // Callbacks
    std::function<void(bool commit)> onEdit;
    std::function<void(const engine::AutomationTarget&)> onLocateTarget;
    std::function<void(const engine::AutomationTarget&)> onAnimateTarget;
    std::function<void(int channelId)> onConvertToEvents;
    std::function<void(int channelId)> onSelectInPlaylist;
    std::function<void(const juce::String&)> onStatus;

private:
    class ClipLookAndFeel;
    class LedToggle;
    class LcdSpinner;
    class ColourSwatchButton;
    class SplineCanvas;
    class TargetLinksModel;
    class MappingFormulaWindow;
    class OptionPromptWindow;

    engine::SamplerChannel* findClipChannel() noexcept;
    const engine::SamplerChannel* findClipChannel() const noexcept;

    void configureKnob(juce::Slider& slider, double min, double max, double step, double resetVal,
                       const juce::String& tooltip, std::function<void()> onChange,
                       juce::Colour ringColour, std::function<juce::String(double)> formatter = {});
    void showReadout(const juce::String& title, const juce::String& value);
    void updateIdleReadout();
    void emitEdit(bool commit);
    void setStatus(const juce::String& message);
    void refreshTargetOutputsAndList();
    void updateToolbarState();
    void applyColoursToWidgets();

    void showColourMenu();
    void showOptionsMenu();
    void showAddTargetMenu();
    void openScaleLevelsPrompt();
    void openDecimatePrompt();
    void openCreateSequencePrompt();
    void openAnalyzeAudioChooser();
    void copyStateToClipboard();
    void pasteStateFromClipboard();

    int channelId {};
    engine::Project& project;

    const WorkspaceTheme* activeTheme { nullptr };
    workspace::PluginColours colors { workspace::resolvePluginColours(workspace::palettes.front()) };
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };

    bool dragging { false };
    bool syncing { false };
    int selectedTargetIndex { -1 };

    engine::AutomationTelemetry liveTelemetry {};
    double livePlayheadTick { -1.0 };
    bool livePlaying { false };
    std::vector<double> liveTargetOutputs;
    struct CachedTargetFormula
    {
        juce::String formula;
        engine::AutomationFormulaBytecode bytecode;
        bool valid { false };
    };
    std::vector<CachedTargetFormula> cachedTargetFormulas;

    std::unique_ptr<ClipLookAndFeel> clipLook;
    std::vector<std::pair<juce::Slider*, std::unique_ptr<juce::MouseListener>>> sliderHooks;

    // Header bar
    std::unique_ptr<LedToggle> onLed;
    std::unique_ptr<ColourSwatchButton> colourSwatchBtn;
    juce::Label clipNameLabel;
    juce::String readoutText { "READY" };
    juce::Rectangle<int> readoutBounds;
    std::unique_ptr<LcdSpinner> rootNoteSpinner;
    juce::Label rootNoteLbl;

    // Synchronized Mini-Spline Canvas
    std::unique_ptr<SplineCanvas> splineCanvas;

    // Module 1: Output Range & Time
    juce::Label mod1TitleLbl;
    juce::Slider minKnob, maxKnob, timeKnob;
    juce::Label minLbl, maxLbl, timeLbl;
    std::array<juce::Rectangle<int>, 4> telemetryCells;

    // Module 2: Built-In LFO & Options DSP
    juce::Label mod2TitleLbl;
    std::unique_ptr<LedToggle> lfoEnableLed;
    juce::TextButton lfoModeBtn { "Multiply" };
    juce::Slider lfoSpdKnob, lfoTensKnob, lfoSkewKnob, lfoPwKnob, lfoLvlKnob;
    juce::Label lfoSpdLbl, lfoTensLbl, lfoSkewLbl, lfoPwLbl, lfoLvlLbl;
    juce::TextButton optionsBtn { "Options" };
    juce::TextButton copyPillBtn { "Copy" };
    juce::TextButton pastePillBtn { "Paste" };
    juce::TextButton flipPillBtn { "Flip" };
    juce::TextButton normPillBtn { "Norm" };
    juce::TextButton smoothPillBtn { "Smooth" };
    juce::TextButton seqPillBtn { "Seq" };
    juce::TextButton analyzePillBtn { "Analyze" };

    // Module 3: Target Links (1-to-N Fan-Out)
    juce::Label mod3TitleLbl;
    juce::TextButton addTargetBtn { "+" };
    juce::TextButton removeTargetBtn { "x" };
    juce::TextButton editFormulaBtn { "Formula" };
    juce::TextButton locateBtn { "Locate" };
    juce::TextButton animateBtn { "Animate" };
    juce::TextButton convertEventsBtn { "Convert to Events" };
    juce::TextButton selectPlaylistBtn { "Select in Playlist" };
    std::unique_ptr<TargetLinksModel> targetListModel;
    juce::ListBox targetListBox;

    // Async / owned sub-windows (safely cancelled/closed in destructor)
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<MappingFormulaWindow> formulaWindow;
    std::unique_ptr<OptionPromptWindow> promptWindow;
};

/**
 * Floating non-modal PluginWindowFrame hosting an AutomationClipEditor.
 */
class AutomationClipWindow final : public PluginWindowFrame
{
public:
    AutomationClipWindow(const juce::String& title,
                         std::unique_ptr<AutomationClipEditor> content,
                         PluginWindowHost* host = nullptr,
                         const WorkspaceTheme* theme = nullptr);
    AutomationClipWindow(int channelId, engine::Project& project);
    ~AutomationClipWindow() override;

    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress& key) override;

    AutomationClipEditor* getEditor() const noexcept;
    AutomationClipEditor& editor();
    void updateTitle(const juce::String& channelName);

    void syncFromProject();
    void updateLiveTelemetry(const engine::AutomationTelemetry& telemetry,
                             double playheadLocalTick,
                             bool playing,
                             const std::vector<double>& targetOutputs);
    bool isEditing() const noexcept;
    void finishGesture();

    std::function<bool(const juce::KeyPress&)> onShortcut;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
} // namespace musika::ui
