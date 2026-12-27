// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Project.h"
#include "../engine/SamplerSettings.h"
#include "AutomationUiHelper.h"
#include "PluginWindowFrame.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

namespace musika::ui
{
class ChannelSamplerEditor final : public juce::Component,
                                   public juce::FileDragAndDropTarget
{
public:
    enum class Tab { smp = 0, ins, misc };
    enum class PrecomputedPage { tools = 0, valve };

    ChannelSamplerEditor(int channelId,
                         const juce::String& channelName,
                         const juce::File& file,
                         std::shared_ptr<const engine::Sample> rawSample,
                         std::shared_ptr<const engine::Sample> cachedSample,
                         const engine::MixSettings& mix,
                         int destination,
                         int busCount,
                         double projectBpm,
                         const engine::SamplerSettings& settings);
    ~ChannelSamplerEditor() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    void syncFromChannel(const juce::String& channelName,
                         const juce::File& file,
                         std::shared_ptr<const engine::Sample> rawSample,
                         std::shared_ptr<const engine::Sample> cachedSample,
                         const engine::MixSettings& mix,
                         int destination,
                         int busCount,
                         double projectBpm,
                         const engine::SamplerSettings& settings);
    void updateBusCount(int busCount);
    void setProcessing(bool isProcessing);
    bool isProcessing() const noexcept { return processingState; }
    void applyTheme(const WorkspaceTheme& theme);
    void finishGesture();
    bool isEditing() const noexcept { return dragging; }
    int getChannelId() const noexcept { return channelId; }

    void animateTarget(const engine::AutomationTarget&);
    void repaintAutomationIndicators();

    // Programmatic & test helpers
    void setTab(Tab tab);
    Tab getTab() const noexcept { return activeTab; }
    void setPrecomputedPage(PrecomputedPage page);
    PrecomputedPage getPrecomputedPage() const noexcept { return activePrePage; }
    bool isPrecomputedEnabled() const noexcept { return !model.keepOnDisk; }
    float waveformOffsetForX(int x) const noexcept;
    const engine::SamplerSettings& getSettings() const noexcept { return model; }

    std::function<void(const engine::MixSettings&, int destination, const engine::SamplerSettings&, bool commit)> onEdit;
    std::function<void(const juce::File&)> onLoadFile;
    std::function<void(const juce::File&)> onLocateInBrowser;
    std::function<void(const juce::File&)> onOpenInExternalEditor;
    std::function<void()> onUnloadSample;
    std::function<void(float normalizedOffset)> onAuditionAt;
    std::function<void()> onStopAudition;
    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;

private:
    enum class ColourRole { signal = 0, warn, audio, crit };

    class SamplerLookAndFeel;
    class IconButton;
    class LedToggle;
    class LcdSpinner;
    class WaveformView;
    class EnvelopePlot;

    void initLabel(juce::Label& lbl, const juce::String& text, bool isInk,
                   juce::Justification just = juce::Justification::centred, float size = 10.0f);
    void configureKnob(juce::Slider& slider, double min, double max, double step, double resetVal,
                       const juce::String& tooltip, std::function<void()> onChange,
                       ColourRole ringRole = ColourRole::signal,
                       std::function<juce::String(double)> formatter = {});
    void showReadout(const juce::String& title, const juce::String& value);
    void updateIdleReadout();
    void emitEdit(bool commit);
    void refreshUiFromModel();
    void showTimeMenu(juce::Component& anchor);
    std::optional<engine::AutomationTarget> targetForSlider(const juce::Slider* s) const;

    int channelId {};
    juce::String channelName;
    juce::File sampleFile;
    std::shared_ptr<const engine::Sample> rawSample;
    std::shared_ptr<const engine::Sample> cachedSample;
    engine::MixSettings mix;
    int destination {};
    int totalBuses { 5 };
    double bpm { 130.0 };
    engine::SamplerSettings model;

    Tab activeTab { Tab::smp };
    PrecomputedPage activePrePage { PrecomputedPage::tools };
    int insTarget { 1 }; // 0=Pan, 1=Vol, 2=ModX, 3=ModY, 4=Pitch
    bool dragging { false };
    bool syncing { false };
    bool processingState { false };
    AutomationFlashState flashState;

    workspace::PluginColours colors { workspace::resolvePluginColours(workspace::palettes.front()) };
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };

    std::unique_ptr<SamplerLookAndFeel> samplerLook;
    std::vector<std::pair<juce::Slider*, std::unique_ptr<juce::MouseListener>>> sliderHooks;
    std::vector<std::pair<juce::Slider*, ColourRole>> knobRingRoles;
    std::vector<juce::Label*> inkLabels;
    std::vector<juce::Label*> secLabels;

    // Header bar
    std::array<std::unique_ptr<IconButton>, 3> tabButtons;
    juce::String readoutText { "READY" };
    juce::Rectangle<int> readoutBounds;
    std::unique_ptr<LedToggle> onLed;
    juce::Slider panKnob, volKnob, pitchKnob;
    std::unique_ptr<LcdSpinner> rangeSpinner, trackSpinner;
    juce::Label panLbl, volLbl, pitchLbl, rangeLbl, trackLbl;

    // SMP Page
    juce::Component smpPage;
    juce::Label fileTitle, fileNameLbl, contentTitle, declickLbl, playbackTitle, stretchTitle, stretchModeLbl, preTitle;
    std::unique_ptr<IconButton> browseBtn, locateBtn, unloadBtn, stopAuditionBtn;

    std::unique_ptr<LedToggle> keepOnDiskLed, loadRegionsLed, resampleLed, loadSlicesLed;
    juce::ComboBox declickBox;

    juce::Slider startOffsetKnob, loopStartKnob, loopEndKnob;
    juce::Label startOffsetLbl, loopStartLbl, loopEndLbl;
    std::unique_ptr<LedToggle> useLoopLed, pingPongLed;

    juce::Slider tsPitchKnob, tsMulKnob, tsTimeKnob, formantKnob;
    juce::Label tsPitchLbl, tsMulLbl, tsTimeLbl, formantLbl;
    juce::ComboBox stretchModeBox;

    std::unique_ptr<IconButton> wrenchTabBtn, valveTabBtn;
    juce::Component preToolsGroup, preValveGroup;
    std::unique_ptr<LedToggle> dcOffsetLed, revPolarityLed, normalizeLed, fadeStereoLed, reverseLed, swapStereoLed;
    juce::Slider smpStartKnob, smpLengthKnob, fadeInKnob, fadeOutKnob, crossfadeKnob, trimKnob;
    juce::Label smpStartLbl, smpLengthLbl, fadeInLbl, fadeOutLbl, crossfadeLbl, trimLbl;

    juce::Slider boostKnob, eqKnob, rmMixKnob, rmFreqKnob, cutKnob, resKnob, reverbKnob, delayKnob, pogoKnob;
    juce::Label boostLbl, eqLbl, rmMixLbl, rmFreqLbl, cutLbl, resLbl, reverbLbl, delayLbl, pogoLbl;
    std::unique_ptr<LedToggle> clipLed, reverbHallLed;

    std::unique_ptr<WaveformView> waveformView;

    // INS Page
    juce::Component insPage;
    std::array<juce::TextButton, 5> insTargetBtns;
    std::unique_ptr<EnvelopePlot> envPlot;
    std::unique_ptr<LedToggle> envEnableLed, lfoEnableLed, lfoTempoLed, filterEnableLed;
    juce::Slider envDelKnob, envAttKnob, envHoldKnob, envDecKnob, envSusKnob, envRelKnob, envAmtKnob;
    juce::Label envDelLbl, envAttLbl, envHoldLbl, envDecLbl, envSusLbl, envRelLbl, envAmtLbl;
    juce::Slider lfoSpdKnob, lfoAmtKnob, lfoAttKnob;
    juce::Label lfoSpdLbl, lfoAmtLbl, lfoAttLbl;
    juce::ComboBox filterTypeBox;
    juce::Slider filterCutKnob, filterResKnob;
    juce::Label filterTitle, filterCutLbl, filterResLbl;

    // MISC Page
    juce::Component miscPage;
    juce::Label miscChokeTitle, cutLblMisc, cutByLblMisc, polyLblMisc, rootTitle, slideLbl;
    std::unique_ptr<LcdSpinner> cutGroupSpinner, cutBySpinner, maxPolySpinner, rootNoteSpinner;
    std::unique_ptr<LedToggle> portamentoLed;
    juce::Slider slideKnob;

    std::unique_ptr<juce::FileChooser> fileChooser;
};

class ChannelSamplerWindow final : public PluginWindowFrame
{
public:
    ChannelSamplerWindow(const juce::String& title,
                         std::unique_ptr<ChannelSamplerEditor> content,
                         PluginWindowHost* host = nullptr,
                         const WorkspaceTheme* theme = nullptr);
    ~ChannelSamplerWindow() override;

    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress& key) override;
    ChannelSamplerEditor& editor();
    void updateTitle(const juce::String& channelName, int destination, const juce::String& busDisplayName = {});

    std::function<bool(const juce::KeyPress&)> onShortcut;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
} // namespace musika::ui
