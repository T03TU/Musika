#include "MainWindow.h"
#include "ChordPresets.h"
#include "ViewportLayout.h"
#include <MusikaBranding.h>
#include <algorithm>
#include <cmath>

namespace musika::ui
{
using namespace engine;
namespace
{
juce::Image brandIcon()
{
    return juce::ImageCache::getFromMemory(MusikaBranding::musika_png, MusikaBranding::musika_pngSize);
}

void configureSlider(juce::Slider& slider, const juce::String& name, double low, double high, double step)
{
    slider.setTitle(name);
    slider.setSliderStyle(juce::Slider::LinearBar);
    slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 64, 26);
    slider.setRange(low, high, step);
    slider.setTextValueSuffix(" " + name);
}
}

void MainContentComponent::NoteToolButton::paintButton(juce::Graphics& g, bool hovered, bool pressed)
{
    getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), hovered, pressed);
    const auto& palette = workspace::colours(*this);
    g.setColour(getToggleState() ? palette.accent : palette.text);
    const auto icon = juce::Rectangle<float>(18.0f, 18.0f).withCentre(getLocalBounds().toFloat().getCentre());
    const auto x = icon.getX(), y = icon.getY();
    switch (tool)
    {
        case PianoRollComponent::Tool::draw:
        {
            juce::Path pencil;
            pencil.startNewSubPath(x + 2, y + 16);
            pencil.lineTo(x + 3, y + 11);
            pencil.lineTo(x + 12, y + 2);
            pencil.lineTo(x + 16, y + 6);
            pencil.lineTo(x + 7, y + 15);
            pencil.closeSubPath();
            g.strokePath(pencil, juce::PathStrokeType(1.5f));
            g.drawLine(x + 10, y + 4, x + 14, y + 8, 1.5f);
            break;
        }
        case PianoRollComponent::Tool::select:
        {
            juce::Path box, dashed;
            box.addRectangle(icon.reduced(2.0f));
            constexpr float dashes[] { 3.0f, 2.0f };
            juce::PathStrokeType(1.5f).createDashedStroke(dashed, box, dashes, 2);
            g.fillPath(dashed);
            break;
        }
        case PianoRollComponent::Tool::split:
            g.drawEllipse(x + 1, y + 11, 5.5f, 5.5f, 1.5f);
            g.drawEllipse(x + 11.5f, y + 11, 5.5f, 5.5f, 1.5f);
            g.drawLine(x + 5.5f, y + 12, x + 14, y + 1.5f, 1.5f);
            g.drawLine(x + 12.5f, y + 12, x + 4, y + 1.5f, 1.5f);
            break;
    }
}

MainContentComponent::MainContentComponent(engine::AudioEngine& engine)
    : audioEngine(engine), browser(directoryManager, engine.getDeviceManager()), rack(workingPattern),
      piano(workingPattern, pianoView), mixer(project, engine.getSequencer()), playlist(project, playlistView)
{
    fileButton.setTooltip("New, open, save, and export projects");
    playButton.setComponentID("primary");
    outputVolume.setTitle("Output volume");
    outputVolume.setTooltip("Output volume for playback and sample previews. Double-click to reset.");
    outputVolume.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    outputVolume.setTextBoxStyle(juce::Slider::TextBoxRight, false, 38, 24);
    outputVolume.setRange(0.0, 100.0, 1.0);
    outputVolume.setTextValueSuffix("%");
    outputVolume.setDoubleClickReturnValue(true, 100.0);
    outputVolume.setValue(100.0, juce::dontSendNotification);

    setLookAndFeel(&theme);
    loadWorkspaceSettings();
    applyWorkspaceTheme();
    updateOutputVolume();
    outputVolume.onValueChange = [this]
    {
        updateOutputVolume();
        if (!draggingOutputVolume)
            saveWorkspaceSettings();
    };
    outputVolume.onDragStart = [this] { draggingOutputVolume = true; };
    outputVolume.onDragEnd = [this]
    {
        draggingOutputVolume = false;
        saveWorkspaceSettings();
    };

    rackView.setViewedComponent(&rack, false);
    pianoView.setViewedComponent(&piano, false);
    pianoView.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    pianoView.onScroll = [this]
    {
        piano.repaint();
        pianoRuler.repaint();
        noteLane.repaint();
    };
    playlistView.setViewedComponent(&playlist, false);
    playlistView.onScroll = [this] { playlist.repaint(); };
    mixerView.setViewedComponent(&mixer, false);
    setWantsKeyboardFocus(true);
    for (auto* component : std::initializer_list<juce::Component*> {
        &browser, &rackView, &pianoView, &playlistView, &mixerView, &noteLane, &fileButton, &playButton, &stopButton, &modeButton,
        &audioButton, &bpm, &position, &projectTitle, &patternPicker, &newPattern, &duplicate, &rename,
        &channelPicker, &routing, &mute, &gain, &pan, &relink, &sampleStatus, &status,
        &bars, &snap, &zoom, &addLane, &addInsert, &cancelExport, &mixerDock, &workspaceTitle, &inspectorTitle,
        &dockTitle, &outputStatus, &addInstrumentButton, &settingsButton, &libraryPanel, &channelPanel,
        &pianoRuler, &drawNotes, &selectNotes, &splitNotes, &duplicateNotes, &deleteNotes, &velocityPanel,
        &noteSelection, &routingTitle, &notePanPanel, &outputVolume, &maximiseEditor, &chordPicker })
        addAndMakeVisible(*component);

    const juce::StringArray names { "Channel Rack", "Piano Roll", "Playlist", "Mixer" };
    for (int i = 0; i < names.size(); ++i)
    {
        auto& button = editors[static_cast<std::size_t>(i)];
        button.setButtonText(names[i]);
        button.setComponentID("navigation");
        addAndMakeVisible(button);
        button.onClick = [this, i] { showEditor(i); };
    }

    newPattern.setButtonText("+ Pattern");
    settingsButton.onClick = [this] { showWorkspaceSettings(); };
    maximiseEditor.onClick = [this]
    {
        editorMaximised = !editorMaximised;
        resized();
    };
    libraryPanel.onClick = [this] { togglePanel(libraryExpanded); };
    channelPanel.onClick = [this] { togglePanel(channelExpanded); };
    mixerDock.onClick = [this] { togglePanel(mixerDockEnabled); };
    velocityPanel.onClick = [this] { showNoteControl(PianoRollComponent::NoteControl::velocity); };
    notePanPanel.onClick = [this] { showNoteControl(PianoRollComponent::NoteControl::pan); };
    fileButton.onClick = [this] { showFileMenu(); };
    playButton.onClick = [this]
    {
        if (audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
            setStatus("No audio output. Choose a device in Audio Settings.");
        else
            sequencer().togglePlay();
    };
    stopButton.onClick = [this]
    {
        sequencer().stop();
        browser.stopPreview();
    };
    modeButton.onClick = [this]
    {
        sequencer().setSongMode(!sequencer().isSongMode());
        modeButton.setButtonText(sequencer().isSongMode() ? "Song mode" : "Pattern mode");
    };
    audioButton.onClick = [this] { showAudioSettings(); };
    configureSlider(bpm, "BPM", 20.0, 999.0, 0.1);
    configureSlider(gain, "Gain", 0.0, 1.25, 0.01);
    configureSlider(pan, "Pan", -1.0, 1.0, 0.01);
    pan.setTitle("Channel stereo pan");
    pan.setTooltip("Pan the selected channel left or right. Double-click to centre.");
    pan.setDoubleClickReturnValue(true, 0.0);
    for (auto* control : { &bpm, &gain, &pan })
    {
        control->onDragStart = [this] { controlDragging = true; };
        control->onDragEnd = [this]
        {
            controlDragging = false;
            publishEdit();
        };
    }
    bpm.onValueChange = [this]
    {
        const auto next = bpm.getValue();
        for (const auto& clip : project.clips)
            if (clip.isAudio() && toBeats(clip.start) + project.clipBeats(clip) * next / project.bpm > toBeats(timelineLimit))
            {
                bpm.setValue(project.bpm, juce::dontSendNotification);
                setStatus("That tempo would extend audio past the Playlist limit.");
                return;
            }
        project.bpm = next;
        playlist.fit();
        publishEdit(!controlDragging);
    };
    gain.onValueChange = pan.onValueChange = mute.onClick = [this] { updateChannelMix(); };
    routing.onChange = [this] { updateChannelMix(); };
    patternPicker.setTitle("Active pattern");
    channelPicker.setTitle("Selected channel");
    routing.setTitle("Mixer destination");
    patternPicker.onChange = [this]
    {
        selectPattern(patternPicker.getSelectedItemIndex());
        if (!sequencer().isSongMode()) sequencer().seek(0.0);
    };
    channelPicker.onChange = [this] { selectChannel(channelPicker.getSelectedItemIndex()); };
    newPattern.onClick = [this] { createPattern(false); };
    duplicate.onClick = [this] { createPattern(true); };
    rename.onClick = [this] { renamePattern(); };
    addInstrumentButton.onClick = [this] { showInstruments(); };
    relink.onClick = [this]
    {
        if (selectedChannel >= 0 && project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind == ProcessorKind::vst3)
            openInstrument();
        else
            relinkSample();
    };

    position.setJustificationType(juce::Justification::centred);
    projectTitle.setFont(workspace::font(15.0f, juce::Font::bold));
    position.setFont(workspace::font(17.0f, juce::Font::bold));
    workspaceTitle.setFont(workspace::font(25.0f, juce::Font::bold));
    inspectorTitle.setText("Channel", juce::dontSendNotification);
    inspectorTitle.setFont(workspace::font(17.0f, juce::Font::bold));
    channelPicker.setTextWhenNothingSelected("No channel selected");
    dockTitle.setText("Mixer", juce::dontSendNotification);
    dockTitle.setFont(workspace::font(16.0f, juce::Font::bold));
    outputStatus.setJustificationType(juce::Justification::centredRight);
    routingTitle.setText("Mixer destination", juce::dontSendNotification);
    routingTitle.setFont(workspace::font(12.0f));
    noteSelection.setFont(workspace::font(12.0f));
    noteSelection.setJustificationType(juce::Justification::centredRight);

    const auto setTool = [this](PianoRollComponent::Tool tool)
    {
        piano.setTool(tool);
        drawNotes.setToggleState(tool == PianoRollComponent::Tool::draw, juce::dontSendNotification);
        selectNotes.setToggleState(tool == PianoRollComponent::Tool::select, juce::dontSendNotification);
        splitNotes.setToggleState(tool == PianoRollComponent::Tool::split, juce::dontSendNotification);
        if (piano.isShowing())
            piano.grabKeyboardFocus();
    };
    drawNotes.onClick = [setTool] { setTool(PianoRollComponent::Tool::draw); };
    selectNotes.onClick = [setTool] { setTool(PianoRollComponent::Tool::select); };
    splitNotes.onClick = [setTool] { setTool(PianoRollComponent::Tool::split); };
    drawNotes.setToggleState(true, juce::dontSendNotification);
    drawNotes.setTitle("Draw");
    selectNotes.setTitle("Select");
    splitNotes.setTitle("Split");
    drawNotes.setTooltip("Draw notes. Drag notes to move them or drag a right edge to resize.");
    selectNotes.setTooltip("Select notes. Drag a box or Shift-click individual notes.");
    splitNotes.setTooltip("Split notes. Click inside a note or a selected group.");
    chordPicker.setTitle("Chord preset");
    chordPicker.setTooltip("Choose a chord, then click its root pitch and starting time in the grid.");
    for (const auto& preset : chords::presets)
        chordPicker.addItem(preset.name, chordPicker.getNumItems() + 1);
    chordPicker.setSelectedItemIndex(0, juce::dontSendNotification);
    chordPicker.onChange = [this, setTool]
    {
        piano.setChordPreset(chordPicker.getSelectedItemIndex());
        setTool(PianoRollComponent::Tool::draw);
    };
    duplicateNotes.onClick = [this] { piano.duplicateSelected(); piano.grabKeyboardFocus(); };
    deleteNotes.onClick = [this] { piano.deleteSelected(); piano.grabKeyboardFocus(); };
    piano.onSelectionChanged = [this] { updatePianoControls(); };
    piano.onStatus = [this](const juce::String& message) { setStatus(message); };
    updatePianoControls();

    rack.onChannelSelected = [this](int channel) { selectChannel(channel); };
    rack.onEdit = piano.onEdit = [this] { publishEdit(); };
    piano.onFirstNote = [this]
    {
        ProcessorSlot slot;
        slot.kind = ProcessorKind::tone;
        slot.name = "Basic Synth";
        addInstrument(std::move(slot), false);
    };
    mixer.onEffects = [this](int bus, juce::Component& anchor) { showEffects(bus, anchor); };
    playlist.onEdit = [this] { refreshPatterns(); publishEdit(); };
    mixer.onEdit = [this](bool commit) { publishEdit(commit); };
    mixer.onStatus = playlist.onStatus = [this](const juce::String& message) { setStatus(message); };
    rack.onImport = browser.onAddSample = [this](const juce::File& file) { importSample(file); };
    playlist.onImport = [this](const juce::File& file, int lane, Tick tick) { importAudio(file, lane, tick); };
    playlist.onRelink = [this](int assetId) { relinkAudio(assetId); };
    playlist.onSeek = [this](double beat)
    {
        sequencer().seek(beat, true);
        updateTransport();
    };
    piano.onSeek = rack.onSeek = [this](double beat)
    {
        sequencer().seek(beat, false);
        updateTransport();
    };
    for (int i = 1; i <= maxPatternBars; ++i)
        bars.addItem(juce::String(i) + (i == 1 ? " bar" : " bars"), i);
    bars.setTitle("Pattern length");
    bars.onChange = [this] { changePatternLength(); };
    snap.setTitle("Grid snap");
    for (const auto* label : { "Bar", "Beat", "1/8", "1/16", "1/32", "Free" })
        snap.addItem(label, snap.getNumItems() + 1);
    snap.onChange = [this]
    {
        constexpr std::array<Tick, 6> resolutions { ticksPerBar, ticksPerBeat, ticksPerBeat / 2, ticksPerStep, ticksPerBeat / 8, 1 };
        const auto index = static_cast<std::size_t>(std::max(0, snap.getSelectedItemIndex()));
        if (editor == 1)
        {
            piano.snap = resolutions[index];
            piano.repaint();
        }
        if (editor == 2)
        {
            playlist.snap = resolutions[index];
            playlist.repaint();
        }
    };
    zoom.setTitle("Timeline zoom");
    for (const auto* label : { "25%", "50%", "100%", "150%", "200%", "300%" })
        zoom.addItem(label, zoom.getNumItems() + 1);
    zoom.onChange = [this]
    {
        constexpr std::array<int, 6> scales { 25, 50, 100, 150, 200, 300 };
        const auto value = scales[static_cast<std::size_t>(std::max(0, zoom.getSelectedItemIndex()))];
        if (editor == 1) piano.pixelsPerBeat = 115 * value / 100;
        if (editor == 2) playlist.pixelsPerBar = 108 * value / 100;
        resized();
    };
    addLane.onClick = [this] { playlist.addLane(); };
    addInsert.onClick = [this]
    {
        if (project.buses.size() >= maxBusCount)
        {
            setStatus("All 125 mixer inserts are in use.");
            return;
        }
        project.buses.emplace_back();
        mixer.refresh();
        refreshRouting();
        refreshChannel();
        resized();
        mixerView.setViewPosition(mixer.getWidth() - mixerView.getMaximumVisibleWidth(), 0);
        publishEdit();
    };
    cancelExport.onClick = [this] { mediaWorker.request_stop(); setStatus("Cancelling export..."); };
    browser.onLibraryChanged = [this]
    {
        if (!directoryManager.saveConfig(libraryConfig()))
            setStatus("Could not save the sample folder settings.");
    };
    cancelExport.setVisible(false);
    pluginManager.loadKnownPlugins(pluginCatalog());
    directoryManager.loadConfig(libraryConfig());
    directoryManager.rescanSamples();
    browser.refreshList();

    setSize(1300, 800);
    replaceProject({});
    sequencer().setSongMode(true);
    showEditor(2);
    startTimerHz(30);
}

MainContentComponent::~MainContentComponent()
{
    stopTimer();
    effectWindow.reset();
    pluginWindow.reset();
    editingPlugin.reset();
    mediaWorker.request_stop();
    if (mediaWorker.joinable())
        mediaWorker.join();
    pianoView.onScroll = {};
    pianoView.setViewedComponent(nullptr, false);
    playlistView.onScroll = {};
    playlistView.setViewedComponent(nullptr, false);
    setLookAndFeel(nullptr);
}

juce::File MainContentComponent::libraryConfig() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Musika").getChildFile("config.json");
}

juce::File MainContentComponent::projectFolder() const
{
    if (projectFile != juce::File() && projectFile.getParentDirectory().isDirectory())
        return projectFile.getParentDirectory();
    const auto documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    return documents.isDirectory() ? documents : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
}

void MainContentComponent::paint(juce::Graphics& g)
{
    const auto& palette = theme.colours();
    g.fillAll(palette.background);
    g.setColour(palette.panel);
    g.fillRect(0, 0, getWidth(), 56);
    g.fillRect(navigationBounds);
    g.fillRect(footerBounds);
    g.setColour(palette.line);
    for (const int y : { 55, navigationBounds.getBottom() - 1, footerBounds.getY() })
        g.drawHorizontalLine(y, 0.0f, static_cast<float>(getWidth()));

    g.drawImageWithin(brandIcon(), 14, 12, 32, 32, juce::RectanglePlacement::centred);
    g.setColour(palette.text);
    g.setFont(workspace::font(21.0f, juce::Font::bold));
    g.drawText("Musika", 51, 0, 78, 56, juce::Justification::centredLeft);

    for (const auto& area : { sidebarBounds, headerBounds, inspectorBounds, dockBounds, editorBounds })
    {
        if (area.isEmpty())
            continue;
        g.setColour(area == editorBounds ? palette.canvas : palette.panel);
        g.fillRoundedRectangle(area.toFloat(), 8.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 8.0f, 1.0f);
    }
}

void MainContentComponent::resized()
{
    constexpr int gap = 10;
    const bool inspectChannel = editor == 0 || editor == 1;
    const bool showInspector = inspectChannel && channelExpanded && !editorMaximised;
    const bool inPiano = editor == 1;
    const bool showDock = editor == 2 && mixerDockEnabled && !editorMaximised;
    const bool showLibrary = libraryExpanded && !editorMaximised;
    const bool showNoteLane = inPiano && noteControlsExpanded && !editorMaximised;
    const auto place = [](juce::Rectangle<int>& row, juce::Component& control, int width)
    {
        control.setBounds(row.removeFromLeft(width).reduced(3, 3));
    };
    const auto stack = [](juce::Rectangle<int>& column, juce::Component& control, int height)
    {
        control.setBounds(column.removeFromTop(height).reduced(0, 2));
    };
    const auto panelToggle = [](juce::TextButton& button, bool available, bool expanded, const juce::String& name)
    {
        button.setVisible(available);
        button.setToggleState(expanded, juce::dontSendNotification);
        button.setTooltip((expanded ? "Collapse " : "Expand ") + name);
        button.setTitle(button.getTooltip());
    };

    auto space = getLocalBounds();
    auto transport = space.removeFromTop(56).reduced(11, 9);
    transport.removeFromLeft(120);
    place(transport, fileButton, 58);
    settingsButton.setBounds(transport.removeFromRight(81).reduced(3, 3));
    audioButton.setBounds(transport.removeFromRight(110).reduced(3, 3));
    auto controls = transport.removeFromRight(460);
    place(controls, playButton, 77);
    place(controls, stopButton, 50);
    outputVolume.setBounds(controls.removeFromLeft(78));
    place(controls, modeButton, 98);
    place(controls, bpm, 96);
    place(controls, position, 61);
    projectTitle.setBounds(transport.reduced(7, 0));

    navigationBounds = space.removeFromTop(43);
    auto navigation = navigationBounds.reduced(11, 5);
    constexpr std::array tabWidths { 116, 105, 95, 78 };
    for (std::size_t i = 0; i < editors.size(); ++i)
        place(navigation, editors[i], tabWidths[i]);
    maximiseEditor.setBounds(navigation.removeFromRight(91).reduced(3, 3));
    maximiseEditor.setButtonText(editorMaximised ? "Restore" : "Maximise");
    maximiseEditor.setToggleState(editorMaximised, juce::dontSendNotification);
    maximiseEditor.setTooltip(editorMaximised ? "Restore the workspace panels" : "Maximise the active editor");
    panelToggle(libraryPanel, !editorMaximised, showLibrary, "the sample library");
    panelToggle(channelPanel, inspectChannel && !editorMaximised, showInspector, "channel controls");
    panelToggle(mixerDock, editor == 2 && !editorMaximised, showDock, "the mixer dock");
    const bool canPanNotes = selectedChannel < 0
        || project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind != ProcessorKind::vst3;
    const bool panLane = canPanNotes && activeNoteControl == PianoRollComponent::NoteControl::pan;
    panelToggle(velocityPanel, inPiano && !editorMaximised, showNoteLane && !panLane, "the velocity lane");
    panelToggle(notePanPanel, inPiano && !editorMaximised, showNoteLane && panLane, "the note pan lane");
    notePanPanel.setEnabled(canPanNotes);
    if (!canPanNotes)
        notePanPanel.setTooltip("Use the Channel panel to pan a VST3 instrument.");
    libraryPanel.setBounds(navigation.removeFromRight(80).reduced(3, 3));
    if (inspectChannel)
        channelPanel.setBounds(navigation.removeFromRight(86).reduced(3, 3));
    if (editor == 2)
        mixerDock.setBounds(navigation.removeFromRight(108).reduced(3, 3));
    if (inPiano)
    {
        notePanPanel.setBounds(navigation.removeFromRight(76).reduced(3, 3));
        velocityPanel.setBounds(navigation.removeFromRight(79).reduced(3, 3));
    }

    footerBounds = space.removeFromBottom(28);
    auto footer = footerBounds.reduced(12, 2);
    outputStatus.setBounds(footer.removeFromRight(110));
    if (exporting)
        cancelExport.setBounds(footer.removeFromRight(121).reduced(3, 1));
    status.setBounds(footer);

    space.reduce(12, gap);
    sidebarBounds = {};
    browser.setVisible(showLibrary);
    if (showLibrary)
    {
        sidebarBounds = space.removeFromLeft(getWidth() < 1040 ? 194 : 224);
        browser.setBounds(sidebarBounds.reduced(8));
        space.removeFromLeft(gap);
    }

    headerBounds = space.removeFromTop(editor == 3 ? 48 : 79);
    auto header = headerBounds.reduced(10, 4);
    auto titleRow = header.removeFromTop(37);
    workspaceTitle.setBounds(titleRow.removeFromLeft(174));
    addInstrumentButton.setVisible(inspectChannel);
    if (inspectChannel)
        addInstrumentButton.setBounds(titleRow.removeFromRight(118).reduced(3, 3));
    if (editor == 3)
        addInsert.setBounds(titleRow.removeFromRight(88).reduced(3, 3));

    if (editor != 3)
    {
        place(header, patternPicker, 134);
        place(header, newPattern, 66);
        place(header, duplicate, 78);
        place(header, rename, 66);
        place(header, bars, 77);
        if (inPiano || editor == 2)
        {
            place(header, snap, 73);
            place(header, zoom, 73);
        }
        if (editor == 2)
            place(header, addLane, 68);
    }

    space.removeFromTop(gap);
    dockBounds = {};
    if (showDock)
    {
        dockBounds = space.removeFromBottom(std::clamp(space.getHeight() * 2 / 5, 150, 266));
        space.removeFromBottom(gap);
        auto dock = dockBounds.reduced(7, 4);
        auto heading = dock.removeFromTop(29);
        dockTitle.setBounds(heading.removeFromLeft(140).reduced(5, 0));
        addInsert.setBounds(heading.removeFromRight(92).reduced(3, 1));
        mixerView.setBounds(dock);
    }
    else if (editor == 3)
        mixerView.setBounds(space.reduced(2));

    mixerView.setVisible(showDock || editor == 3);
    dockTitle.setVisible(showDock);
    addInsert.setVisible(showDock || editor == 3);

    inspectorBounds = {};
    if (showInspector)
    {
        inspectorBounds = space.removeFromRight(170);
        space.removeFromRight(gap);
        auto inspector = inspectorBounds.reduced(10, 7);
        stack(inspector, inspectorTitle, 32);
        stack(inspector, channelPicker, 33);
        stack(inspector, mute, 29);
        stack(inspector, gain, 33);
        stack(inspector, pan, 33);
        stack(inspector, routingTitle, 23);
        stack(inspector, routing, 33);
        inspector.removeFromTop(5);
        stack(inspector, relink, 32);
        stack(inspector, sampleStatus, 25);
    }

    for (auto* control : std::initializer_list<juce::Component*> {
         &inspectorTitle, &channelPicker, &mute, &gain, &pan, &routingTitle, &routing, &relink, &sampleStatus })
        control->setVisible(showInspector);
    for (auto* control : std::initializer_list<juce::Component*> { &patternPicker, &newPattern, &duplicate, &rename, &bars })
        control->setVisible(editor != 3);
    for (auto* control : std::initializer_list<juce::Component*> {
         &pianoRuler, &drawNotes, &selectNotes, &splitNotes, &chordPicker, &duplicateNotes, &deleteNotes, &noteSelection })
        control->setVisible(inPiano);
    noteLane.setVisible(showNoteLane);
    piano.setNoteControl(panLane ? PianoRollComponent::NoteControl::pan : PianoRollComponent::NoteControl::velocity);
    noteLane.repaint();

    editorBounds = space;
    space.reduce(2, 2);
    rackView.setBounds(space);
    playlistView.setBounds(space);
    auto pianoArea = space;
    auto toolsRow = pianoArea.removeFromTop(34).reduced(4, 0);
    place(toolsRow, drawNotes, 36);
    place(toolsRow, selectNotes, 36);
    place(toolsRow, splitNotes, 36);
    place(toolsRow, chordPicker, 156);
    toolsRow.removeFromLeft(7);
    place(toolsRow, duplicateNotes, 83);
    place(toolsRow, deleteNotes, 62);
    noteSelection.setBounds(toolsRow.reduced(3, 2));
    pianoRuler.setBounds(pianoArea.removeFromTop(23));
    if (showNoteLane)
        noteLane.setBounds(pianoArea.removeFromBottom(61));
    pianoView.setBounds(pianoArea);
    fillViewport(rack, rackView, rack.contentWidth(), rack.contentHeight());
    fillViewport(piano, pianoView, PianoRollComponent::keyWidth + workingPattern.getBars() * 4 * piano.pixelsPerBeat,
                 PianoRollComponent::rows * PianoRollComponent::rowHeight);
    playlist.fit();
    fillViewport(mixer, mixerView, mixer.contentWidth(), 172);
    repaint();
}

void MainContentComponent::togglePanel(bool& expanded)
{
    expanded = !expanded;
    resized();
    saveWorkspaceSettings();
}

void MainContentComponent::showNoteControl(PianoRollComponent::NoteControl control)
{
    noteControlsExpanded = control == PianoRollComponent::NoteControl::velocity
        ? !velocityPanel.getToggleState() : !notePanPanel.getToggleState();
    activeNoteControl = control;
    resized();
    saveWorkspaceSettings();
}

void MainContentComponent::updatePianoControls()
{
    const auto count = piano.selectionSize();
    duplicateNotes.setEnabled(count > 0);
    deleteNotes.setEnabled(count > 0);
    noteSelection.setText(count == 0 ? juce::String() : juce::String(count) + " selected", juce::dontSendNotification);
    noteLane.repaint();
}

void MainContentComponent::showEditor(int index)
{
    editor = index;
    if (!sequencer().isPlaying() && index != 3 && sequencer().isSongMode() != (index == 2))
        sequencer().setSongMode(index == 2);
    for (std::size_t i = 0; i < editors.size(); ++i)
        editors[i].setToggleState(static_cast<int>(i) == editor, juce::dontSendNotification);
    rackView.setVisible(editor == 0);
    pianoView.setVisible(editor == 1);
    playlistView.setVisible(editor == 2);
    snap.setVisible(editor == 1 || editor == 2);
    zoom.setVisible(editor == 1 || editor == 2);
    addLane.setVisible(editor == 2);
    workspaceTitle.setText(editors[static_cast<std::size_t>(editor)].getButtonText(), juce::dontSendNotification);
    constexpr std::array<Tick, 6> resolutions { ticksPerBar, ticksPerBeat, ticksPerBeat / 2, ticksPerStep, ticksPerBeat / 8, 1 };
    const auto resolution = std::find(resolutions.begin(), resolutions.end(), editor == 1 ? piano.snap : playlist.snap);
    snap.setSelectedItemIndex(static_cast<int>(resolution - resolutions.begin()), juce::dontSendNotification);
    const auto value = editor == 1 ? piano.pixelsPerBeat * 100.0 / 115.0 : playlist.pixelsPerBar * 100.0 / 108.0;
    constexpr std::array<int, 6> percentages { 25, 50, 100, 150, 200, 300 };
    const auto zoomIndex = std::min_element(percentages.begin(), percentages.end(), [value](int a, int b)
    {
        return std::abs(a - value) < std::abs(b - value);
    });
    zoom.setSelectedItemIndex(static_cast<int>(zoomIndex - percentages.begin()), juce::dontSendNotification);
    constexpr std::array<const char*, 4> hints {
        "Click steps or drop a sample into the Channel Rack.",
        "Shift-click or Shift-drag to select notes. Middle-drag or Alt-drag to pan.",
        "Place patterns or drop audio. Right-click a clip for actions. Alt-drag to slip audio.",
        "Open Sends on an insert to route it to another bus."
    };
    setStatus(hints[static_cast<std::size_t>(editor)]);
    resized();
    if (editor == 1 && piano.isShowing())
        piano.grabKeyboardFocus();
}

void MainContentComponent::timerCallback()
{
    sequencer().collectRetired();
    prepareProcessorRates();
    if (effectWindow && !effectWindow->isVisible())
        effectWindow.reset();
    if (pluginWindow && !pluginWindow->isVisible())
    {
        capturePluginState();
        pluginWindow.reset();
        editingPlugin.reset();
    }
    updateTransport();
    const bool hasOutput = audioEngine.getDeviceManager().getCurrentAudioDevice() != nullptr;
    outputStatus.setText(hasOutput ? "Audio ready" : "No audio output", juce::dontSendNotification);
    const auto& palette = theme.colours();
    outputStatus.setColour(juce::Label::textColourId, hasOutput ? palette.signal : palette.accent);
    if (mixerView.isVisible())
        mixer.repaint();

    const auto underruns = sequencer().underrunCount();
    if (!exporting && underruns != lastUnderruns)
        setStatus("Audio streaming fell behind. Playback continued.");
    lastUnderruns = underruns;
    if (exporting && !mediaWorker.get_stop_token().stop_requested())
        setStatus("Exporting WAV... " + juce::String(exportProgress.load() * 100.0f, 0) + "%");
}

void MainContentComponent::updateTransport()
{
    const bool playing = sequencer().isPlaying();
    const bool song = sequencer().isSongMode();
    const double beat = sequencer().position();
    playButton.setButtonText(playing ? "Pause" : "Play");
    playButton.setToggleState(playing, juce::dontSendNotification);
    modeButton.setButtonText(song ? "Song mode" : "Pattern mode");
    position.setText(juce::String(static_cast<int>(beat / 4.0) + 1) + " : "
                     + juce::String(static_cast<int>(beat) % 4 + 1), juce::dontSendNotification);
    playlist.playhead = song ? beat : -1.0;
    rack.playhead = piano.playhead = song ? -1.0 : beat;
    if (editor == 0)
        rack.repaint();
    else if (editor == 1)
    {
        piano.repaint();
        pianoRuler.repaint();
    }
    else if (editor == 2)
        playlist.repaint();
}

void MainContentComponent::updateOutputVolume()
{
    const auto level = static_cast<float>(outputVolume.getValue() / 100.0);
    sequencer().setOutputGain(level);
    browser.setOutputGain(level);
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
    bars.setSelectedId(workingPattern.getBars(), juce::dontSendNotification);
    playlist.patternId = pattern.id;
    selectChannel(selectedChannel);
    rack.repaint();
    playlist.repaint();
    sequencer().publish(project, pattern.id);
    resized();
}

void MainContentComponent::createPattern(bool copy)
{
    if (project.patterns.size() >= maxPatterns)
    {
        setStatus("This project already has 128 patterns.");
        return;
    }

    auto data = workingPattern;
    const auto id = nextId(project.patterns);
    if (copy)
        data.setName(workingPattern.getName().substring(0, 75) + " copy");
    else
    {
        data.setName("Pattern " + juce::String(id));
        for (auto& row : data.getChannels())
        {
            row.steps.fill(false);
            row.notes.clear();
        }
        data.setBars(1);
    }

    project.patterns.push_back({ id, std::move(data) });
    selectPattern(static_cast<int>(project.patterns.size()) - 1);
    refreshPatterns();
    publishEdit();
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
    if (editor == 1)
        resized();
}

void MainContentComponent::refreshRouting()
{
    routing.clear(juce::dontSendNotification);
    routing.addItem("Master", 1);
    for (int i = 1; i < static_cast<int>(project.buses.size()); ++i)
        routing.addItem("Insert " + juce::String(i), i + 1);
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

    const auto& source = project.channels[static_cast<std::size_t>(selectedChannel)];
    gain.setValue(source.mix.gain, juce::dontSendNotification);
    pan.setValue(source.mix.pan, juce::dontSendNotification);
    mute.setToggleState(source.mix.muted, juce::dontSendNotification);
    routing.setSelectedId(source.destination + 1, juce::dontSendNotification);
    const bool vst = source.instrument.kind == ProcessorKind::vst3;
    const bool sampler = source.instrument.kind == ProcessorKind::none;
    sampleStatus.setText(vst && !source.instrument.runtime ? "Plugin unavailable"
                         : sampler && !source.sample ? "Missing sample" : "", juce::dontSendNotification);
    relink.setButtonText(vst ? "Open instrument" : "Relink");
    relink.setEnabled(vst || sampler);
    relink.setTooltip(vst ? "Open the selected VST3 instrument" : source.file.getFullPathName());
}

void MainContentComponent::updateChannelMix()
{
    if (selectedChannel < 0)
        return;
    auto& source = project.channels[static_cast<std::size_t>(selectedChannel)];
    source.mix = { static_cast<float>(gain.getValue()), static_cast<float>(pan.getValue()), mute.getToggleState() };
    source.destination = std::max(0, routing.getSelectedId() - 1);
    publishEdit(!controlDragging);
}

void MainContentComponent::changePatternLength()
{
    const auto length = bars.getSelectedId();
    const auto id = project.patterns[static_cast<std::size_t>(activePattern)].id;
    const auto exceedsTimeline = std::any_of(project.clips.begin(), project.clips.end(), [id, length](const auto& clip)
    {
        return clip.patternId == id && clip.start + length * ticksPerBar > timelineLimit;
    });
    if (exceedsTimeline || !workingPattern.setBars(length))
    {
        bars.setSelectedId(workingPattern.getBars(), juce::dontSendNotification);
        setStatus(exceedsTimeline ? "This pattern would extend past the Playlist limit."
                                  : "Remove steps or notes beyond the new pattern end first.");
        return;
    }
    publishEdit();
    resized();
}

void MainContentComponent::runMediaWork(MediaWork work)
{
    if (mediaBusy)
    {
        setStatus("Wait for the current media operation to finish.");
        return;
    }
    if (mediaWorker.joinable())
        mediaWorker.join();
    mediaBusy = true;
    mediaWorker = std::jthread([safe = SafePointer(this), work = std::move(work)](std::stop_token stop)
    {
        auto complete = work(stop);
        juce::MessageManager::callAsync([safe, complete = std::move(complete)]
        {
            if (safe)
            {
                safe->mediaBusy = false;
                if (complete) complete();
            }
        });
    });
}

void MainContentComponent::publishEdit(bool commit)
{
    auto& pattern = project.patterns[static_cast<std::size_t>(activePattern)];
    pattern.data = workingPattern;
    if (commit && history.hasUncommittedChanges(project))
    {
        std::erase_if(project.assets, [this](const auto& asset)
        {
            return std::none_of(project.clips.begin(), project.clips.end(), [&](const auto& clip) { return clip.assetId == asset.id; });
        });
        history.commit(project);
    }
    sequencer().publish(project, pattern.id);
    updateTitle();
}

void MainContentComponent::updateTitle()
{
    dirty = history.dirty(project);
    const auto name = projectFile == juce::File() ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension();
    projectTitle.setText(name + (dirty ? " *" : ""), juce::dontSendNotification);
}

void MainContentComponent::undo(bool redo)
{
    if (controlDragging || (effectWindow && effectWindow->isEditing()))
        return;
    capturePluginState();
    if (!history.canUndo(redo))
        return;

    const auto patternId = project.patterns[static_cast<std::size_t>(activePattern)].id;
    const auto channelId = selectedChannel >= 0 ? project.channels[static_cast<std::size_t>(selectedChannel)].id : 0;
    pluginWindow.reset();
    editingPlugin.reset();
    history.restore(project, redo);
    hydrateProcessors();
    for (auto& channel : project.channels)
        if (channel.instrument.runtime)
            channel.instrument.runtime->restoreState(channel.instrument.state);
    for (auto& bus : project.buses)
        for (auto& effect : bus.effects)
            if (effect.runtime)
                effect.runtime->restoreState(effect.state);
    ++projectEpoch;
    playlist.clearSelection();
    refreshProject(patternId, channelId);
    updateTitle();
}

bool MainContentComponent::keyPressed(const juce::KeyPress& key)
{
    if (dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr)
        return false;
    const bool inPiano = editor == 1;
    if (inPiano && piano.isEditing())
        return false;
    if (inPiano && key == juce::KeyPress::escapeKey)
    {
        piano.clearSelection();
        return true;
    }
    const auto binding = std::find(keyBindings.begin(), keyBindings.end(), normaliseShortcut(key));
    if (binding == keyBindings.end())
        return false;
    switch (static_cast<Shortcut>(binding - keyBindings.begin()))
    {
        case Shortcut::playlist: showEditor(2); return true;
        case Shortcut::rack: showEditor(0); return true;
        case Shortcut::piano: showEditor(1); return true;
        case Shortcut::mixer: showEditor(3); return true;
        case Shortcut::play: playButton.onClick(); return true;
        case Shortcut::save: saveProject(false); return true;
        case Shortcut::undo: undo(false); return true;
        case Shortcut::redo:
        case Shortcut::redoAlternate: undo(true); return true;
        case Shortcut::selectNotes:
            if (inPiano) piano.selectAll();
            return inPiano;
        case Shortcut::deleteSelection:
            if (inPiano) piano.deleteSelected();
            return inPiano || (editor == 2 && playlist.deleteSelection());
        case Shortcut::duplicateNotes:
            if (inPiano) piano.duplicateSelected();
            return inPiano;
        case Shortcut::splitNotes:
            if (inPiano) piano.splitSelected();
            return inPiano;
        case Shortcut::cutNotes:
            if (inPiano) piano.cutSelected();
            return inPiano;
        case Shortcut::copyNotes:
            if (inPiano) piano.copySelected();
            return inPiano;
        case Shortcut::pasteNotes:
            if (inPiano) piano.pasteNotes();
            return inPiano;
        case Shortcut::count: break;
    }
    return false;
}

void MainContentComponent::refreshProject(int patternId, int channelId)
{
    const auto pattern = std::find_if(project.patterns.begin(), project.patterns.end(),
                                      [patternId](const auto& item) { return item.id == patternId; });
    activePattern = pattern == project.patterns.end() ? 0 : static_cast<int>(pattern - project.patterns.begin());
    const auto channel = std::find_if(project.channels.begin(), project.channels.end(),
                                      [channelId](const auto& item) { return item.id == channelId; });
    selectedChannel = channel == project.channels.end() ? (project.channels.empty() ? -1 : 0)
                                                       : static_cast<int>(channel - project.channels.begin());
    bpm.setValue(project.bpm, juce::dontSendNotification);
    channelPicker.clear(juce::dontSendNotification);
    for (const auto& source : project.channels)
        channelPicker.addItem(source.name, channelPicker.getNumItems() + 1);
    refreshRouting();
    refreshPatterns();
    mixer.refresh();
    selectPattern(activePattern);
    resized();
}

void MainContentComponent::replaceProject(engine::Project next, const juce::File& file)
{
    sequencer().stop();
    browser.stopPreview();
    effectWindow.reset();
    pluginWindow.reset();
    editingPlugin.reset();
    project = std::move(next);
    hydrateProcessors();
    projectFile = file;
    ++projectEpoch;
    history.reset(project);
    playlist.clearSelection();
    refreshProject(0, 0);
    rackView.setViewPosition(0, 0);
    playlistView.setViewPosition(0, 0);
    mixerView.setViewPosition(0, 0);
    pianoView.setViewPosition(0, (127 - 60) * PianoRollComponent::rowHeight - 75);
    updateTitle();

    const auto missingSamples = std::count_if(project.channels.begin(), project.channels.end(),
                                               [](const auto& channel) { return channel.instrument.kind == ProcessorKind::none && !channel.sample; });
    const auto missingAudio = std::count_if(project.assets.begin(), project.assets.end(),
                                            [](const auto& asset) { return !asset.stream; });
    const bool missingPlugin = std::any_of(project.channels.begin(), project.channels.end(), [](const auto& channel)
    { return channel.instrument.kind == ProcessorKind::vst3 && !channel.instrument.runtime; })
        || std::any_of(project.buses.begin(), project.buses.end(), [](const auto& bus)
        { return std::any_of(bus.effects.begin(), bus.effects.end(), [](const auto& slot) { return !slot.runtime; }); });
    if (missingPlugin)
        setStatus("Some plugins are unavailable. Scan their VST3 folder to enable them.");
    else if (missingSamples + missingAudio > 0)
        setStatus(juce::String(missingSamples + missingAudio) + " missing source(s). Relink in the Rack or Playlist.");
    else
        setStatus(file == juce::File() ? "Add a sample from the Library to begin." : "Opened " + file.getFileName());
}

void MainContentComponent::showFileMenu()
{
    if (chooser != nullptr)
        return;
    juce::PopupMenu menu;
    menu.addItem(1, "New", !mediaBusy);
    menu.addItem(2, "Open...", !mediaBusy);
    menu.addSeparator();
    menu.addItem(3, "Save");
    menu.addItem(4, "Save As...");
    juce::PopupMenu exportMenu;
    exportMenu.addItem(6, "48 kHz / 24-bit stereo");
    exportMenu.addItem(7, "44.1 kHz / 24-bit stereo");
    menu.addSubMenu("Export Song as WAV", exportMenu, !mediaBusy && !project.clips.empty());
    menu.addSeparator();
    menu.addItem(8, "Undo", history.canUndo());
    menu.addItem(9, "Redo", history.canUndo(true));
    menu.addSeparator();
    menu.addItem(10, "Scan installed VST3 plugins", !mediaBusy);
    menu.addItem(11, "Scan a VST3 folder...", !mediaBusy);
    menu.addSeparator();
    menu.addItem(5, "Quit");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileButton),
        [safe = SafePointer(this)](int choice)
        {
            if (!safe)
                return;
            switch (choice)
            {
                case 1: safe->confirmDiscard([safe] { if (safe != nullptr) safe->replaceProject({}); }); break;
                case 2: safe->confirmDiscard([safe] { if (safe != nullptr) safe->openProject(); }); break;
                case 3: safe->saveProject(false); break;
                case 4: safe->saveProject(true); break;
                case 5: safe->requestQuit(); break;
                case 6: safe->promptExport(48000); break;
                case 7: safe->promptExport(44100); break;
                case 8: safe->undo(false); break;
                case 9: safe->undo(true); break;
                case 10: safe->scanPlugins(false); break;
                case 11: safe->scanPlugins(true); break;
                default: break;
            }
        });
}

void MainContentComponent::confirmDiscard(Action action)
{
    capturePluginState();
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
        ? projectFolder().getChildFile("Untitled.musika") : projectFile;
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
    capturePluginState();
    const auto result = storage::ProjectSerializer::saveProject(file, project);
    if (result.failed())
    {
        setStatus(result.getErrorMessage());
        return;
    }

    projectFile = file;
    history.markSaved();
    updateTitle();
    setStatus("Saved " + file.getFileName());
    if (after)
        after();
}

void MainContentComponent::showAudioSettings()
{
    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Audio Settings";
    dialog.dialogBackgroundColour = theme.colours().panel;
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
    : DocumentWindow(name, workspace::palettes.front().background, allButtons, false)
{
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setResizeLimits(920, 535, 4096, 2160);
    centreWithSize(1300, 800);
    setContentOwned(new MainContentComponent(engine), false);
    addToDesktop();
    if (auto* peer = getPeer())
        peer->setIcon(brandIcon());
    setVisible(true);
}

void MainWindow::openProjectFromShell(const juce::File& file)
{
    if (isMinimised())
        setMinimised(false);
    toFront(true);
    if (auto* content = dynamic_cast<MainContentComponent*>(getContentComponent()))
        content->openProjectFromShell(file);
}

void MainWindow::closeButtonPressed()
{
    if (auto* content = dynamic_cast<MainContentComponent*>(getContentComponent()))
        content->requestQuit();
}
}
