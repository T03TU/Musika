// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/ProjectHistory.h"
#include <thread>
#include "../engine/AudioEngine.h"
#include "../storage/BackupScheduler.h"
#include "../storage/BackupStore.h"
#include "../storage/ExternalTools.h"
#include "../storage/FileSettings.h"
#include "../storage/ProjectSerializer.h"
#include "../storage/UserDataLayout.h"
#include "BrowserPanel.h"
#include "FileSettingsPanel.h"
#include "ChannelRackComponent.h"
#include "ChannelCustomizeDialog.h"
#include "PianoRollComponent.h"
#include "EffectEditor.h"
#include "HexionEditor.h"
#include "OctaformEditor.h"
#include "KinetikEditor.h"
#include "ChannelSamplerEditor.h"
#include "AutomationClipEditor.h"
#include "AutomationUiHelper.h"
#include "MixerComponent.h"
#include "PlaylistComponent.h"
#include "AudioMonitorComponent.h"
#include "TopRibbonComponent.h"
#include "Workspace.h"
#include "WorkspaceTheme.h"
#include "WorkspaceIconButton.h"
#include "WorkspaceShortcuts.h"
#include "TimelineAutoScroller.h"
#include "StepEntry.h"
#include "TypingPiano.h"
#include "PatternRecording.h"
#include "TempoTapperDialog.h"
#include "../engine/Metronome.h"
#include "../plugins/HostedProcessor.h"
#include "PluginWindowFrame.h"

namespace musika::ui
{
class MainContentComponent : public juce::Component, public juce::DragAndDropContainer,
                             private juce::Timer, private juce::FocusChangeListener,
                             private juce::ChangeListener
{
public:
    explicit MainContentComponent(engine::AudioEngine& engine,
                                  bool deferStartup = false,
                                  bool skipAudioDeviceReinit = false);
    ~MainContentComponent() override;
    void runStartupPluginCatalog();
    void startStartupLibraryScan(std::function<void()> onDone);
    void cancelStartupWorkers();
    void runStartupWorkspaceUi();
    void runStartupRoutingAndMidi();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void requestQuit();
    void openProjectFromShell(const juce::File&);
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    WorkspaceTheme& workspaceTheme() noexcept { return theme; }
    const WorkspaceTheme& workspaceTheme() const noexcept { return theme; }
    const juce::Image& getHeaderLogo() const noexcept { return headerLogo; }
    void showRibbonModeMenu(juce::Component* anchor = nullptr);
    void attachPluginWindowHost(juce::Component* ownerWindow);

private:
    using Action = std::function<void()>;
    engine::Sequencer& sequencer() noexcept { return audioEngine.getSequencer(); }
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void startAudioRecordingSession();
    void stopAudioRecordingSession();
    void updateTransport();
    void updateOutputVolume();
    void syncSequencerLoopRange();
    void applyAutoScroll(bool playing, bool song, bool precounting, double beat);
    void showAutoScrollMenu();
    void refreshLoopControls();
    void toggleMetronome();
    void togglePrecount();
    void showMetronomeMenu();
    void showPrecountMenu();
    void showTempoTapper();
    void showTempoMenu();
    void applyMetronomeSettings(bool save = true);
    void refreshMetronomeControls();
    void applyTappedBpm(double newBpm);
    void showEditor(Pane);
    void setupWorkspace();
    void updateWorkspaceNavigation();
    void openChannelPiano(int channel, engine::Tick tick);
    void showFileMenu();
    enum class SettingsPage { workspace, audio, midi, file };
    void showSettings(SettingsPage);
    void showAboutDialog();
    juce::Rectangle<int> pluginWorkspaceScreenBounds() const;
    void showTypingOptions();
    void applyMidiScale();
    void toggleTypingPiano();
    void toggleStepEntry();
    void disarmStepEntry();
    void seekStepEntry(engine::Tick);
    void navigateStepEntry(bool forward);
    void refreshStepEntry();
    void drainMidiInput();
    void toggleRecording();
    void drainRecording();
    void finishRecording();
    void showMidiMappings();
    void handleMidiControl(const engine::LiveMidiEvent&);
    void flushMidiControlChanges(bool force);
    void resetMidiAssignments();
    void releaseTypingKeys(bool all);
    void globalFocusChanged(juce::Component*) override;
    bool canPlayTypingKeys(juce::Component*) const;
    bool handleMidiKey(const juce::KeyPress&);
    bool firstMidiCommandPress(int key);
    void applyWorkspaceTheme();
    void updateHeaderLogo();
    void applyRibbonPreferences();
    void updateAutoHideRibbonState();
    void loadWorkspaceSettings(bool skipAudioDeviceReinit = false);
    void saveWorkspaceSettings();
    void runBackup(bool manualOverwrite);
    void handleBackupDecision(storage::BackupDecision decision);
    void revertToLastBackup();
    void notifyRiskyOperation();
    void launchStartupExternalTools();
    void openFileInExternalEditor(const juce::File& file,
                                  std::optional<storage::ExternalToolSlot> explicitTool = std::nullopt);
    void resetAllSettings();
    void updatePianoControls();
    void togglePanel(bool& expanded);
    void showNoteControl(PianoRollComponent::NoteControl control);
    void selectPattern(int index);
    void createPattern(bool duplicate);
    void renamePattern();
    void selectChannel(int index);
    void updateMoveSequenceControl();
    void showMoveSequenceMenu(juce::Component& anchor);
    void updateChannelMix();
    void showInstruments(juce::Component& anchor);
    void openInstrument();
    void openInstrumentById(int channelId);
    void closeChannelEditorWindows(int channelId);
    void removeChannelById(int channelId);
    void duplicateChannelById(int channelId);
    void replaceChannelById(int channelId, const juce::String& payload);
    void customizeChannelById(int channelId, const juce::String& name, std::uint32_t colourArgb, std::uint16_t iconId);
    std::vector<std::pair<juce::String, juce::String>> listReplaceableInstruments() const;
    void openSampler(int channelIndex);
    void openAudioAssetInSampler(int assetId);
    void openHexion(int channelId, const juce::String& name, std::shared_ptr<const hexion::Patch>);
    void openOctaform(int channelId, const juce::String& name, std::shared_ptr<const octaform::Patch>);
    void openKinetik(int channelId, const juce::String& name, std::shared_ptr<const kinetik::Patch>);
    void importMidiFile();
    void showEffects(int bus, int slot, juce::Component& anchor);
    void editEffect(int bus, std::size_t index);
    void showBuiltInEffect(int bus, const engine::ProcessorSlot&);
    void scanPlugins(bool chooseFolder);
    void scanPluginFolder(const juce::String& folder);
    int addInstrument(engine::ProcessorSlot, bool commit);
    void addBrowserInstrument(const juce::String& payload);
    void addBrowserEffect(int bus, const juce::String& payload);
    void placePatternClip(int patternId, int lane, engine::Tick start);
    void placeAutomationClipOnPlaylist(int channelId, int lane, engine::Tick start);
    int findAvailableAutomationLane(engine::Tick startTick, engine::Tick endTick, int preferredLane = -1);
    std::vector<std::pair<int, juce::String>> listAutomationClipSummaries() const;
    void openAutomationEditor(int channelId);
    void createAutomationClipForTarget(const engine::AutomationTarget& target);
    void linkTargetToAutomationClip(int autoChannelId, const engine::AutomationTarget& target);
    double currentNormalizedTargetValue(const engine::AutomationTarget& target) const;
    void locateAutomationTarget(const engine::AutomationTarget& target);
    void animateAutomationTarget(const engine::AutomationTarget& target);
    void convertAutomationToEvents(int channelId);
    void selectAutomationInPlaylist(int channelId);
    void showPlaylistToolsMenu();
    void setPlaylistClipFocus(PlaylistComponent::ClipFocus focus);
    void repaintAllAutomationIndicators();
    std::optional<std::pair<engine::AutomationTarget, double>> findLastTweakedVstTarget() const;
    void restoreHistoryRevision(std::uint64_t revision);
    void syncBrowser();
    juce::File browserStateFile() const;
    bool loadProcessor(engine::ProcessorSlot&, bool offline = false, double rate = 0.0);
    void hydrateProcessors();
    void prepareProcessorRates();
    void showPluginEditor(engine::ProcessorSlot&);
    void capturePluginState();
    bool prepareExportProcessors(engine::Project&, double rate);
    double deviceRate();
    juce::File pluginCatalog() const;
    void importSample(const juce::File& file);
    void relinkSample();
    void relinkAudio(int assetId);
    struct AudioPlacement { int lane; engine::Tick start; };
    void chooseRackAudio();
    void importAudio(const juce::File&, std::optional<AudioPlacement> = {});
    void placeRackAudio(int assetId, int lane, engine::Tick start);
    void refreshRack();
    void setRackFilter(ChannelRackComponent::Filter);
    void revealRackRow(int y);
    void changePatternLength();
    void deletePattern(int patternId);
    void performDeletePattern(int patternId);
    void refreshChannelPickers();
    void copySelectedRackRow();
    void pasteToSelectedRackRow();
    void refreshChannel();
    void refreshPatterns();
    void refreshRouting();
    void refreshProject(int patternId, int channelId);
    enum class EditKind { full, liveMix, liveParam };
    void publishEdit(bool commit = true, EditKind kind = EditKind::full);
    void undo(bool redo);
    void updateTitle();
    using MediaWork = std::function<Action(std::stop_token)>;
    void runMediaWork(MediaWork);
    void scheduleSamplerCacheRebuild(int channelId, bool forceAsync = false);
    void stopSamplerCacheWorker();
    void promptExport(int sampleRate);
    bool exporting {};
    void replaceProject(engine::Project next, const juce::File& file = {});
    void confirmDiscard(Action action);
    void openProject();
    void loadProjectFile(const juce::File&);
    void saveProject(bool saveAs, Action after = {});
    void writeProject(const juce::File& file, Action after);
    void setStatus(const juce::String& message);
    juce::File libraryConfig() const;
    juce::File projectFolder() const;

    engine::AudioEngine& audioEngine;
    engine::Project project;
    engine::Pattern workingPattern;
    storage::DirectoryManager directoryManager;
    storage::FileSettings fileSettings;
    storage::BackupScheduler backupScheduler;
    std::jthread backupWorker;
    std::atomic<bool> backupInFlight { false };
    bool wasPlayingForBackup {};
    bool dirtySinceLastBackup {};
    WorkspaceTheme theme;
    juce::Image headerLogo;
    int autoHideCollapseTicks { 0 };
    AudioMonitorComponent audioMonitor { audioEngine };
    TopRibbonComponent topRibbon;
    plugins::PluginManager pluginManager;
    PluginWindowHost pluginWindowHost;
    std::shared_ptr<plugins::HostedProcessor> editingPlugin;
    std::unique_ptr<ExternalPluginWindow> pluginWindow;
    std::unique_ptr<EffectWindow> effectWindow;
    std::unique_ptr<HexionWindow> hexionWindow;
    int editingHexionChannel {};
    std::unique_ptr<OctaformWindow> octaformWindow;
    int editingOctaformChannel {};
    std::unique_ptr<KinetikWindow> kinetikWindow;
    int editingKinetikChannel {};
    std::unique_ptr<ChannelSamplerWindow> samplerWindow;
    int editingSamplerChannel {};
    std::unique_ptr<AutomationClipWindow> automationWindow;
    int editingAutomationChannel {};
    struct CachedAutomationFormula
    {
        juce::String formula;
        engine::AutomationFormulaBytecode bytecode;
        bool valid { false };
    };
    int cachedFormulaChannelId {};
    std::vector<CachedAutomationFormula> cachedAutomationFormulas;
    double preparedProcessorRate {};
    BrowserPanel browser;
    ChannelRackComponent rack;
    struct TimelineViewport : juce::Viewport
    {
        Action onScroll;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScroll) onScroll(); }
    };
    TimelineViewport pianoView, playlistView;
    PianoRollComponent piano;
    MixerComponent mixer;
    PlaylistComponent playlist;
    juce::Viewport rackView;
    PianoNoteLane noteLane { piano };
    PianoRuler pianoRuler { piano };
    struct PaneToolbar : juce::Viewport
    {
        PaneToolbar();
        ~PaneToolbar() override;
        using Item = std::pair<juce::Component*, int>;
        void setItems(std::initializer_list<Item>);
        void resized() override;
        juce::Component strip;
        std::vector<Item> items;
    };
    std::array<PaneToolbar, Workspace::panes.size()> paneTools;
    Workspace editorsWorkspace;
    juce::TooltipWindow tooltips { this };
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;
    juce::Component::SafePointer<juce::DialogWindow> aboutWindow;
    std::array<juce::TextButton, 4> editors;
    juce::TextButton fileButton { "File" };
    WorkspaceIconButton playButton { "Play", WorkspaceIconButton::Icon::play },
                        stopButton { "Stop", WorkspaceIconButton::Icon::stop },
                        loopButton { "Loop", WorkspaceIconButton::Icon::loop },
                        recordAudio { "Record audio", WorkspaceIconButton::Icon::record },
                        modeButton { "Pattern mode", WorkspaceIconButton::Icon::patternMode },
                        autoScrollButton { "Auto-scroll", WorkspaceIconButton::Icon::autoScroll },
                        metronomeButton { "Metronome", WorkspaceIconButton::Icon::metronome },
                        precountButton { "Recording precount", WorkspaceIconButton::Icon::precount },
                        tapTempoButton { "Tempo Tapper", WorkspaceIconButton::Icon::tapTempo },
                        audioButton { "Audio Settings", WorkspaceIconButton::Icon::audioSettings },
                        settingsButton { "Settings", WorkspaceIconButton::Icon::settings };
    juce::TextButton newPattern { "New Pattern" }, duplicate { "Duplicate" }, rename { "Rename" },
                     deletePatternButton { "Delete" }, relink { "Relink" }, openSamplerButton { "Sampler" };
    WorkspaceIconButton typingPiano { "Typing piano", WorkspaceIconButton::Icon::piano },
                        typingOptions { "Piano input", WorkspaceIconButton::Icon::inputSettings },
                        recordNotes { "Record notes", WorkspaceIconButton::Icon::record },
                        midiMappings { "MIDI mappings", WorkspaceIconButton::Icon::midiLink };
    juce::TextButton addInstrumentButton { "+ Instrument" }, moveSequenceButton { "Move sequence..." };
    juce::TextButton addLane { "+ Lane" }, addInsert { "+ Insert" }, clearMixerSolo { "Clear Solo" }, cancelExport { "Cancel export" };
    juce::TextButton addRackAudio { "Add audio" }, stepParameters { "Step parameters" };
    juce::ComboBox rackFilter, stepParameter, playlistClipFocus;
    juce::TextButton playlistStepMode { "STEP" }, playlistSlideMode { "SLIDE" }, playlistToolsButton { "Tools" };
    juce::TextButton maximiseEditor { "Maximise" };
    juce::TextButton libraryPanel { "Library" }, channelPanel { "Channel" }, workspaceButton { "Workspace" };
    class NoteToolButton : public juce::TextButton
    {
    public:
        NoteToolButton(const juce::String& name, PianoRollComponent::Tool kind) : TextButton(name), tool(kind) {}
    private:
        void paintButton(juce::Graphics&, bool hovered, bool pressed) override;
        PianoRollComponent::Tool tool;
    };
    NoteToolButton drawNotes { "Draw", PianoRollComponent::Tool::draw },
                   selectNotes { "Select", PianoRollComponent::Tool::select },
                   splitNotes { "Split", PianoRollComponent::Tool::split };
    juce::TextButton pianoNoteMenuButton { "Note" },
                     pianoViewMenuButton { "View" },
                     pianoInsertMenuButton { "Insert" },
                     pianoScoreMenuButton { "Score" };
    juce::Label inspectorTitle, routingTitle, outputStatus, noteSelection;
    juce::Rectangle<int> sidebarBounds, inspectorBounds, footerBounds;
    juce::ComboBox patternPicker, channelPicker, pianoChannelPicker, routing, bars, pianoSnap, pianoZoom, playlistSnap, playlistZoom;
    juce::ToggleButton mute { "Mute" };
    juce::Slider bpm, gain, pan, outputVolume;
    juce::Label position, projectTitle, sampleStatus, status;
    juce::Label midiActivity;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File projectFile;
    int activePattern {};
    int selectedChannel { -1 };
    int themePreset {};
    workspace::ThemeOverrides themeOverrides;
    RibbonPreferences ribbonPrefs { RibbonPreferences::defaults() };
    ShortcutKeys keyBindings { defaultShortcuts() };
    StepEntry stepEntry;
    std::optional<PatternRecording> recording;
    unsigned nextTake {};
    std::bitset<typingPianoKeys.size()> heldTypingKeys;
    std::vector<int> midiCommandKeys;
    int typingOctave { 4 }, typingVelocity { 100 };
    int midiRoot {}, midiScale {};
    TypingLayout typingLayout { TypingLayout::chromatic };
    bool snapIncoming {};
    struct MidiPickup
    {
        engine::MidiControl control;
        engine::MidiParameter parameter;
        int target {};
        float previous {}, applied {};
        bool engaged {};
    };
    std::vector<engine::MidiLink> globalMidiLinks, midiLearnTargets;
    std::vector<engine::MidiControl> learnedControls;
    std::vector<MidiPickup> midiPickupStates;
    bool midiPickup { true }, buildingMidiBatch {}, learningMidi {}, learningGlobal {}, midiMixChanged {};
    double lastMidiMixEdit {}, lastMappedControl { -1000.0 };
    juce::String midiMappingStatus;
    bool quantizeRecording {};
    double stepInputSince {};
    PianoRollComponent::NoteControl activeNoteControl { PianoRollComponent::NoteControl::velocity };
    bool libraryExpanded { true }, channelExpanded { true }, noteControlsExpanded { true };
    bool autoInitializeControls { true }, wasPlayingForAutomation { false };
    std::uint64_t lastAutomationUiGeneration { 0 };
    int libraryWidth { 276 };
    struct LibrarySplitter final : juce::Component
    {
        std::function<void(int)> onDrag;
        std::function<void()> onDragEnd;
        LibrarySplitter() { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); }
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override { startX = e.getScreenX(); }
        void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(e.getScreenX() - startX); startX = e.getScreenX(); }
        void mouseUp(const juce::MouseEvent&) override { if (onDragEnd) onDragEnd(); }
        int startX {};
    } librarySplitter;
    bool draggingOutputVolume {};
    engine::ProjectHistory history;
    std::uint64_t projectEpoch {};
    bool dirty {}, controlDragging {}, mediaBusy {};
    bool pendingSequencerPublish {};
    std::uint64_t lastSyncedHistoryRev { 0 };
    double lastStopClickMs { 0.0 };
    struct RackRowClipboard
    {
        engine::ChannelData::StepGrid steps;
        std::vector<engine::MidiNoteEvent> notes;
        int sourceBars { 1 };
    };
    std::optional<RackRowClipboard> rackRowClipboard;
    struct TransportRenderCache
    {
        bool initialized { false };
        bool playing { false };
        bool song { false };
        bool precounting { false };
        int barNum { -1 };
        int beatInBar { -1 };
        bool hasOutput { false };
        juce::String midiText;
        double playlistPlayhead { -1.0 };
        double rackPlayhead { -1.0 };
        double pianoPlayhead { -1.0 };
        double startMarkerBeat { -1.0 };
    } transportCache;
    unsigned lastUnderruns {};
    std::atomic<float> exportProgress {};
    std::jthread mediaWorker;
    std::jthread samplerCacheWorker;
    std::jthread startupScanWorker;
    bool startupRoutingReady { false };
    bool startupWorkspaceReady { false };
    std::uint64_t samplerCacheGeneration {};
    engine::MetronomeSettings metronomeSettings;
    AutoScrollMode autoScrollMode { AutoScrollMode::page };
    AutoScrollMode lastActiveAutoScrollMode { AutoScrollMode::page };
    std::unique_ptr<TempoTapperWindow> tempoTapperWindow;
    struct RightClickListener final : public juce::MouseListener
    {
        std::function<void()> onPopup;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onPopup)
                onPopup();
        }
    };
    RightClickListener metronomeRightClick, precountRightClick, bpmRightClick,
                       gainRightClick, panRightClick, muteRightClick, autoScrollRightClick;
};

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(const juce::String& name, engine::AudioEngine& engine,
               bool deferStartup = false, bool skipAudioDeviceReinit = false);
    ~MainWindow() override;
    void resized() override;
    void closeButtonPressed() override;
    void openProjectFromShell(const juce::File&);
    void revealFromSplash();
    MainContentComponent* contentComponent() noexcept;

private:
    std::unique_ptr<juce::Button> ribbonModeButton;
};
}
