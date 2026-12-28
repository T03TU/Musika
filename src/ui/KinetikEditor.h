// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "PluginWindowFrame.h"
#include "../kinetik/Engine.h"
#include "../kinetik/KitImporter.h"
#include "../kinetik/Patch.h"
#include "../kinetik/SampleBank.h"
#include <juce_dsp/juce_dsp.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace musika::ui
{
class KinetikEditor final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer
{
public:
    enum class View { pads = 0, padEditor = 1, busFx = 2, mapper = 3 };

    struct Performance
    {
        std::optional<double> audioLoad;
        std::optional<std::size_t> residentBytes;
        std::optional<std::size_t> sampleBytes;
    };

    explicit KinetikEditor(std::shared_ptr<const kinetik::Patch> patch, double sampleRate);
    ~KinetikEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    void finishGesture();
    void releaseKeys();
    bool isEditing() const noexcept { return dragging; }

    void setChannelId(int id) noexcept { channelId = id; }
    int getChannelId() const noexcept { return channelId; }
    void setPatch(std::shared_ptr<const kinetik::Patch> patch);
    void applyTheme(const WorkspaceTheme& theme);

    // Programmatic view, bank, and kit helpers
    void setView(View view);
    View currentView() const noexcept { return activeView; }
    void setActiveBank(int bank);
    int activeBank() const noexcept { return model.activeBank; }
    void selectPad(int padIndex);
    int selectedPad() const noexcept { return selectedPadIdx; }
    void loadFactoryKit(int kitIndex, bool commit = true);
    void importFolder(const juce::File& folder);
    void loadSingleFileIntoPad(int padIndex, const juce::File& file);
    void resetPadToDefault(int padIndex);
    void triggerPanic();
    void refreshTelemetryNow();
    const kinetik::Patch& currentPatch() const noexcept { return model; }

    // Host callbacks
    std::function<void(std::shared_ptr<const kinetik::Patch>, bool commit)> onEdit;
    std::function<void(int pitch, int velocity)> onPreview;
    std::function<void()> onPanic;
    std::function<void(const kinetik::Patch&)> onRequestAudioReload;
    std::function<std::size_t(float* left, float* right, std::size_t maxFrames)> readScope;
    std::function<const kinetik::EngineTelemetry*()> readTelemetry;
    std::function<Performance()> readPerformance;
    std::function<std::shared_ptr<const kinetik::PadAudioSet>()> readAudioSet;

private:
    class Look;
    class PadButton;
    class WaveformCanvas;
    class AhdsrCanvas;
    class ScopeCanvas;
    class MapperTableModel;

    struct ScheduledNote
    {
        int pitch {};
        double offTimeMs {};
    };

    struct MapperRow
    {
        bool isIssue { false };
        std::size_t issueIndex { 0 };
        int mappedPadIndex { -1 };
        int mappedVariantIndex { -1 };
        juce::String displayName;
        juce::String sourcePath;
        kinetik::PadCategory category { kinetik::PadCategory::custom };
        kinetik::MatchConfidence confidence { kinetik::MatchConfidence::high };
        juce::String reason;
        int assignedPadIndex { -1 };
    };

    void timerCallback() override;
    void beginGesture();
    void emitPatch(bool commit);
    void requestAudioReload();

    void syncAllControlsFromModel();
    void syncTopBar();
    void syncBanner();
    void syncPadsView();
    void syncVariantBox(int slot, int padIndex);
    void syncQuickStrip();
    void syncPadEditor();
    void syncBusFx();
    void rebuildMapperRows();

    void layoutTopBar();
    void layoutBanner(juce::Rectangle<int>& area);
    void layoutPadsView(juce::Rectangle<int> area);
    void layoutPadEditorView(juce::Rectangle<int> area);
    void layoutBusFxView(juce::Rectangle<int> area);
    void layoutMapperView(juce::Rectangle<int> area);
    void updateActiveViewVisibility();

    void openImportFolderChooser();
    void openLoadWavChooser(int padIndex);
    void showPadContextMenu(int padIndex, juce::Component* target);

    void previewPad(int padIndex, int velocity, double autoOffMs = 0.0);
    void previewNoteOn(int pitch, int velocity, double autoOffMs = 0.0);
    void previewNoteOff(int pitch);
    void advanceAutoOffs(double nowMs);
    bool handleQwertyPadKey(int keyCode, bool down);
    int padIndexAtEditorPoint(int x, int y) const noexcept;
    int unresolvedIssueCount() const noexcept;
    int missingCorePadCount() const noexcept;
    bool shouldShowBanner() const noexcept;

    void updateTelemetry(const kinetik::EngineTelemetry* telemetry);
    void updatePerformanceReadout(bool force = false);
    void applyControlColours();

    workspace::PluginColours colors { workspace::resolvePluginColours(workspace::palettes.front()) };
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
    std::unique_ptr<Look> look;
    std::shared_ptr<const kinetik::Patch> published;
    kinetik::Patch model;
    double rate { 48000.0 };
    int channelId { 0 };

    View activeView { View::pads };
    int selectedPadIdx { 0 };
    int busVizMode { 0 }; // 0 = Waveform, 1 = Spectrum
    bool mapperShowAll { false };
    bool bannerDismissed { false };
    juce::String lastBannerSourceFolder;
    juce::String importStatusMessage;

    bool dragging { false };
    bool pendingCommit { false };
    int dragHoverPadSlot { -1 };
    bool dragHoverFolder { false };

    // Live telemetry / perf pill state
    bool audioActive { false };
    bool hadAudioLastTick { false };
    int lastActiveVoices { 0 };
    std::uint64_t lastVoicesStolen { 0 };
    float lastLimiterGrDb { 0.0f };
    std::optional<double> lastAudioLoad;
    std::optional<std::size_t> lastResidentBytes;
    std::optional<std::size_t> lastSampleBytes;
    juce::uint32 lastPerformanceRead { 0 };
    int lastPerfTier { 0 }; // 0 = neutral, 1 = amber, 2 = coral
    juce::String lastPerfText;
    std::array<float, kinetik::totalPads> displayedPadLevels {};
    std::array<float, kinetik::padsPerBank> prevPadLevels {};

    std::set<int> heldPitches;
    std::vector<std::pair<int, int>> heldQwertyKeys; // { keyCode, midiPitch }
    std::vector<ScheduledNote> autoOffNotes;

    std::unique_ptr<juce::FileChooser> activeChooser;

    // Top bar (56 px)
    juce::ComboBox kitSelector;
    juce::TextButton importKitBtn { "Import Kit Folder..." };
    juce::TextButton bankABtn { "Bank A" };
    juce::TextButton bankBBtn { "Bank B" };
    std::array<juce::TextButton, 4> navButtons;
    juce::Label perfLabel;
    juce::TextButton panicBtn { "Panic / Stop" };

    // Warning banner (shown conditionally)
    juce::Component warningBanner;
    juce::Label bannerLabel;
    juce::TextButton bannerReviewBtn { "Review & Assign" };
    juce::TextButton bannerDismissBtn { "X" };

    // View 0: Pads (4x4 MPC bottom-to-top + bottom Quick Strip)
    juce::Component padsView;
    std::array<juce::ComboBox, kinetik::padsPerBank> variantBoxes;
    std::array<std::unique_ptr<PadButton>, kinetik::padsPerBank> padButtons;

    juce::Component quickStrip;
    juce::Label qsTitleLabel;
    juce::TextButton qsEditBtn { "Edit Pad ->" };
    std::unique_ptr<WaveformCanvas> qsWaveform;
    std::array<juce::Slider, 5> qsSliders; // Gain, Pan, Tune, Decay, Cutoff
    std::array<juce::Label, 5> qsLabels;
    std::array<juce::Label, 5> qsValues;
    juce::Label qsChokeLabel;
    juce::ComboBox qsChokeBox;
    juce::ToggleButton qsOneShotToggle { "One-Shot" };
    juce::ToggleButton qsReverseToggle { "Reverse" };

    // View 1: Pad Editor
    juce::Component padEditorView;
    juce::TextButton pePrevBtn { "<" };
    juce::TextButton peNextBtn { ">" };
    juce::ComboBox pePadBox;
    juce::TextButton peAuditionBtn { "Audition" };
    juce::TextButton peLoadWavBtn { "Load WAV..." };
    juce::TextButton peResetBtn { "Reset Pad" };
    juce::Label peSampleInfoLabel;
    std::unique_ptr<WaveformCanvas> peWaveform;
    juce::Label peTrimLabel;

    std::unique_ptr<AhdsrCanvas> peEnvCanvas;
    std::array<juce::Slider, 5> peEnvSliders; // A, H, D, S, R
    std::array<juce::Label, 5> peEnvLabels;
    std::array<juce::Label, 5> peEnvValues;
    juce::ToggleButton peOneShotToggle { "One-Shot" };
    juce::ToggleButton peReverseToggle { "Reverse" };
    juce::ToggleButton peMuteToggle { "Mute" };
    juce::ToggleButton peSoloToggle { "Solo" };

    juce::Slider peTuneSlider, peFineSlider;
    juce::Label peTuneLabel, peTuneVal, peFineLabel, peFineVal;
    juce::ToggleButton peFilterToggle { "Filter Enable" };
    juce::ComboBox peFilterTypeBox;
    juce::Slider peCutoffSlider, peResoSlider;
    juce::Label peCutoffLabel, peCutoffVal, peResoLabel, peResoVal;
    juce::Slider peGainSlider, pePanSlider, peDriveSlider, peVelSensSlider;
    juce::Label peGainLabel, peGainVal, pePanLabel, pePanVal;
    juce::Label peDriveLabel, peDriveVal, peVelSensLabel, peVelSensVal;
    juce::Label peChokeLabel, peMidiNoteLabel;
    juce::ComboBox peChokeBox;
    juce::Slider peMidiNoteSlider;
    juce::Label peMidiNoteVal;

    // View 2: Bus FX
    juce::Component busFxView;
    std::array<juce::Slider, 7> busSliders; // Gain, Pan, Drive, Tone Tilt, Glue Comp, Room Mix, Limiter Thresh
    std::array<juce::Label, 7> busLabels;
    std::array<juce::Label, 7> busValues;
    juce::ToggleButton busLimiterToggle { "Soft Limiter" };
    juce::Label busLimiterGrLabel;
    juce::Label busVelCurveLabel;
    juce::ComboBox busVelCurveBox;
    std::array<juce::TextButton, 2> busVizBtns;
    juce::Label busScopeMetaLabel;
    std::unique_ptr<ScopeCanvas> busScope;

    // View 3: Unmapped / Map
    juce::Component mapperView;
    juce::TextButton mapNeedsReviewBtn { "Needs Review" };
    juce::TextButton mapAllFilesBtn { "All Files" };
    juce::Label mapSummaryLabel;
    juce::TextButton mapImportBtn { "Import Kit Folder..." };
    juce::TextButton mapRestoreBtn { "Restore Built-In Kit" };
    std::unique_ptr<MapperTableModel> mapperModel;
    juce::TableListBox mapperTable;
    std::vector<MapperRow> mapperRows;

    // Shared analyzer buffer (UI thread only)
    static constexpr int scopeSamples = 1024;
    std::array<float, scopeSamples> scopeL {};
    std::array<float, scopeSamples> scopeR {};
    std::array<float, scopeSamples * 2> fftBuf {};
    juce::dsp::FFT fft { 10 };
    std::array<float, scopeSamples> hannWindow {};
    std::size_t scopeValidCount { 0 };
};

class KinetikWindow final : public PluginWindowFrame
{
public:
    KinetikWindow(const juce::String& title,
                  std::unique_ptr<KinetikEditor> content,
                  PluginWindowHost* host = nullptr,
                  const WorkspaceTheme* theme = nullptr);
    ~KinetikWindow() override;

    void closeButtonPressed() override;
    void activeWindowStatusChanged() override;
    bool keyPressed(const juce::KeyPress&) override;

    KinetikEditor& editor();
    std::function<bool(const juce::KeyPress&)> onShortcut;
    std::function<void()> onDeactivate;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
} // namespace musika::ui
