#include "MainWindow.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
namespace
{
constexpr auto teal = 0xFF48C8B5;
constexpr auto background = 0xFF161B1F;
constexpr auto panel = 0xFF232B31;

void configureSlider(juce::Slider& slider, const juce::String& name, double low, double high, double step)
{
    slider.setTitle(name);
    slider.setSliderStyle(juce::Slider::LinearBar);
    slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 64, 26);
    slider.setRange(low, high, step);
    slider.setTextValueSuffix(" " + name);
}
}

MainContentComponent::MainContentComponent(engine::AudioEngine& engine)
    : audioEngine(engine), browser(directoryManager, engine.getDeviceManager()), rack(workingPattern),
      piano(workingPattern), mixer(project, engine.getSequencer()), playlist(project)
{
    auto colours = juce::LookAndFeel_V4::getDarkColourScheme();
    colours.setUIColour(juce::LookAndFeel_V4::ColourScheme::windowBackground, juce::Colour(background));
    colours.setUIColour(juce::LookAndFeel_V4::ColourScheme::widgetBackground, juce::Colour(panel));
    colours.setUIColour(juce::LookAndFeel_V4::ColourScheme::highlightedFill, juce::Colour(0xFF286B64));
    theme.setColourScheme(colours);
    theme.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFF286B64));
    theme.setColour(juce::Slider::thumbColourId, juce::Colour(teal));
    theme.setColour(juce::Slider::trackColourId, juce::Colour(0xFF286B64));
    setLookAndFeel(&theme);

    rackView.setViewedComponent(&rack, false);
    pianoView.setViewedComponent(&piano, false);
    playlistView.setViewedComponent(&playlist, false);
    for (auto* component : std::initializer_list<juce::Component*> {
        &browser, &rackView, &pianoView, &playlistView, &mixer, &fileButton, &playButton, &stopButton, &modeButton,
        &audioButton, &bpm, &position, &projectTitle, &patternPicker, &newPattern, &duplicate, &rename,
        &channelPicker, &routing, &mute, &gain, &pan, &relink, &sampleStatus, &status })
        addAndMakeVisible(*component);

    const juce::StringArray names { "Channel Rack", "Piano Roll", "Playlist", "Mixer" };
    for (int i = 0; i < names.size(); ++i)
    {
        auto& button = editors[static_cast<std::size_t>(i)];
        button.setButtonText(names[i]);
        addAndMakeVisible(button);
        button.onClick = [this, i] { showEditor(i); };
    }

    fileButton.onClick = [this] { showFileMenu(); };
    playButton.onClick = [this]
    {
        if (audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
            setStatus("No audio output. Choose a device in Audio Settings.");
        else
            sequencer().togglePlay();
    };
    stopButton.onClick = [this] { sequencer().stop(); };
    modeButton.onClick = [this]
    {
        sequencer().setSongMode(!sequencer().isSongMode());
        modeButton.setButtonText(sequencer().isSongMode() ? "Song mode" : "Pattern mode");
    };
    audioButton.onClick = [this] { showAudioSettings(); };
    configureSlider(bpm, "BPM", 20.0, 999.0, 0.1);
    configureSlider(gain, "Gain", 0.0, 1.25, 0.01);
    configureSlider(pan, "Pan", -1.0, 1.0, 0.01);
    bpm.onValueChange = [this]
    {
        project.bpm = bpm.getValue();
        publishEdit();
    };
    gain.onValueChange = pan.onValueChange = mute.onClick = [this] { updateChannelMix(); };

    routing.addItem("Master", 1);
    for (int i = 1; i < engine::busCount; ++i)
        routing.addItem("Insert " + juce::String(i), i + 1);
    routing.onChange = [this] { updateChannelMix(); };
    patternPicker.setTitle("Active pattern");
    channelPicker.setTitle("Selected channel");
    routing.setTitle("Mixer destination");
    patternPicker.onChange = [this] { selectPattern(patternPicker.getSelectedItemIndex()); };
    channelPicker.onChange = [this] { selectChannel(channelPicker.getSelectedItemIndex()); };
    newPattern.onClick = [this] { createPattern(false); };
    duplicate.onClick = [this] { createPattern(true); };
    rename.onClick = [this] { renamePattern(); };
    relink.onClick = [this] { relinkSample(); };

    position.setJustificationType(juce::Justification::centred);
    projectTitle.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    status.setColour(juce::Label::textColourId, juce::Colour(0xFFB8C7CC));
    sampleStatus.setColour(juce::Label::textColourId, juce::Colour(0xFFF4B786));

    rack.onChannelSelected = [this](int channel) { selectChannel(channel); };
    rack.onEdit = piano.onEdit = playlist.onEdit = mixer.onEdit = [this] { publishEdit(); };
    browser.onAddSample = [this](const juce::File& file) { importSample(file); };
    browser.onLibraryChanged = [this]
    {
        if (!directoryManager.saveConfig(libraryConfig()))
            setStatus("Could not save the sample folder settings.");
    };
    directoryManager.loadConfig(libraryConfig());
    directoryManager.rescanSamples();
    browser.refreshList();

    setSize(1300, 800);
    replaceProject({});
    showEditor(0);
    pianoView.setViewPosition(0, 54 * 18);
    startTimerHz(30);
}

MainContentComponent::~MainContentComponent()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::File MainContentComponent::libraryConfig() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Musika").getChildFile("config.json");
}

void MainContentComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(background));
    g.setColour(juce::Colour(panel));
    g.fillRect(0, 0, getWidth(), 50);
    g.setColour(juce::Colour(0xFF354149));
    g.drawHorizontalLine(49, 0.0f, static_cast<float>(getWidth()));
}

void MainContentComponent::resized()
{
    auto space = getLocalBounds().reduced(10, 0);
    const auto place = [](juce::Rectangle<int>& row, juce::Component& control, int width)
    {
        control.setBounds(row.removeFromLeft(width).reduced(2, 3));
    };

    auto transport = space.removeFromTop(49).reduced(0, 5);
    audioButton.setBounds(transport.removeFromRight(116).reduced(2, 3));
    place(transport, fileButton, 58);
    place(transport, playButton, 70);
    place(transport, stopButton, 63);
    place(transport, modeButton, 111);
    place(transport, bpm, 110);
    place(transport, position, 88);
    projectTitle.setBounds(transport.reduced(6, 3));

    status.setBounds(space.removeFromBottom(30));
    space.removeFromTop(8);
    browser.setBounds(space.removeFromLeft(224));
    space.removeFromLeft(10);

    auto tabs = space.removeFromTop(37);
    for (auto& button : editors)
        place(tabs, button, 106);
    auto patterns = space.removeFromTop(38);
    place(patterns, patternPicker, 165);
    place(patterns, newPattern, 106);
    place(patterns, duplicate, 89);
    place(patterns, rename, 77);

    auto channels = space.removeFromTop(38);
    place(channels, channelPicker, 142);
    place(channels, mute, 62);
    place(channels, gain, 84);
    place(channels, pan, 84);
    place(channels, routing, 82);
    place(channels, relink, 65);
    sampleStatus.setBounds(channels.reduced(2, 3));

    space.removeFromTop(4);
    rackView.setBounds(space);
    pianoView.setBounds(space);
    playlistView.setBounds(space);
    mixer.setBounds(space);
    rack.setSize(std::max(600, space.getWidth() - 16), rack.contentHeight());
    piano.setSize(std::max(560, space.getWidth() - 16), 128 * 18);
    playlist.setSize(PlaylistComponent::headerWidth + engine::barCount * PlaylistComponent::barWidth + 2,
                     PlaylistComponent::rulerHeight + engine::laneCount * PlaylistComponent::laneHeight);
}

void MainContentComponent::showEditor(int index)
{
    editor = index;
    for (std::size_t i = 0; i < editors.size(); ++i)
        editors[i].setToggleState(static_cast<int>(i) == editor, juce::dontSendNotification);
    rackView.setVisible(editor == 0);
    pianoView.setVisible(editor == 1);
    playlistView.setVisible(editor == 2);
    mixer.setVisible(editor == 3);
    if (editor == 0)
        setStatus("Select a channel, then click steps to build a beat.");
    else if (editor == 1)
        setStatus("Click to draw a note, right-click to erase, or drag its right edge to resize.");
    else if (editor == 2)
        setStatus("Click a cell to place the active pattern. Right-click to remove it.");
    else
        setStatus("Choose a channel’s routing above. Each insert feeds Master.");
}

void MainContentComponent::timerCallback()
{
    sequencer().collectRetired();
    const bool playing = sequencer().isPlaying();
    const bool song = sequencer().isSongMode();
    const double beat = sequencer().position();
    playButton.setButtonText(playing ? "Pause" : "Play");
    playButton.setToggleState(playing, juce::dontSendNotification);
    position.setText(juce::String(static_cast<int>(beat / 4.0) + 1) + " : "
                     + juce::String(static_cast<int>(beat) % 4 + 1), juce::dontSendNotification);
    playlist.playhead = song ? beat : -1.0;
    rack.playhead = piano.playhead = song ? -1.0 : std::fmod(beat, 4.0);
    if (editor == 0)
        rack.repaint();
    else if (editor == 1)
        piano.repaint();
    else if (editor == 2)
        playlist.repaint();
    else
        mixer.repaint();
    if (dirty)
        projectTitle.setText((projectFile == juce::File() ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension())
                             + " *", juce::dontSendNotification);
}

void MainContentComponent::setStatus(const juce::String& message)
{
    status.setText(message, juce::dontSendNotification);
}

void MainContentComponent::refreshPatterns()
{
    patternPicker.clear(juce::dontSendNotification);
    for (const auto& pattern : project.patterns)
        patternPicker.addItem(pattern.data.getName(), pattern.id);
    patternPicker.setSelectedItemIndex(activePattern, juce::dontSendNotification);
}

void MainContentComponent::selectPattern(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.patterns.size())))
        return;
    activePattern = index;
    const auto& pattern = project.patterns[static_cast<std::size_t>(index)];
    workingPattern = pattern.data;
    playlist.patternId = pattern.id;
    selectChannel(selectedChannel);
    rack.repaint();
    playlist.repaint();
    sequencer().publish(project, pattern.id);
}

void MainContentComponent::createPattern(bool copy)
{
    if (project.patterns.size() >= 128)
    {
        setStatus("This project already has 128 patterns.");
        return;
    }

    auto data = workingPattern;
    int nextId = 1;
    for (const auto& pattern : project.patterns)
        nextId = std::max(nextId, pattern.id + 1);
    if (copy)
        data.setName(workingPattern.getName().substring(0, 75) + " copy");
    else
    {
        data.setName("Pattern " + juce::String(nextId));
        for (auto& row : data.getChannels())
        {
            row.steps.fill(false);
            row.notes.clear();
        }
    }

    project.patterns.push_back({ nextId, std::move(data) });
    selectPattern(static_cast<int>(project.patterns.size()) - 1);
    refreshPatterns();
    dirty = true;
}

void MainContentComponent::renamePattern()
{
    auto alert = std::make_unique<juce::AlertWindow>("Rename pattern", "Enter a name for the active pattern.",
                                                    juce::MessageBoxIconType::NoIcon);
    alert->addTextEditor("name", workingPattern.getName(), "Pattern name");
    alert->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* dialog = alert.release();
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), dialog](int result)
        {
            if (safe == nullptr || result != 1)
                return;
            const auto name = dialog->getTextEditorContents("name").trim().substring(0, 80);
            if (name.isNotEmpty())
            {
                safe->workingPattern.setName(name);
                safe->publishEdit();
                safe->refreshPatterns();
                safe->playlist.repaint();
            }
        }), true);
}

void MainContentComponent::selectChannel(int index)
{
    selectedChannel = juce::isPositiveAndBelow(index, static_cast<int>(project.channels.size())) ? index : -1;
    rack.selectChannel(selectedChannel);
    piano.setChannelIndex(selectedChannel);
    channelPicker.setSelectedItemIndex(selectedChannel, juce::dontSendNotification);
    refreshChannel();
}

void MainContentComponent::refreshChannel()
{
    const bool selected = selectedChannel >= 0;
    for (auto* control : std::initializer_list<juce::Component*> { &mute, &gain, &pan, &routing, &relink })
        control->setEnabled(selected);
    if (!selected)
    {
        sampleStatus.setText({}, juce::dontSendNotification);
        return;
    }

    const auto index = static_cast<std::size_t>(selectedChannel);
    const auto& row = workingPattern.getChannels()[index];
    const auto& source = project.channels[index];
    gain.setValue(row.volume, juce::dontSendNotification);
    pan.setValue(row.pan, juce::dontSendNotification);
    mute.setToggleState(row.muted, juce::dontSendNotification);
    routing.setSelectedId(row.mixerTrack + 1, juce::dontSendNotification);
    sampleStatus.setText(source.sample ? juce::String() : "Missing sample", juce::dontSendNotification);
    relink.setTooltip(source.file.getFullPathName());
}

void MainContentComponent::updateChannelMix()
{
    if (selectedChannel < 0)
        return;

    const auto index = static_cast<std::size_t>(selectedChannel);
    auto& row = workingPattern.getChannels()[index];
    row.volume = static_cast<float>(gain.getValue());
    row.pan = static_cast<float>(pan.getValue());
    row.muted = mute.getToggleState();
    row.mixerTrack = std::max(0, routing.getSelectedId() - 1);
    for (auto& pattern : project.patterns)
    {
        auto& other = pattern.data.getChannels()[index];
        other.volume = row.volume;
        other.pan = row.pan;
        other.muted = row.muted;
        other.mixerTrack = row.mixerTrack;
    }
    publishEdit();
}

void MainContentComponent::importSample(const juce::File& file)
{
    if (project.channels.size() >= 128)
    {
        setStatus("This project already has 128 channels.");
        return;
    }

    auto sample = storage::ProjectSerializer::decodeSample(file);
    if (sample == nullptr)
    {
        setStatus("Could not import " + file.getFileName() + ". Check the format and sample length.");
        return;
    }

    const auto name = file.getFileNameWithoutExtension();
    const int index = project.addChannel(name, file, std::move(sample));
    workingPattern.addChannel(name);
    channelPicker.addItem(name, index + 1);
    selectChannel(index);
    publishEdit();
    showEditor(0);
    resized();
    rackView.setViewPosition(0, std::max(0, rack.getHeight() - rackView.getHeight()));
    setStatus("Added " + file.getFileName());
}

void MainContentComponent::relinkSample()
{
    if (selectedChannel < 0 || chooser != nullptr)
        return;

    const auto index = static_cast<std::size_t>(selectedChannel);
    chooser = std::make_unique<juce::FileChooser>("Locate the sample", project.channels[index].file.getParentDirectory());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this), index](const juce::FileChooser& dialog)
        {
            if (safe == nullptr)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File())
                return;
            auto sample = storage::ProjectSerializer::decodeSample(file);
            if (sample == nullptr)
            {
                safe->setStatus("Could not decode " + file.getFileName());
                return;
            }

            auto& source = safe->project.channels[index];
            source.file = file;
            source.sample = std::move(sample);
            safe->publishEdit();
            safe->refreshChannel();
            safe->setStatus("Linked " + file.getFileName());
        });
}

void MainContentComponent::publishEdit()
{
    auto& pattern = project.patterns[static_cast<std::size_t>(activePattern)];
    pattern.data = workingPattern;
    sequencer().publish(project, pattern.id);
    dirty = true;
}

void MainContentComponent::replaceProject(engine::Project next, const juce::File& file)
{
    sequencer().stop();
    project = std::move(next);
    projectFile = file;
    dirty = false;
    activePattern = 0;
    selectedChannel = project.channels.empty() ? -1 : 0;
    bpm.setValue(project.bpm, juce::dontSendNotification);
    channelPicker.clear(juce::dontSendNotification);
    const auto& rows = project.patterns.front().data.getChannels();
    for (std::size_t i = 0; i < rows.size(); ++i)
        channelPicker.addItem(rows[i].name, static_cast<int>(i) + 1);
    refreshPatterns();
    selectPattern(0);
    mixer.refresh();
    resized();
    rackView.setViewPosition(0, 0);
    playlistView.setViewPosition(0, 0);
    projectTitle.setText(file == juce::File() ? "Untitled" : file.getFileNameWithoutExtension(), juce::dontSendNotification);

    const auto missing = std::count_if(project.channels.begin(), project.channels.end(),
                                        [](const auto& channel) { return channel.sample == nullptr; });
    if (missing > 0)
        setStatus(juce::String(static_cast<int>(missing)) + " missing sample(s). Select each missing channel and click Relink.");
    else
        setStatus(file == juce::File() ? "Add a sample from the Browser to begin." : "Opened " + file.getFileName());
}

void MainContentComponent::showFileMenu()
{
    if (chooser != nullptr)
        return;
    juce::PopupMenu menu;
    menu.addItem(1, "New");
    menu.addItem(2, "Open…");
    menu.addSeparator();
    menu.addItem(3, "Save");
    menu.addItem(4, "Save As…");
    menu.addSeparator();
    menu.addItem(5, "Quit");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileButton),
        [safe = SafePointer(this)](int choice)
        {
            if (safe == nullptr)
                return;
            switch (choice)
            {
                case 1: safe->confirmDiscard([safe] { if (safe != nullptr) safe->replaceProject({}); }); break;
                case 2: safe->confirmDiscard([safe] { if (safe != nullptr) safe->openProject(); }); break;
                case 3: safe->saveProject(false); break;
                case 4: safe->saveProject(true); break;
                case 5: safe->requestQuit(); break;
                default: break;
            }
        });
}

void MainContentComponent::confirmDiscard(Action action)
{
    if (!dirty)
    {
        action();
        return;
    }

    auto options = juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::QuestionIcon)
        .withTitle("Save project changes?")
        .withMessage("Save your changes before continuing.")
        .withButton("Save").withButton("Discard").withButton("Cancel")
        .withAssociatedComponent(this);
    juce::AlertWindow::showAsync(options, [safe = SafePointer(this), action = std::move(action)](int choice)
    {
        if (safe == nullptr)
            return;
        if (choice == 1)
            safe->saveProject(false, action);
        else if (choice == 2)
            action();
    });
}

void MainContentComponent::openProject()
{
    chooser = std::make_unique<juce::FileChooser>("Open a Musika project", projectFile, "*.musika");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this)](const juce::FileChooser& dialog)
        {
            if (safe == nullptr)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File())
                return;
            engine::Project next;
            const auto result = storage::ProjectSerializer::loadProject(file, next);
            if (result.wasOk())
                safe->replaceProject(std::move(next), file);
            else
                safe->setStatus(result.getErrorMessage());
        });
}

void MainContentComponent::saveProject(bool saveAs, Action after)
{
    if (chooser != nullptr)
        return;
    if (!saveAs && projectFile != juce::File())
    {
        writeProject(projectFile, std::move(after));
        return;
    }

    const auto initial = projectFile == juce::File()
        ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Untitled.musika") : projectFile;
    chooser = std::make_unique<juce::FileChooser>("Save Musika project", initial, "*.musika");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = SafePointer(this), after = std::move(after)](const juce::FileChooser& dialog)
        {
            if (safe == nullptr)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (file == juce::File())
                return;
            if (!file.hasFileExtension("musika"))
            {
                safe->setStatus("Save with the .musika extension.");
                return;
            }
            safe->writeProject(file, after);
        });
}

void MainContentComponent::writeProject(const juce::File& file, Action after)
{
    const auto result = storage::ProjectSerializer::saveProject(file, project);
    if (result.failed())
    {
        setStatus(result.getErrorMessage());
        return;
    }

    projectFile = file;
    dirty = false;
    projectTitle.setText(file.getFileNameWithoutExtension(), juce::dontSendNotification);
    setStatus("Saved " + file.getFileName());
    if (after)
        after();
}

void MainContentComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Audio Settings";
    dialog.dialogBackgroundColour = juce::Colour(panel);
    auto settings = std::make_unique<juce::AudioDeviceSelectorComponent>(audioEngine.getDeviceManager(), 0, 0, 1, 2,
                                                                        false, false, true, false);
    settings->setSize(500, 400);
    dialog.content.setOwned(settings.release());
    dialog.componentToCentreAround = this;
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.launchAsync();
}

void MainContentComponent::requestQuit()
{
    if (chooser == nullptr)
        confirmDiscard([] { juce::JUCEApplication::getInstance()->quit(); });
}

MainWindow::MainWindow(const juce::String& name, engine::AudioEngine& engine)
    : DocumentWindow(name, juce::Colour(background), allButtons, false)
{
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(920, 535, 4096, 2160);
    centreWithSize(1300, 800);
    setContentOwned(new MainContentComponent(engine), false);
    addToDesktop();
    setVisible(true);
}

void MainWindow::closeButtonPressed()
{
    if (auto* content = dynamic_cast<MainContentComponent*>(getContentComponent()))
        content->requestQuit();
}
}
