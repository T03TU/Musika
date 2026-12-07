#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/ProjectHistory.h"
#include <thread>
#include "../engine/AudioEngine.h"
#include "../storage/ProjectSerializer.h"
#include "BrowserPanel.h"
#include "ChannelRackComponent.h"
#include "PianoRollComponent.h"
#include "MixerComponent.h"
#include "PlaylistComponent.h"
#include "WorkspaceTheme.h"
#include "../plugins/HostedProcessor.h"
#include "../plugins/PluginWindow.h"

namespace musika::ui
{
class MainContentComponent : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit MainContentComponent(engine::AudioEngine& engine);
    ~MainContentComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void requestQuit();
    bool keyPressed(const juce::KeyPress&) override;

private:
    using Action = std::function<void()>;
    engine::Sequencer& sequencer() noexcept { return audioEngine.getSequencer(); }
    void timerCallback() override;
    void showEditor(int index);
    void showFileMenu();
    void showAudioSettings();
    void selectPattern(int index);
    void createPattern(bool duplicate);
    void renamePattern();
    void selectChannel(int index);
    void updateChannelMix();
    void showInstruments();
    void openInstrument();
    void showEffects(int bus, juce::Component& anchor);
    void editEffect(int bus, std::size_t index);
    void scanPlugins(bool chooseFolder);
    void scanPluginFolder(const juce::String& folder);
    int addInstrument(engine::ProcessorSlot, bool commit);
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
    void importAudio(const juce::File&, int lane, engine::Tick start);
    void changePatternLength();
    void refreshChannel();
    void refreshPatterns();
    void refreshRouting();
    void refreshProject(int patternId, int channelId);
    void publishEdit(bool commit = true);
    void undo(bool redo);
    void updateTitle();
    using MediaWork = std::function<Action(std::stop_token)>;
    void runMediaWork(MediaWork);
    void promptExport(int sampleRate);
    bool exporting {};
    void replaceProject(engine::Project next, const juce::File& file = {});
    void confirmDiscard(Action action);
    void openProject();
    void saveProject(bool saveAs, Action after = {});
    void writeProject(const juce::File& file, Action after);
    void setStatus(const juce::String& message);
    juce::File libraryConfig() const;
    juce::File projectFolder() const;

    engine::AudioEngine& audioEngine;
    engine::Project project;
    engine::Pattern workingPattern;
    storage::DirectoryManager directoryManager;
    WorkspaceTheme theme;
    plugins::PluginManager pluginManager;
    std::shared_ptr<plugins::HostedProcessor> editingPlugin;
    std::unique_ptr<plugins::PluginWindow> pluginWindow;
    double preparedProcessorRate {};
    BrowserPanel browser;
    ChannelRackComponent rack;
    PianoRollComponent piano;
    MixerComponent mixer;
    PlaylistComponent playlist;
    juce::Viewport rackView, pianoView, playlistView, mixerView;
    PianoVelocityLane velocityLane { piano, pianoView };
    std::array<juce::TextButton, 4> editors;
    juce::TextButton fileButton { "File" }, playButton { "Play" }, stopButton { "Stop" },
                     modeButton { "Pattern mode" }, audioButton { "Audio Settings" };
    juce::TextButton newPattern { "New Pattern" }, duplicate { "Duplicate" }, rename { "Rename" }, relink { "Relink" };
    juce::TextButton addLane { "+ Lane" }, addInsert { "+ Insert" }, cancelExport { "Cancel export" };
    juce::TextButton addInstrumentButton { "+ Instrument" };
    juce::TextButton mixerDock { "Show mixer" };
    juce::Label workspaceTitle, inspectorTitle, dockTitle, outputStatus;
    juce::Rectangle<int> sidebarBounds, headerBounds, inspectorBounds, editorBounds, dockBounds, footerBounds;
    juce::ComboBox patternPicker, channelPicker, routing, bars, snap, zoom;
    juce::ToggleButton mute { "Mute" };
    juce::Slider bpm, gain, pan;
    juce::Label position, projectTitle, sampleStatus, status;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File projectFile;
    int activePattern {};
    int selectedChannel { -1 };
    int editor { 2 };
    bool mixerDockEnabled { true };
    engine::ProjectHistory history;
    std::uint64_t projectEpoch {};
    bool dirty {}, controlDragging {}, mediaBusy {};
    unsigned lastUnderruns {};
    std::atomic<float> exportProgress {};
    std::jthread mediaWorker;
};

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(const juce::String& name, engine::AudioEngine& engine);
    void closeButtonPressed() override;
};
}
