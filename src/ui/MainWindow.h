#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/AudioEngine.h"
#include "../storage/ProjectSerializer.h"
#include "BrowserPanel.h"
#include "ChannelRackComponent.h"
#include "PianoRollComponent.h"
#include "MixerComponent.h"
#include "PlaylistComponent.h"

namespace musika::ui
{
class MainContentComponent : public juce::Component, private juce::Timer
{
public:
    explicit MainContentComponent(engine::AudioEngine& engine);
    ~MainContentComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void requestQuit();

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
    void importSample(const juce::File& file);
    void relinkSample();
    void refreshChannel();
    void refreshPatterns();
    void publishEdit();
    void replaceProject(engine::Project next, const juce::File& file = {});
    void confirmDiscard(Action action);
    void openProject();
    void saveProject(bool saveAs, Action after = {});
    void writeProject(const juce::File& file, Action after);
    void setStatus(const juce::String& message);
    juce::File libraryConfig() const;

    engine::AudioEngine& audioEngine;
    engine::Project project;
    engine::Pattern workingPattern;
    storage::DirectoryManager directoryManager;
    juce::LookAndFeel_V4 theme;
    BrowserPanel browser;
    ChannelRackComponent rack;
    PianoRollComponent piano;
    MixerComponent mixer;
    PlaylistComponent playlist;
    juce::Viewport rackView, pianoView, playlistView;
    std::array<juce::TextButton, 4> editors;
    juce::TextButton fileButton { "File" }, playButton { "Play" }, stopButton { "Stop" },
                     modeButton { "Pattern mode" }, audioButton { "Audio Settings" };
    juce::TextButton newPattern { "New Pattern" }, duplicate { "Duplicate" }, rename { "Rename" }, relink { "Relink" };
    juce::ComboBox patternPicker, channelPicker, routing;
    juce::ToggleButton mute { "Mute" };
    juce::Slider bpm, gain, pan;
    juce::Label position, projectTitle, sampleStatus, status;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File projectFile;
    int activePattern {};
    int selectedChannel { -1 };
    int editor {};
    bool dirty {};
};

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow(const juce::String& name, engine::AudioEngine& engine);
    void closeButtonPressed() override;
};
}
