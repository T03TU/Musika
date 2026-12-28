// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "PluginWindowFrame.h"
#include "../engine/Pattern.h"
#include "../octaform/Catalog.h"
#include "../octaform/Effects.h"
#include "../octaform/Engine.h"
#include "../octaform/Patch.h"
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
class OctaformEditor final : public juce::Component, private juce::Timer
{
public:
    enum class View { workstation = 0, gm1Bank = 1, drums = 2, sub808 = 3, spec = 4 };
    enum class VizMode { waveform = 0, spectrum = 1, stereoScope = 2, vector = 3 };

    struct Performance
    {
        std::optional<double> audioLoad;
        std::optional<std::size_t> residentBytes;
    };

    explicit OctaformEditor(std::shared_ptr<const octaform::Patch> patch, double sampleRate);
    ~OctaformEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;

    void finishGesture();
    void releaseKeys();
    bool isEditing() const noexcept { return dragging; }

    void setChannelId(int id) noexcept { channelId = id; }
    int getChannelId() const noexcept { return channelId; }
    void setPatch(std::shared_ptr<const octaform::Patch> patch);
    void applyTheme(const WorkspaceTheme& theme);

    // Programmatic view and preset helpers
    void setView(View view);
    View currentView() const noexcept { return activeView; }
    void setVizMode(VizMode mode);
    VizMode currentVizMode() const noexcept { return vizMode; }
    void setWorkstationSubTab(int index);
    void setDrumsSubTab(int index);
    void setSpecSubTab(int index);
    void loadPresetByGlobalIndex(int globalIndex, bool commit = true);
    void triggerPanic();
    const octaform::Patch& currentPatch() const noexcept { return model; }

    std::function<void(std::shared_ptr<const octaform::Patch>, bool commit)> onEdit;
    std::function<void(int pitch, int velocity)> onPreview;
    std::function<void(std::vector<engine::MidiNoteEvent> notes, bool isDrum)> onSendNotesToPianoRoll;
    std::function<void()> onPanic;
    std::function<std::size_t(float* left, float* right, std::size_t maxFrames)> readScope;
    std::function<const octaform::EngineTelemetry*()> readTelemetry;
    std::function<Performance()> readPerformance;

private:
    class Look;
    class ScopeCanvas;
    class EnvelopeCanvas;
    class KeyboardStrip;
    class DrumGridCanvas;
    class DiagramCanvas;
    class QuickPresetModel;
    class GmTableModel;
    class Map47Model;

    struct ScheduledNote
    {
        int pitch {};
        double offTimeMs {};
    };

    struct PhraseEvent
    {
        int pitch {};
        int velocity {};
        double triggerMs {};
        double durationMs {};
        bool sent {};
    };

    void timerCallback() override;
    void beginGesture();
    void emitPatch(bool commit);
    void syncAllControlsFromModel();
    void syncMacroLabels();
    void syncPresetMeta();
    void syncKeyboardState();
    void syncGmInspector();
    void syncDrumControls();
    void syncSub808Controls();
    void rebuildQuickList();
    void rebuildGmList();
    void rebuildMap47List();
    void previewNoteOn(int pitch, int velocity, double autoOffMs = 0.0);
    void previewNoteOff(int pitch);
    void playDemoPhrase();
    void playDrumGroove();
    void stopAllPlayback();
    void sendDrumPatternToHost();
    void sendSub808PatternToHost();
    void loadDrumPatternPreset(int index);
    void loadSub808PatternPreset(int index);
    void layoutWorkstation(juce::Rectangle<int> area);
    void layoutGm1Bank(juce::Rectangle<int> area);
    void layoutDrums(juce::Rectangle<int> area);
    void layoutSub808(juce::Rectangle<int> area);
    void layoutSpec(juce::Rectangle<int> area);
    void updateActiveViewVisibility();
    int activeGlobalPresetIndex() const noexcept;
    void updateActivityDot(const octaform::EngineTelemetry* telemetry);
    void updatePerformanceReadout();
    void advanceSequencers(double nowMs);
    void advanceDrumStep(int step);
    void advanceSub808Step(int step);
    void stepOctave(int delta);
    bool handleQwertyNoteKey(int keyCode, bool down);
    void refreshThemeColours();

    workspace::PluginColours colors { workspace::resolvePluginColours(workspace::palettes.front()) };
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
    std::unique_ptr<Look> look;
    std::shared_ptr<const octaform::Patch> published;
    octaform::Patch model;
    double rate { 48000.0 };
    int channelId { 0 };

    View activeView { View::workstation };
    VizMode vizMode { VizMode::waveform };
    int wsSubTab { 0 };    // 0=AHDSR, 1=FX, 2=Quick Browser
    int drumsSubTab { 0 }; // 0=Core 12+Seq, 1=47-Key Map
    int specSubTab { 0 };  // 0=Pipeline, 1=Physics/Cutout, 2=MIDI, 3=C++20

    bool dragging { false };
    bool pendingCommit { false };
    int previewVelocity { 96 };
    bool audioActive { false };
    bool audioReady { true };
    int lastPlayedMidi { -1 };
    float lastPeakDb { -60.0f };
    std::uint8_t lastChokeSeen { 0 };
    float last808HzSeen { 43.65f };
    float lastDisplayed808Hz { -1.0f };
    int lastActiveVoices { 0 };
    juce::uint32 lastPerformanceRead { 0 };
    int lastPerfTier { 0 }; // 0=normal, 1=warn(amber), 2=crit(coral)
    bool hadAudioLastTick { false };
    std::optional<double> lastAudioLoad;
    std::optional<std::size_t> lastResidentBytes;
    juce::String lastPerfText;

    std::set<int> heldKeys;
    std::vector<std::pair<int, int>> heldQwertyKeys; // { keyCode, midiPitch }
    std::vector<ScheduledNote> autoOffNotes;
    std::vector<PhraseEvent> phraseEvents;

    // Sequencer state
    bool drumSeqPlaying { false };
    int drumSeqStep { -1 };
    double drumSeqNextMs { 0.0 };
    double drumSeqBpm { 110.0 };
    float drumSeqSwing { 0.12f };
    int drumPatternIndex { 0 };
    std::array<std::array<std::uint8_t, octaform::seqSteps>, octaform::drumSeqLanes> drumSteps {};

    bool subSeqPlaying { false };
    int subSeqStep { -1 };
    double subSeqNextMs { 0.0 };
    double subSeqBpm { 140.0 };
    bool subBackingDrums { true };
    int subPatternIndex { 0 };
    std::array<octaform::Sub808Step, octaform::seqSteps> subSteps {};

    // Top bar
    std::array<juce::TextButton, 5> navButtons;
    juce::Label activePresetPill;
    juce::Label perfLabel;
    juce::TextButton panicButton { "Panic / Stop" };

    // View 1: Workstation
    juce::Component wsView;
    juce::Label wsProgTag, wsPresetTitle, wsVelLabel, wsOctaveLabel, wsMidiReadout;
    juce::TextButton wsPrevBtn { "<" }, wsNextBtn { ">" }, wsDemoBtn { "Demo Phrase" }, wsSustainBtn { "Sustain: OFF" };
    juce::ComboBox wsPresetBox;
    juce::Slider wsVelSlider;
    std::array<juce::TextButton, 4> vizButtons;
    juce::ToggleButton wsCutoutToggle { "GM 11 kHz Cutout" };
    std::unique_ptr<ScopeCanvas> wsScope;
    std::array<juce::Slider, octaform::macroCount> macroSliders;
    std::array<juce::Label, octaform::macroCount> macroLabels;
    std::array<juce::Label, octaform::macroCount> macroValues;
    std::array<juce::TextButton, 3> wsSubButtons;

    // Workstation sub-tab 0: AHDSR
    juce::Component wsEnvPane;
    std::unique_ptr<EnvelopeCanvas> volEnvCanvas, fltEnvCanvas;
    std::array<juce::Slider, 5> volEnvSliders, fltEnvSliders;
    std::array<juce::Label, 5> volEnvLabels, fltEnvLabels, volEnvVals, fltEnvVals;

    // Workstation sub-tab 1: Master FX
    juce::Component wsFxPane;
    juce::ToggleButton fxSatToggle { "Analog Saturation" }, fxChorusToggle { "Stereo Chorus" },
                       fxDelayToggle { "Tempo Echo" }, fxReverbToggle { "Concert Hall" },
                       fxLimiterToggle { "Soft Limiter" };
    juce::Slider fxSatDrive, fxSatTone, fxChorusRate, fxChorusMix,
                 fxDelayTime, fxDelayFeedback, fxDelayMix,
                 fxReverbMix, fxLimiterThresh, fxMasterGain;
    std::array<juce::Label, 10> fxLabels, fxVals;

    // Workstation sub-tab 2: Quick Preset Browser
    juce::Component wsQuickPane;
    std::array<juce::TextButton, 4> quickFilterBtns;
    int quickFilter { 0 }; // 0=All, 1=Melodic, 2=Drum, 3=808
    juce::TextEditor quickSearch;
    std::vector<int> quickFilteredIndices;
    std::unique_ptr<QuickPresetModel> quickModel;
    juce::ListBox quickList;
    juce::TextButton quickLoadBtn { "Load Selected" }, quickAuditionBtn { "Audition" };

    // Bottom keyboard
    juce::TextButton octDownBtn { "-" }, octUpBtn { "+" };
    std::unique_ptr<KeyboardStrip> keyboard;

    // View 2: GM1 Bank (128)
    juce::Component gmView;
    juce::TextEditor gmSearch;
    std::array<juce::TextButton, octaform::gmFamilyCount + 1> gmFamilyBtns; // 0 = All, 1..16 = families
    int gmSelectedFamily { -1 }; // -1 = all
    std::vector<int> gmFilteredPrograms; // 1-based GM program numbers
    int gmSelectedProgram { 1 };
    std::unique_ptr<GmTableModel> gmModel;
    juce::ListBox gmList;
    juce::Label gmInsProg, gmInsName, gmInsModel, gmInsExc, gmInsRes, gmInsHarm, gmInsMacros;
    juce::TextButton gmAuditionBtn { "Audition" }, gmPhraseBtn { "Play Musical Phrase" }, gmLoadBtn { "Load into Workstation" };

    // View 3: Drums & Percussion
    juce::Component drumsView;
    std::array<juce::TextButton, octaform::drumKitCount> drumKitBtns;
    juce::Slider drumRoomSlider, drumWidthSlider, drumGlueSlider;
    juce::Label drumRoomLabel, drumWidthLabel, drumGlueLabel;
    juce::Label drumRoomVal, drumWidthVal, drumGlueVal;
    juce::TextButton drumGrooveBtn { "Play Kit Groove" };
    std::array<juce::TextButton, 2> drumsSubBtns;

    // Drums sub-tab 0: Core 12 + 6-Lane 16-Step
    juce::Component drumsCorePane;
    std::array<juce::TextButton, octaform::drumCorePadCount> drumPadBtns;
    std::unique_ptr<DrumGridCanvas> drumGrid;
    juce::TextButton drumPlayBtn { "Play" }, drumClearBtn { "Clear" }, drumSendBtn { "Send to Piano Roll" };
    juce::Slider drumBpmSlider, drumSwingSlider;
    juce::Label drumBpmLabel, drumSwingLabel;
    std::array<juce::TextButton, octaform::drumPatternCount> drumPatternBtns;

    // Drums sub-tab 1: 47-Key Map
    juce::Component drumsMapPane;
    std::array<juce::TextButton, 6> map47CatBtns; // 0=All, 1..5=DrumCategory
    int map47Category { -1 };
    std::vector<int> map47FilteredNotes;
    std::unique_ptr<Map47Model> map47Model;
    juce::ListBox map47List;
    juce::Label map47ChokeReadout;

    // View 4: 808 Sub Lab
    juce::Component subView;
    std::array<juce::TextButton, octaform::sub808PresetCount> subPresetBtns;
    std::unique_ptr<ScopeCanvas> subScope;
    juce::Label subHzReadout;
    juce::ToggleButton subMonoToggle { "Cut Itself (Mono 4ms)" }, subXoverToggle { "90 Hz Sub-Safe Crossover" };
    std::array<juce::TextButton, 5> subSatBtns;
    std::array<juce::Slider, 8> subSculptSliders;
    std::array<juce::Label, 8> subSculptLabels, subSculptVals;
    std::array<juce::TextButton, 13> subPadBtns; // MIDI 24..36 (C1..C2)
    std::array<juce::TextButton, octaform::seqSteps> subStepTrigBtns;
    std::array<juce::ComboBox, octaform::seqSteps> subStepNoteBoxes;
    std::array<juce::TextButton, octaform::seqSteps> subStepSlideBtns;
    juce::TextButton subPlayBtn { "Play" }, subSendBtn { "Send to Piano Roll" };
    juce::ToggleButton subBackingToggle { "Backing Drums" };
    juce::Slider subBpmSlider;
    juce::Label subBpmLabel;
    std::array<juce::TextButton, octaform::sub808PatternCount> subPatternBtns;

    // View 5: Architecture & Spec
    juce::Component specView;
    std::array<juce::TextButton, 4> specSubBtns;
    juce::Component specPipePane, specPhysPane, specMidiPane, specCppPane;
    std::unique_ptr<DiagramCanvas> specPipeDiagram, specCutoutDiagram, specMidiDiagram;
    juce::TextEditor specCodeBox;
    std::array<juce::ToggleButton, 10> specChecklist;

    // Shared analyzer buffer (UI thread only)
    static constexpr int scopeSamples = 1024;
    std::array<float, scopeSamples> scopeL {};
    std::array<float, scopeSamples> scopeR {};
    std::array<float, scopeSamples * 2> fftBuf {};
    juce::dsp::FFT fft { 10 }; // 1024-point FFT
    std::array<float, scopeSamples> hannWindow {};
    std::size_t scopeValidCount { 0 };
};

class OctaformWindow final : public PluginWindowFrame
{
public:
    OctaformWindow(const juce::String& title,
                   std::unique_ptr<OctaformEditor> content,
                   PluginWindowHost* host = nullptr,
                   const WorkspaceTheme* theme = nullptr);
    ~OctaformWindow() override;

    void closeButtonPressed() override;
    void activeWindowStatusChanged() override;
    bool keyPressed(const juce::KeyPress&) override;

    OctaformEditor& editor();
    std::function<bool(const juce::KeyPress&)> onShortcut;
    std::function<void()> onDeactivate;

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override;
};
} // namespace musika::ui
