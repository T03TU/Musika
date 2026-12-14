#include "MainWindow.h"
#include "ChordPresets.h"
#include "../engine/SamplerCache.h"
#include "../engine/StreamSource.h"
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
    : audioEngine(engine), browser(directoryManager, engine.getDeviceManager()), rack(workingPattern, project),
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
    applyMidiScale();
    applyWorkspaceTheme();
    applyMetronomeSettings(false);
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
    setWantsKeyboardFocus(true);
    for (auto* component : std::initializer_list<juce::Component*> {
        &browser, &librarySplitter, &editorsWorkspace, &fileButton, &playButton, &stopButton, &recordAudio, &modeButton,
        &metronomeButton, &precountButton, &tapTempoButton,
        &audioButton, &bpm, &position, &projectTitle, &patternPicker, &newPattern, &duplicate, &rename,
        &typingPiano, &typingOptions, &midiActivity, &recordNotes, &midiMappings,
        &channelPicker, &routing, &mute, &gain, &pan, &relink, &openSamplerButton, &sampleStatus, &status,
        &bars, &cancelExport, &workspaceButton, &inspectorTitle, &outputStatus, &settingsButton, &libraryPanel,
        &channelPanel, &routingTitle, &outputVolume, &maximiseEditor })
        addAndMakeVisible(*component);

    librarySplitter.onDrag = [this](int dx)
    {
        libraryWidth = juce::jlimit(220, 380, libraryWidth + dx);
        resized();
    };
    librarySplitter.onDragEnd = [this] { saveWorkspaceSettings(); };

    for (const auto pane : Workspace::panes)
    {
        auto& button = editors[static_cast<std::size_t>(pane)];
        button.setButtonText(Workspace::name(pane));
        button.setComponentID("navigation");
        addAndMakeVisible(button);
        button.onClick = [this, pane] { showEditor(pane); };
    }

    newPattern.setButtonText("+ Pattern");
    settingsButton.onClick = [this] { showSettings(SettingsPage::workspace); };
    maximiseEditor.onClick = [this] { editorsWorkspace.toggleMaximise(); };
    libraryPanel.onClick = [this] { togglePanel(libraryExpanded); };
    channelPanel.onClick = [this] { togglePanel(channelExpanded); };
    workspaceButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Reset layout");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&workspaceButton), [safe = SafePointer(this)](int result)
        {
            if (safe && result == 1)
                safe->editorsWorkspace.reset();
        });
    };
    velocityPanel.onClick = [this] { showNoteControl(PianoRollComponent::NoteControl::velocity); };
    notePanPanel.onClick = [this] { showNoteControl(PianoRollComponent::NoteControl::pan); };
    fileButton.onClick = [this] { showFileMenu(); };
    playButton.onClick = [this]
    {
        if (audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
            setStatus("No audio output. Choose a device in Audio Settings.");
        else
        {
            if (sequencer().isPlaying())
            {
                finishRecording();
                if (audioEngine.getAudioRecorder().isRecording())
                    stopAudioRecordingSession();
            }
            disarmStepEntry();
            const bool starting = !sequencer().isPlaying();
            if (starting && recordAudio.getToggleState() && !audioEngine.getAudioRecorder().isRecording())
            {
                startAudioRecordingSession();
                if (!audioEngine.getAudioRecorder().isRecording())
                    return;
            }
            sequencer().togglePlay();
        }
    };
    stopButton.onClick = [this]
    {
        finishRecording();
        if (audioEngine.getAudioRecorder().isRecording())
            stopAudioRecordingSession();
        audioEngine.getLiveMidi().reset();
        if (stepEntry.isArmed())
            seekStepEntry(0);
        sequencer().stop();
        browser.stopPreview();
    };
    recordAudio.setTooltip("Record armed mixer tracks to Playlist audio");
    recordAudio.onClick = [this]
    {
        const bool next = !recordAudio.getToggleState();
        if (next)
        {
            const bool anyArmed = std::any_of(project.buses.begin() + 1, project.buses.end(),
                [](const Bus& b)
                {
                    return b.inputBinding.recordArmed
                        && (b.inputBinding.pickup != RecordingPickup::ext || b.inputBinding.hasExternalInput());
                });
            if (!anyArmed)
            {
                setStatus("Arm an insert track with an input or wet pickup to record audio.");
                recordAudio.setToggleState(false, juce::dontSendNotification);
                return;
            }
            recordAudio.setToggleState(true, juce::dontSendNotification);
            if (sequencer().isPlaying())
                startAudioRecordingSession();
            else
                setStatus("Audio recording armed. Press Play to record.");
        }
        else
        {
            recordAudio.setToggleState(false, juce::dontSendNotification);
            if (audioEngine.getAudioRecorder().isRecording())
                stopAudioRecordingSession();
            else
                setStatus("Audio recording disarmed.");
        }
    };
    modeButton.onClick = [this]
    {
        finishRecording();
        if (audioEngine.getAudioRecorder().isRecording())
            stopAudioRecordingSession();
        disarmStepEntry();
        sequencer().setSongMode(!sequencer().isSongMode());
        updateTransport();
    };
    metronomeButton.onClick = [this] { toggleMetronome(); };
    metronomeRightClick.onPopup = [this] { showMetronomeMenu(); };
    metronomeButton.addMouseListener(&metronomeRightClick, false);
    precountButton.onClick = [this] { togglePrecount(); };
    precountRightClick.onPopup = [this] { showPrecountMenu(); };
    precountButton.addMouseListener(&precountRightClick, false);
    tapTempoButton.onClick = [this] { showTempoTapper(); };
    tapTempoButton.setTooltip("Tempo Tapper (Ctrl+F5)");
    bpmRightClick.onPopup = [this] { showTempoMenu(); };
    bpm.addMouseListener(&bpmRightClick, true);
    bpm.setTooltip("Project tempo (BPM). Drag or double-click to edit, right-click for Tempo Tapper (Ctrl+F5).");
    audioButton.onClick = [this] { showSettings(SettingsPage::audio); };
    typingPiano.onClick = [this] { toggleTypingPiano(); };
    typingOptions.onClick = [this] { showTypingOptions(); };
    stepEntryButton.onClick = [this] { toggleStepEntry(); };
    stepBack.onClick = [this] { navigateStepEntry(false); };
    stepForward.onClick = [this] { navigateStepEntry(true); };
    recordNotes.onClick = [this] { toggleRecording(); };
    midiMappings.onClick = [this] { showMidiMappings(); };
    stepEntryButton.setTooltip("Enter notes and chords with the transport stopped.");
    stepBack.setTooltip("Move the step cursor back one step. Numpad /");
    stepForward.setTooltip("Insert a rest or extend held notes. Numpad *");
    refreshStepEntry();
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
    rackFilter.setTitle("Channel Rack filter");
    rackFilter.addItem("All", static_cast<int>(ChannelRackComponent::Filter::all));
    rackFilter.addItem("Instruments", static_cast<int>(ChannelRackComponent::Filter::instruments));
    rackFilter.addItem("Audio", static_cast<int>(ChannelRackComponent::Filter::audio));
    rackFilter.setSelectedId(static_cast<int>(rack.getFilter()), juce::dontSendNotification);
    rackFilter.onChange = [this] { setRackFilter(static_cast<ChannelRackComponent::Filter>(rackFilter.getSelectedId())); };
    addRackAudio.onClick = [this] { chooseRackAudio(); };
    addRackAudio.setTooltip("Add a reusable audio source for the Playlist");
    stepParameters.setClickingTogglesState(true);
    stepParameters.setTooltip("Edit the selected instrument's step velocity or pan");
    stepParameters.onClick = [this] { refreshRack(); };
    stepParameter.setTitle("Step parameter");
    stepParameter.addItem("Velocity", static_cast<int>(ChannelRackComponent::StepParameter::velocity));
    stepParameter.addItem("Pan", static_cast<int>(ChannelRackComponent::StepParameter::pan));
    stepParameter.setSelectedId(static_cast<int>(ChannelRackComponent::StepParameter::velocity), juce::dontSendNotification);
    stepParameter.onChange = [this] { refreshRack(); };
    patternPicker.onChange = [this]
    {
        selectPattern(patternPicker.getSelectedItemIndex());
        if (!sequencer().isSongMode()) sequencer().seek(0.0);
    };
    channelPicker.onChange = [this]
    {
        selectChannel(channelPicker.getSelectedItemIndex());
        if (editorsWorkspace.active() == Pane::piano && piano.isShowing())
            piano.grabKeyboardFocus();
    };
    newPattern.onClick = [this] { createPattern(false); };
    duplicate.onClick = [this] { createPattern(true); };
    rename.onClick = [this] { renamePattern(); };
    for (auto* button : { &addInstrumentButton, &addPianoInstrument })
        button->onClick = [this, button] { showInstruments(*button); };
    for (auto* button : { &moveSequenceButton, &movePianoSequence })
    {
        button->onClick = [this, button] { showMoveSequenceMenu(*button); };
        button->setTooltip("Move this channel's notes and steps in the active pattern to another channel.");
    }
    relink.onClick = [this]
    {
        if (selectedChannel >= 0 && isHostedInstrument(project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind))
            openInstrument();
        else
            relinkSample();
    };
    openSamplerButton.setTooltip("Open Channel Sampler settings (SMP / INS / MISC)");
    openSamplerButton.onClick = [this]
    {
        if (selectedChannel >= 0)
            openSampler(selectedChannel);
    };

    position.setJustificationType(juce::Justification::centred);
    projectTitle.setFont(workspace::font(15.0f, juce::Font::bold));
    position.setFont(workspace::font(17.0f, juce::Font::bold));
    inspectorTitle.setText("Channel", juce::dontSendNotification);
    inspectorTitle.setFont(workspace::font(17.0f, juce::Font::bold));
    channelPicker.setTextWhenNothingSelected("No channel selected");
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
    rack.onOpenSampler = [this](int channel) { openSampler(channel); };
    rack.onOpenAudioSampler = [this](int assetId) { openAudioAssetInSampler(assetId); };
    rack.onOpenPiano = [this](int channel, Tick tick) { openChannelPiano(channel, tick); };
    rack.onEdit = [this](int channel)
    {
        if (channel == selectedChannel)
            piano.clearSelection();
        publishEdit();
        piano.repaint();
        noteLane.repaint();
    };
    rack.canEditSequence = [this] { return !piano.isEditing() && !controlDragging && !rack.isEditingMix(); };
    rack.onMixEdit = [this](int channel, bool commit)
    {
        if (channel == selectedChannel)
            refreshChannel();
        publishEdit(commit);
    };
    piano.onEdit = [this] { publishEdit(); };
    piano.onFirstNote = [this]
    {
        ProcessorSlot slot;
        slot.kind = ProcessorKind::tone;
        slot.name = "Basic Synth";
        addInstrument(std::move(slot), false);
    };
    mixer.onEffects = [this](int bus, int slot, juce::Component& anchor) { showEffects(bus, slot, anchor); };
    playlist.onEdit = [this] { refreshPatterns(); publishEdit(); };
    mixer.onEdit = [this](bool commit) { publishEdit(commit); };
    mixer.onSoloChange = [this]
    {
        clearMixerSolo.setEnabled(mixer.soloTracks().any());
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id, mixer.soloTracks(), projectEpoch);
    };
    clearMixerSolo.onClick = [this] { mixer.clearSolo(); };
    clearMixerSolo.setEnabled(false);
    mixer.onStatus = playlist.onStatus = [this](const juce::String& message) { setStatus(message); };
    rack.onImport = browser.onAddSample = [this](const juce::File& file) { importSample(file); };
    rack.onImportAudio = browser.onAddAudioSource = [this](const juce::File& file) { importAudio(file); };
    editorsWorkspace.onAddInstrument = rack.onAddInstrument = browser.onAddInstrument =
        [this](const juce::String& payload) { addBrowserInstrument(payload); };
    browser.onAddEffect = [this](const juce::String& payload) { addBrowserEffect(mixer.selectedBus(), payload); };
    mixer.onDropEffect = [this](int bus, const juce::String& payload) { addBrowserEffect(bus, payload); };
    browser.onOpenProject = [this](const juce::File& file)
    {
        confirmDiscard([safe = SafePointer(this), file]
        {
            if (safe) safe->loadProjectFile(file);
        });
    };
    browser.onSelectPattern = [this](int patternId)
    {
        for (int i = 0; i < static_cast<int>(project.patterns.size()); ++i)
            if (project.patterns[static_cast<std::size_t>(i)].id == patternId)
            {
                selectPattern(i);
                showEditor(Pane::rack);
                return;
            }
    };
    browser.onSelectChannel = [this](int channelId)
    {
        for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
            if (project.channels[static_cast<std::size_t>(i)].id == channelId)
            {
                selectChannel(i);
                showEditor(Pane::rack);
                return;
            }
    };
    browser.onOpenEffect = [this](int bus, int slot)
    {
        if (juce::isPositiveAndBelow(bus, static_cast<int>(project.buses.size()))
            && juce::isPositiveAndBelow(slot, static_cast<int>(project.buses[static_cast<std::size_t>(bus)].effects.size())))
        {
            showEditor(Pane::mixer);
            editEffect(bus, static_cast<std::size_t>(slot));
        }
    };
    browser.onRestoreHistory = [this](std::uint64_t rev) { restoreHistoryRevision(rev); };
    rack.onRemoveAudio = [this](int id)
    {
        if (project.removeUnusedAudioSource(id))
            publishEdit();
    };
    playlist.onImport = [this](const juce::File& file, int lane, Tick tick) { importAudio(file, AudioPlacement { lane, tick }); };
    playlist.onPlaceAudio = [this](int id, int lane, Tick tick) { placeRackAudio(id, lane, tick); };
    playlist.onPlacePattern = [this](int patId, int lane, Tick tick) { placePatternClip(patId, lane, tick); };
    rack.onRelinkAudio = playlist.onRelink = [this](int assetId) { relinkAudio(assetId); };
    playlist.onOpenAudioSampler = [this](int assetId) { openAudioAssetInSampler(assetId); };
    playlist.onSeek = [this](double beat)
    {
        finishRecording();
        sequencer().seek(beat, true);
        updateTransport();
    };
    rack.onSeek = [this](double beat)
    {
        finishRecording();
        sequencer().seek(beat, false);
        updateTransport();
    };
    piano.onSeek = [this](double beat)
    {
        if (stepEntry.isArmed())
            seekStepEntry(toTicks(beat));
        else
            rack.onSeek(beat);
    };
    for (int i = 1; i <= maxPatternBars; ++i)
        bars.addItem(juce::String(i) + (i == 1 ? " bar" : " bars"), i);
    bars.setTitle("Pattern length");
    bars.onChange = [this] { changePatternLength(); };
    const auto configureSnap = [](juce::ComboBox& picker, Tick& value, juce::Component& grid, const char* title)
    {
        picker.setTitle(title);
        for (const auto* label : { "Bar", "Beat", "1/8", "1/16", "1/32", "Free" })
            picker.addItem(label, picker.getNumItems() + 1);
        constexpr std::array<Tick, 6> resolutions { ticksPerBar, ticksPerBeat, ticksPerBeat / 2, ticksPerStep, ticksPerBeat / 8, 1 };
        const auto index = std::find(resolutions.begin(), resolutions.end(), value) - resolutions.begin();
        picker.setSelectedItemIndex(static_cast<int>(index), juce::dontSendNotification);
        picker.onChange = [&picker, &value, &grid, resolutions]
        {
            const int choice = picker.getSelectedItemIndex();
            if (juce::isPositiveAndBelow(choice, static_cast<int>(resolutions.size())))
            {
                value = resolutions[static_cast<std::size_t>(choice)];
                grid.repaint();
            }
        };
    };
    const auto configureZoom = [this](juce::ComboBox& picker, int& value, int base, const char* title)
    {
        picker.setTitle(title);
        for (const auto* label : { "25%", "50%", "100%", "150%", "200%", "300%" })
            picker.addItem(label, picker.getNumItems() + 1);
        picker.setSelectedItemIndex(2, juce::dontSendNotification);
        constexpr std::array<int, 6> scales { 25, 50, 100, 150, 200, 300 };
        picker.onChange = [this, &picker, &value, base, scales]
        {
            const int choice = picker.getSelectedItemIndex();
            if (juce::isPositiveAndBelow(choice, static_cast<int>(scales.size())))
            {
                value = base * scales[static_cast<std::size_t>(choice)] / 100;
                editorsWorkspace.resized();
            }
        };
    };
    configureSnap(pianoSnap, piano.snap, piano, "Piano Roll snap");
    pianoSnap.onChange = [this, change = std::move(pianoSnap.onChange)]
    {
        change();
        if (const auto tick = stepEntry.position())
            seekStepEntry(*tick);
    };
    configureSnap(playlistSnap, playlist.snap, playlist, "Playlist snap");
    configureZoom(pianoZoom, piano.pixelsPerBeat, 115, "Piano Roll zoom");
    configureZoom(playlistZoom, playlist.pixelsPerBar, 108, "Playlist zoom");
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
        mixer.revealLastInsert();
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
    directoryManager.rescanAll();
    browser.loadBrowserState(browserStateFile());
    syncBrowser();

    setupWorkspace();
    setSize(1300, 800);
    replaceProject({});
    sequencer().setSongMode(true);
    updateWorkspaceNavigation();
    audioEngine.getDeviceManager().addChangeListener(this);
    mixer.setAvailableInputs(audioEngine.getAvailableInputChannels());
    mixer.setSampleRate(deviceRate());
    juce::Desktop::getInstance().addFocusChangeListener(this);
    startTimerHz(30);
}

MainContentComponent::~MainContentComponent()
{
    stopTimer();
    chooser.reset();
    browser.stopPreview();
    audioEngine.getDeviceManager().removeChangeListener(this);
    if (audioEngine.getAudioRecorder().isRecording())
    {
        sequencer().endAudioRecording();
        audioEngine.getAudioRecorder().stopSession({});
    }
    if (auto* window = settingsWindow.getComponent())
    {
        window->setContentOwned(nullptr, false);
        window->setLookAndFeel(nullptr);
        window->exitModalState(0);
    }
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    audioEngine.getLiveMidi().reset();
    effectWindow.reset();
    hexionWindow.reset();
    samplerWindow.reset();
    stopSamplerCacheWorker();
    if (tempoTapperWindow)
    {
        tempoTapperWindow->setLookAndFeel(nullptr);
        tempoTapperWindow.reset();
    }
    pluginWindow.reset();
    editingPlugin.reset();
    mediaWorker.request_stop();
    if (mediaWorker.joinable())
        mediaWorker.join();
    project.assets.clear();
    project.channels.clear();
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

juce::File MainContentComponent::browserStateFile() const
{
    return libraryConfig().getSiblingFile("browser_state.json");
}

void MainContentComponent::syncBrowser()
{
    browser.syncDawState({ &project, &history, &pluginManager, &globalMidiLinks, projectFile });
}

void MainContentComponent::placePatternClip(int patId, int lane, Tick start)
{
    const auto* pat = project.findPattern(patId);
    if (pat == nullptr || !juce::isPositiveAndBelow(lane, project.lanes.size())
        || start < 0 || project.clips.size() >= maxClips
        || start + pat->data.length() > timelineLimit)
    {
        setStatus("This pattern clip could not be placed there.");
        return;
    }
    project.clips.push_back({ nextId(project.clips), lane, start, patId });
    playlist.fit();
    publishEdit();
    playlist.repaint();
    setStatus("Placed " + pat->data.getName() + " on the Playlist.");
}

void MainContentComponent::restoreHistoryRevision(std::uint64_t rev)
{
    const int steps = history.stepsToRevision(rev);
    if (steps == 0)
        return;
    const bool redo = steps > 0;
    const int count = std::abs(steps);
    for (int i = 0; i < count; ++i)
        undo(redo);
}

juce::File MainContentComponent::projectFolder() const
{
    if (projectFile != juce::File() && projectFile.getParentDirectory().isDirectory())
        return projectFile.getParentDirectory();
    const auto documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    return documents.isDirectory() ? documents : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
}

void MainContentComponent::updateHeaderLogo()
{
    constexpr int logoSize = 128;
    static const auto source = brandIcon().rescaled(logoSize, logoSize);
    if (source.isNull())
        return;

    const auto& palette = theme.colours();
    const auto badge = palette.panel.interpolatedWith(palette.raised, 0.65f);
    auto accent = palette.accent;
    const auto brightness = accent.getPerceivedBrightness();
    const auto minimumBrightness = badge.getPerceivedBrightness() + 0.35f;
    if (brightness < minimumBrightness)
        accent = accent.interpolatedWith(juce::Colours::white, (minimumBrightness - brightness) / (1.0f - brightness));

    const auto highlight = accent.interpolatedWith(palette.text, 0.55f);
    juce::ColourGradient shades(palette.panel, 0.0f, 0.0f, highlight, 1.0f, 0.0f, false);
    // The source artwork's green channel carries the separation between the dark badge and the mark.
    shades.addColour(8.0 / 255.0, palette.panel);
    shades.addColour(32.0 / 255.0, badge);
    shades.addColour(225.0 / 255.0, accent);

    headerLogo = juce::Image(juce::Image::RGB, logoSize, logoSize, false);
    const juce::Image::BitmapData input(source, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData output(headerLogo, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < logoSize; ++y)
        for (int x = 0; x < logoSize; ++x)
            output.setPixelColour(x, y, shades.getColourAtPosition(input.getPixelColour(x, y).getGreen() / 255.0));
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

    g.drawImageWithin(headerLogo, 14, 12, 32, 32, juce::RectanglePlacement::centred);
    g.setColour(palette.text);
    g.setFont(workspace::font(21.0f, juce::Font::bold));
    g.drawText("Musika", 51, 0, 78, 56, juce::Justification::centredLeft);

    for (const auto& area : { sidebarBounds, headerBounds, inspectorBounds })
    {
        if (area.isEmpty())
            continue;
        g.setColour(palette.panel);
        g.fillRoundedRectangle(area.toFloat(), 8.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 8.0f, 1.0f);
    }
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

void MainContentComponent::timerCallback()
{
    drainRecording();
    if (recording && audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
        finishRecording();
    if (audioEngine.getAudioRecorder().isRecording()
        && (!sequencer().isPlaying() || audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr))
        stopAudioRecordingSession();
    if (stepEntry.isArmed() && (sequencer().isPlaying() || sequencer().isSongMode() || !piano.isShowing()))
        disarmStepEntry();
    if (piano.isEditing() && !stepEntry.pending().empty())
        seekStepEntry(*stepEntry.position());
    releaseTypingKeys(!canPlayTypingKeys(getCurrentlyFocusedComponent()));
    drainMidiInput();
    flushMidiControlChanges(false);
    const auto mapped = juce::Time::getMillisecondCounterHiRes() - lastMappedControl < 450.0;
    midiActivity.setText(mapped ? midiMappingStatus : audioEngine.getLiveMidi().activeRecently() ? "MIDI activity" : "MIDI idle",
                         juce::dontSendNotification);
    sequencer().collectRetired();
    prepareProcessorRates();
    if (effectWindow && !effectWindow->isVisible())
        effectWindow.reset();
    if (hexionWindow && !hexionWindow->isVisible())
        hexionWindow.reset();
    if (samplerWindow && !samplerWindow->isVisible())
        samplerWindow.reset();
    if (tempoTapperWindow && !tempoTapperWindow->isVisible())
    {
        sequencer().setTempoNudge(1.0);
        tempoTapperWindow->setLookAndFeel(nullptr);
        tempoTapperWindow.reset();
    }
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
    if (mixer.isShowing())
        mixer.refreshMeters();

    const auto underruns = sequencer().underrunCount();
    if (!exporting && underruns != lastUnderruns)
        setStatus("Audio streaming fell behind. Playback continued.");
    lastUnderruns = underruns;
    if (exporting && !mediaWorker.get_stop_token().stop_requested())
        setStatus("Exporting WAV... " + juce::String(exportProgress.load() * 100.0f, 0) + "%");
}

void MainContentComponent::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &audioEngine.getDeviceManager())
    {
        mixer.setAvailableInputs(audioEngine.getAvailableInputChannels());
        mixer.setSampleRate(deviceRate());
        saveWorkspaceSettings();
        if (audioEngine.getAudioRecorder().isRecording()
            && audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
            stopAudioRecordingSession();
    }
}

void MainContentComponent::startAudioRecordingSession()
{
    if (audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr
        || audioEngine.getAudioRecorder().isRecording())
        return;

    const auto folder = storage::DirectoryManager::recordedAudioFolder(projectFile);
    const auto latency = audioEngine.getLatencyInfo();
    auto* session = audioEngine.getAudioRecorder().startSession(
        project, latency.sampleRate, folder, latency.rtlSamples);
    if (session == nullptr)
    {
        recordAudio.setToggleState(false, juce::dontSendNotification);
        setStatus("Arm an insert track with an input or wet pickup to record audio.");
        return;
    }

    sequencer().beginAudioRecording(session);
    mixer.setRecordingLocked(true);
    setStatus("Recording audio...");
}

void MainContentComponent::stopAudioRecordingSession()
{
    if (!audioEngine.getAudioRecorder().isRecording())
    {
        mixer.setRecordingLocked(false);
        return;
    }

    sequencer().endAudioRecording();
    audioEngine.getAudioRecorder().stopSession(
        [safe = SafePointer(this), epoch = projectEpoch](std::vector<RecordedTrackResult> results)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;

            if (results.empty())
            {
                safe->setStatus("No audio frames recorded.");
                return;
            }

            int addedCount = 0;
            for (const auto& result : results)
            {
                if (safe->project.assets.size() >= maxAudioAssets || safe->project.clips.size() >= maxClips)
                    break;
                const Tick newStart = static_cast<Tick>(std::max<juce::int64>(0, result.startTick));
                if (newStart >= engine::timelineLimit)
                    continue;

                auto stream = StreamSource::open(result.file);
                if (!stream || stream->failed() || stream->length() <= 0)
                    continue;

                const double sampleRate = std::max(1.0, result.sampleRate);
                const double maxBeats = std::max(0.0, engine::toBeats(engine::timelineLimit) - engine::toBeats(newStart));
                const juce::int64 maxFrames = static_cast<juce::int64>(std::floor(
                    maxBeats * 60.0 / std::max(1.0, safe->project.bpm) * sampleRate));
                const juce::int64 clampedFrames = std::min<juce::int64>(result.frames, maxFrames);
                if (clampedFrames <= 0)
                    continue;

                const int assetId = nextId(safe->project.assets);
                safe->project.assets.push_back(AudioAsset {
                    assetId, result.file, stream->sampleRate(), stream->length(), stream, true
                });

                const Tick newLength = std::max<Tick>(1, static_cast<Tick>(std::llround(
                    static_cast<double>(clampedFrames) / sampleRate
                    * safe->project.bpm / 60.0 * static_cast<double>(ticksPerBeat))));
                const Tick newEnd = newStart + newLength;

                int chosenLane = -1;
                for (int lane = 0; lane < safe->project.lanes.size(); ++lane)
                {
                    const bool overlaps = std::any_of(safe->project.clips.begin(), safe->project.clips.end(),
                        [&](const Clip& clip)
                        {
                            if (clip.lane != lane)
                                return false;
                            const Tick clipLen = std::max<Tick>(1, static_cast<Tick>(std::llround(
                                safe->project.clipBeats(clip) * static_cast<double>(ticksPerBeat))));
                            return clip.start < newEnd && (clip.start + clipLen) > newStart;
                        });
                    if (!overlaps)
                    {
                        chosenLane = lane;
                        break;
                    }
                }
                if (chosenLane < 0)
                {
                    if (safe->project.lanes.size() < maxLanes)
                    {
                        chosenLane = safe->project.lanes.size();
                        safe->project.lanes.add("Lane " + juce::String(chosenLane + 1));
                    }
                    else
                    {
                        chosenLane = 0;
                    }
                }

                safe->project.clips.push_back(Clip {
                    nextId(safe->project.clips),
                    chosenLane,
                    newStart,
                    0,
                    assetId,
                    0,
                    clampedFrames,
                    0,
                    0,
                    result.isWetTap ? 0 : result.busIndex,
                    0,
                    0
                });
                ++addedCount;
            }

            if (addedCount > 0)
            {
                safe->playlist.fit();
                safe->publishEdit(true);
                safe->playlist.repaint();
                safe->rack.refreshRows();
                safe->setStatus("Recorded " + juce::String(addedCount) + " audio take(s).");
            }
            else
            {
                safe->setStatus("Audio recording stopped.");
            }
        });
    mixer.setRecordingLocked(false);
}

void MainContentComponent::updateTransport()
{
    const bool playing = sequencer().isPlaying();
    const bool song = sequencer().isSongMode();
    const bool precounting = sequencer().isInPrecount();
    const double beat = sequencer().position();
    using Icon = WorkspaceIconButton::Icon;
    playButton.setPresentation(playing ? Icon::pause : Icon::play, playing ? "Pause" : "Play");
    playButton.setToggleState(playing, juce::dontSendNotification);
    modeButton.setPresentation(song ? Icon::songMode : Icon::patternMode, song ? "Song mode" : "Pattern mode");

    const double beatStep = 4.0 / static_cast<double>(metronomeSettings.timeSigDenom);
    const double barBeats = static_cast<double>(metronomeSettings.timeSigNum) * beatStep;
    const auto& palette = theme.colours();
    if (precounting)
    {
        const int barsTotal = std::max(1, metronomeSettings.precountBars);
        const double totalBeats = static_cast<double>(barsTotal) * barBeats;
        const double elapsed = std::max(0.0, totalBeats - sequencer().precountRemainingBeats());
        const int barIndex = -(barsTotal - std::min(barsTotal - 1, static_cast<int>(elapsed / barBeats)));
        const int beatInBar = (static_cast<int>(elapsed / beatStep) % metronomeSettings.timeSigNum) + 1;
        position.setColour(juce::Label::textColourId, palette.accent);
        position.setText(juce::String(barIndex) + " : " + juce::String(beatInBar), juce::dontSendNotification);
    }
    else
    {
        const int barNum = static_cast<int>(beat / barBeats) + 1;
        const int beatInBar = (static_cast<int>(beat / beatStep) % metronomeSettings.timeSigNum) + 1;
        position.setColour(juce::Label::textColourId, palette.text);
        position.setText(juce::String(barNum) + " : " + juce::String(beatInBar), juce::dontSendNotification);
    }

    playlist.playhead = song ? beat : -1.0;
    rack.playhead = piano.playhead = song ? -1.0 : beat;
    if (rackView.isShowing())
        rack.repaint();
    if (pianoView.isShowing())
    {
        piano.repaint();
        pianoRuler.repaint();
    }
    if (playlistView.isShowing())
        playlist.repaint();
}

void MainContentComponent::applyMetronomeSettings(bool save)
{
    metronomeSettings.previewBus = juce::jlimit(0, static_cast<int>(project.buses.size()) - 1, metronomeSettings.previewBus);
    sequencer().setMetronomeSettings(metronomeSettings);
    refreshMetronomeControls();
    if (save)
        saveWorkspaceSettings();
}

void MainContentComponent::refreshMetronomeControls()
{
    metronomeButton.setToggleState(metronomeSettings.enabled, juce::dontSendNotification);
    metronomeButton.setTooltip(juce::String(metronomeSettings.enabled ? "Disable" : "Enable")
        + " metronome (Ctrl+M). Right-click for sound, gain, meter, and routing.");
    precountButton.setToggleState(metronomeSettings.precountBars > 0, juce::dontSendNotification);
    precountButton.setTooltip("Recording precount: "
        + (metronomeSettings.precountBars == 0 ? juce::String("Off")
            : juce::String(metronomeSettings.precountBars) + (metronomeSettings.precountBars == 1 ? " bar" : " bars"))
        + " (Ctrl+P). Right-click to configure.");
}

void MainContentComponent::toggleMetronome()
{
    metronomeSettings.enabled = !metronomeSettings.enabled;
    applyMetronomeSettings(true);
    setStatus(metronomeSettings.enabled ? "Metronome enabled." : "Metronome disabled.");
}

void MainContentComponent::togglePrecount()
{
    metronomeSettings.precountBars = (metronomeSettings.precountBars + 1) % 3;
    applyMetronomeSettings(true);
    setStatus(metronomeSettings.precountBars == 0
        ? juce::String("Recording precount off.")
        : "Recording precount: " + juce::String(metronomeSettings.precountBars)
            + (metronomeSettings.precountBars == 1 ? " bar." : " bars."));
}

void MainContentComponent::showMetronomeMenu()
{
    juce::PopupMenu menu, presets, meterMenu, gainMenu, busMenu;
    const std::array<const char*, 5> presetNames { "Hi-hat", "Tick (default)", "Beep", "Cowbell", "Pulse" };
    for (int i = 0; i < static_cast<int>(presetNames.size()); ++i)
        presets.addItem(100 + i, presetNames[static_cast<std::size_t>(i)], true,
                        static_cast<int>(metronomeSettings.preset) == i);
    menu.addSubMenu("Click sound", presets);

    const std::array<std::pair<const char*, std::pair<int, int>>, 4> meters {{
        { "4 / 4", { 4, 4 } },
        { "3 / 4", { 3, 4 } },
        { "5 / 4", { 5, 4 } },
        { "6 / 8", { 6, 8 } }
    }};
    for (int i = 0; i < static_cast<int>(meters.size()); ++i)
    {
        const auto [num, denom] = meters[static_cast<std::size_t>(i)].second;
        meterMenu.addItem(200 + i, meters[static_cast<std::size_t>(i)].first, true,
                          metronomeSettings.timeSigNum == num && metronomeSettings.timeSigDenom == denom);
    }
    menu.addSubMenu("Time signature", meterMenu);

    const std::array<float, 7> gains { 12.0f, 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -12.0f };
    for (int i = 0; i < static_cast<int>(gains.size()); ++i)
    {
        const float g = gains[static_cast<std::size_t>(i)];
        const auto label = (g > 0.0f ? "+" : "") + juce::String(g, 0) + " dB" + (g > 0.0f ? " (Soft-Clip)" : g == 0.0f ? " (Unity)" : "");
        gainMenu.addItem(300 + i, label, true, std::abs(metronomeSettings.gainDb - g) < 0.25f);
    }
    menu.addSubMenu("Click gain", gainMenu);

    busMenu.addItem(400, "Master", true, metronomeSettings.previewBus == 0);
    for (int i = 1; i < static_cast<int>(project.buses.size()); ++i)
        busMenu.addItem(400 + i, "Insert " + juce::String(i), true, metronomeSettings.previewBus == i);
    menu.addSubMenu("Preview mixer track", busMenu);
    menu.addSeparator();
    menu.addItem(1, "Audition Beat 1 (+500c)");
    menu.addItem(2, "Audio settings...");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&metronomeButton),
        [safe = SafePointer(this), meters, gains](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice == 1)
            {
                safe->sequencer().triggerMetronomeAudition(true);
                return;
            }
            if (choice == 2)
            {
                safe->showSettings(SettingsPage::audio);
                return;
            }
            if (choice >= 100 && choice < 105)
            {
                safe->metronomeSettings.preset = static_cast<engine::MetronomePreset>(choice - 100);
                safe->applyMetronomeSettings(true);
                safe->sequencer().triggerMetronomeAudition(true);
            }
            else if (choice >= 200 && choice < 204)
            {
                const auto [num, denom] = meters[static_cast<std::size_t>(choice - 200)].second;
                safe->metronomeSettings.timeSigNum = num;
                safe->metronomeSettings.timeSigDenom = denom;
                safe->applyMetronomeSettings(true);
            }
            else if (choice >= 300 && choice < 307)
            {
                safe->metronomeSettings.gainDb = gains[static_cast<std::size_t>(choice - 300)];
                safe->applyMetronomeSettings(true);
            }
            else if (choice >= 400)
            {
                safe->metronomeSettings.previewBus = choice - 400;
                safe->applyMetronomeSettings(true);
            }
        });
}

void MainContentComponent::showPrecountMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Off", true, metronomeSettings.precountBars == 0);
    menu.addItem(2, "1 Bar (-001)", true, metronomeSettings.precountBars == 1);
    menu.addItem(3, "2 Bars (-002)", true, metronomeSettings.precountBars == 2);
    menu.addSeparator();
    menu.addItem(4, "Precount only when recording", true, !metronomeSettings.precountOnPlay);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&precountButton),
        [safe = SafePointer(this)](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice >= 1 && choice <= 3)
                safe->metronomeSettings.precountBars = choice - 1;
            else if (choice == 4)
                safe->metronomeSettings.precountOnPlay = !safe->metronomeSettings.precountOnPlay;
            safe->applyMetronomeSettings(true);
        });
}

void MainContentComponent::showTempoMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Tap tempo... (Ctrl+F5)");
    menu.addSeparator();
    menu.addItem(2, "Reset to 130.0 BPM");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bpm),
        [safe = SafePointer(this)](int choice)
        {
            if (!safe)
                return;
            if (choice == 1)
                safe->showTempoTapper();
            else if (choice == 2)
                safe->applyTappedBpm(130.0);
        });
}

void MainContentComponent::showTempoTapper()
{
    releaseTypingKeys(true);
    if (tempoTapperWindow)
    {
        tempoTapperWindow->component().setCurrentProjectBpm(project.bpm);
        tempoTapperWindow->setVisible(true);
        tempoTapperWindow->toFront(true);
        tempoTapperWindow->component().grabKeyboardFocus();
        return;
    }

    auto window = std::make_unique<TempoTapperWindow>(project.bpm);
    window->setLookAndFeel(&theme);
    window->setBackgroundColour(theme.colours().background);
    window->centreAroundComponent(this, window->getWidth(), window->getHeight());

    auto& comp = window->component();
    comp.onTapFeedback = [safe = SafePointer(this)](bool downbeat)
    {
        if (safe)
            safe->sequencer().triggerMetronomeAudition(downbeat);
    };
    comp.onApplyBpm = [safe = SafePointer(this)](double newBpm)
    {
        if (safe)
            safe->applyTappedBpm(newBpm);
    };
    comp.onSyncPhase = [safe = SafePointer(this)]
    {
        if (safe)
            safe->sequencer().syncMetronomePhase();
    };
    comp.onNudgeChanged = [safe = SafePointer(this)](double factor)
    {
        if (safe)
            safe->sequencer().setTempoNudge(factor);
    };
    window->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
    {
        return safe != nullptr && safe->keyPressed(key);
    };

    tempoTapperWindow = std::move(window);
    tempoTapperWindow->setVisible(true);
    tempoTapperWindow->toFront(true);
    tempoTapperWindow->component().grabKeyboardFocus();
}

void MainContentComponent::applyTappedBpm(double newBpm)
{
    const double clamped = std::clamp(newBpm, 20.0, 999.0);
    for (const auto& clip : project.clips)
        if (clip.isAudio() && toBeats(clip.start) + project.clipBeats(clip) * clamped / project.bpm > toBeats(timelineLimit))
        {
            setStatus("That tempo would extend audio past the Playlist limit.");
            return;
        }
    project.bpm = clamped;
    bpm.setValue(clamped, juce::dontSendNotification);
    playlist.fit();
    publishEdit();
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
    finishRecording();
    rack.cancelInteraction();
    activePattern = index;
    const auto& pattern = project.patterns[static_cast<std::size_t>(index)];
    workingPattern = pattern.data;
    if (stepEntry.isArmed())
        seekStepEntry(0);
    bars.setSelectedId(workingPattern.getBars(), juce::dontSendNotification);
    playlist.patternId = pattern.id;
    selectChannel(selectedChannel);
    rack.repaint();
    playlist.repaint();
    sequencer().publish(project, pattern.id, mixer.soloTracks(), projectEpoch);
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
    if (index != selectedChannel)
        finishRecording();
    selectedChannel = juce::isPositiveAndBelow(index, static_cast<int>(project.channels.size())) ? index : -1;
    audioEngine.getLiveMidi().setTarget(selectedChannel < 0 ? 0 : project.channels[static_cast<std::size_t>(selectedChannel)].id);
    if (const auto tick = stepEntry.position())
        seekStepEntry(*tick);
    rack.selectChannel(selectedChannel);
    refreshRack();
    piano.setChannelIndex(selectedChannel);
    editorsWorkspace.setCaption(Pane::piano, selectedChannel < 0 ? juce::String("Piano Roll")
        : "Piano Roll - " + project.channels[static_cast<std::size_t>(selectedChannel)].name);
    channelPicker.setSelectedItemIndex(selectedChannel, juce::dontSendNotification);
    refreshChannel();
    updateMoveSequenceControl();
    if (editorsWorkspace.isOpen(Pane::piano))
        editorsWorkspace.resized();
}

void MainContentComponent::updateMoveSequenceControl()
{
    const auto& channels = workingPattern.getChannels();
    const bool enabled = channels.size() > 1
        && juce::isPositiveAndBelow(selectedChannel, static_cast<int>(channels.size()))
        && channels[static_cast<std::size_t>(selectedChannel)].hasSequence();
    moveSequenceButton.setEnabled(enabled && rack.getFilter() != ChannelRackComponent::Filter::audio);
    movePianoSequence.setEnabled(enabled);
}

void MainContentComponent::showMoveSequenceMenu(juce::Component& anchor)
{
    if (!anchor.isEnabled() || piano.isEditing())
        return;

    juce::PopupMenu menu;
    const int source = selectedChannel;
    const auto patternId = project.patterns[static_cast<std::size_t>(activePattern)].id;
    for (int index = 0; index < static_cast<int>(project.channels.size()); ++index)
        if (index != source)
            menu.addItem(index + 1, juce::String(index + 1) + ". " + project.channels[static_cast<std::size_t>(index)].name);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), epoch = projectEpoch, patternId, source](int choice)
        {
            if (!safe || choice == 0 || safe->projectEpoch != epoch || safe->selectedChannel != source
                || safe->project.patterns[static_cast<std::size_t>(safe->activePattern)].id != patternId
                || safe->piano.isEditing())
                return;

            const int destination = choice - 1;
            const auto result = safe->workingPattern.moveChannelSequence(source, destination);
            if (result == Pattern::MoveResult::noteLimit)
                safe->setStatus("The destination channel has no room for all these notes.");
            if (result != Pattern::MoveResult::moved)
                return;

            safe->selectChannel(destination);
            safe->publishEdit();
            safe->setStatus("Moved sequence to " + safe->project.channels[static_cast<std::size_t>(destination)].name + ".");
            if (safe->editorsWorkspace.active() == Pane::piano && safe->piano.isShowing())
                safe->piano.grabKeyboardFocus();
        });
}

void MainContentComponent::refreshRouting()
{
    routing.clear(juce::dontSendNotification);
    routing.addItem("Master", 1);
    for (int i = 1; i < static_cast<int>(project.buses.size()); ++i)
        routing.addItem("Insert " + juce::String(i), i + 1);
    if (samplerWindow)
        samplerWindow->editor().updateBusCount(static_cast<int>(project.buses.size()));
}

void MainContentComponent::refreshChannel()
{
    const bool selected = selectedChannel >= 0;
    for (auto* control : std::initializer_list<juce::Component*> { &mute, &gain, &pan, &routing, &relink, &openSamplerButton })
        control->setEnabled(selected);
    if (!selected)
    {
        sampleStatus.setText({}, juce::dontSendNotification);
        openSamplerButton.setEnabled(false);
        return;
    }

    const auto& source = project.channels[static_cast<std::size_t>(selectedChannel)];
    gain.setValue(source.mix.gain, juce::dontSendNotification);
    pan.setValue(source.mix.pan, juce::dontSendNotification);
    mute.setToggleState(source.mix.muted, juce::dontSendNotification);
    routing.setSelectedId(source.destination + 1, juce::dontSendNotification);
    const bool hosted = isHostedInstrument(source.instrument.kind);
    const bool sampler = source.instrument.kind == ProcessorKind::none;
    sampleStatus.setText(hosted && !source.instrument.runtime ? "Instrument unavailable"
                         : sampler && !source.sample ? "Missing sample" : "", juce::dontSendNotification);
    relink.setButtonText(hosted ? "Open instrument" : "Relink");
    relink.setEnabled(hosted || sampler);
    relink.setTooltip(hosted ? "Open the selected instrument" : source.file.getFullPathName());
    openSamplerButton.setEnabled(sampler);
    if (samplerWindow && editingSamplerChannel == source.id && !samplerWindow->editor().isEditing())
    {
        samplerWindow->editor().syncFromChannel(source.name, source.file, source.sample, source.cachedSample,
                                                source.mix, source.destination, static_cast<int>(project.buses.size()),
                                                project.bpm, source.sampler);
        samplerWindow->updateTitle(source.name, source.destination);
    }
}

void MainContentComponent::updateChannelMix()
{
    if (selectedChannel < 0)
        return;
    auto& source = project.channels[static_cast<std::size_t>(selectedChannel)];
    source.mix = { static_cast<float>(gain.getValue()), static_cast<float>(pan.getValue()), mute.getToggleState() };
    source.destination = std::max(0, routing.getSelectedId() - 1);
    if (samplerWindow && editingSamplerChannel == source.id)
    {
        samplerWindow->editor().syncFromChannel(source.name, source.file, source.sample, source.cachedSample,
                                                source.mix, source.destination, static_cast<int>(project.buses.size()),
                                                project.bpm, source.sampler);
        samplerWindow->updateTitle(source.name, source.destination);
    }
    publishEdit(!controlDragging);
}

void MainContentComponent::changePatternLength()
{
    finishRecording();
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
    rack.cancelInteraction();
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

void MainContentComponent::stopSamplerCacheWorker()
{
    ++samplerCacheGeneration;
    samplerCacheWorker.request_stop();
    if (samplerCacheWorker.joinable())
        samplerCacheWorker.join();
}

void MainContentComponent::scheduleSamplerCacheRebuild(int channelId, bool forceAsync)
{
    stopSamplerCacheWorker();

    auto& channels = project.channels;
    const auto found = std::find_if(channels.begin(), channels.end(),
        [channelId](const auto& item) { return item.id == channelId; });
    if (found == channels.end() || !found->sample)
    {
        if (samplerWindow && editingSamplerChannel == channelId)
            samplerWindow->editor().setProcessing(false);
        return;
    }

    const auto rawSample = found->sample;
    const auto settingsCopy = found->sampler;
    const double targetRate = deviceRate();
    const double projBpm = project.bpm;

    const bool rateMismatch = settingsCopy.autoResample && rawSample->sampleRate > 0.0 && targetRate > 0.0
        && std::abs(rawSample->sampleRate - targetRate) > 1.0;
    if (settingsCopy.keepOnDisk || (!rateMismatch && !settingsCopy.hasPrecomputedFx() && !settingsCopy.hasOfflineStretch()))
    {
        found->cachedSample.reset();
        if (samplerWindow && editingSamplerChannel == channelId)
        {
            samplerWindow->editor().setProcessing(false);
            samplerWindow->editor().syncFromChannel(
                found->name, found->file, found->sample, found->cachedSample,
                found->mix, found->destination, static_cast<int>(project.buses.size()),
                project.bpm, found->sampler);
        }
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id, mixer.soloTracks(), projectEpoch);
        playlist.fit();
        playlist.repaint();
        return;
    }

    if (!forceAsync && rawSample->audio.getNumSamples() <= 262'144 && !settingsCopy.hasOfflineStretch())
    {
        found->cachedSample = rebuildPrecomputedCache(*rawSample, settingsCopy, projBpm, targetRate);
        if (samplerWindow && editingSamplerChannel == channelId)
        {
            samplerWindow->editor().setProcessing(false);
            samplerWindow->editor().syncFromChannel(
                found->name, found->file, found->sample, found->cachedSample,
                found->mix, found->destination, static_cast<int>(project.buses.size()),
                project.bpm, found->sampler);
        }
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id, mixer.soloTracks(), projectEpoch);
        playlist.fit();
        playlist.repaint();
        return;
    }

    const auto epoch = projectEpoch;
    const auto generation = samplerCacheGeneration;
    if (samplerWindow && editingSamplerChannel == channelId)
        samplerWindow->editor().setProcessing(true);

    samplerCacheWorker = std::jthread([safe = SafePointer(this), rawSample, settingsCopy, projBpm, targetRate, epoch, generation, channelId](std::stop_token stop)
    {
        auto built = rebuildPrecomputedCache(*rawSample, settingsCopy, projBpm, targetRate, stop);
        if (stop.stop_requested())
            return;

        juce::MessageManager::callAsync([safe, built = std::move(built), epoch, generation, channelId]
        {
            if (!safe || safe->projectEpoch != epoch || safe->samplerCacheGeneration != generation)
                return;

            auto& chs = safe->project.channels;
            const auto chIt = std::find_if(chs.begin(), chs.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (chIt != chs.end())
                chIt->cachedSample = std::move(built);

            if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
            {
                safe->samplerWindow->editor().setProcessing(false);
                if (chIt != chs.end())
                    safe->samplerWindow->editor().syncFromChannel(
                        chIt->name, chIt->file, chIt->sample, chIt->cachedSample,
                        chIt->mix, chIt->destination, static_cast<int>(safe->project.buses.size()),
                        safe->project.bpm, chIt->sampler);
            }
            safe->sequencer().publish(safe->project,
                safe->project.patterns[static_cast<std::size_t>(safe->activePattern)].id,
                safe->mixer.soloTracks(), safe->projectEpoch);
            safe->refreshChannel();
            safe->playlist.fit();
            safe->playlist.repaint();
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
            return !asset.keepInRack && !project.usesAudioSource(asset.id);
        });
        history.commit(project);
    }
    sequencer().publish(project, pattern.id, mixer.soloTracks(), projectEpoch);
    updateMoveSequenceControl();
    refreshRack();
    playlist.fit();
    playlist.repaint();
    updateTitle();
    syncBrowser();
}

void MainContentComponent::updateTitle()
{
    dirty = history.dirty(project);
    const auto name = projectFile == juce::File() ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension();
    projectTitle.setText(name + (dirty ? " *" : ""), juce::dontSendNotification);
}

void MainContentComponent::undo(bool redo)
{
    if (controlDragging || rack.isEditingMix() || mixer.isEditing() || (effectWindow && effectWindow->isEditing())
        || (hexionWindow && hexionWindow->editor().isEditing())
        || (samplerWindow && samplerWindow->editor().isEditing()))
        return;
    if (audioEngine.getAudioRecorder().isRecording())
        stopAudioRecordingSession();
    finishRecording();
    flushMidiControlChanges(true);
    capturePluginState();
    if (!history.canUndo(redo))
        return;
    disarmStepEntry();
    audioEngine.getLiveMidi().reset();

    const auto patternId = project.patterns[static_cast<std::size_t>(activePattern)].id;
    const auto channelId = selectedChannel >= 0 ? project.channels[static_cast<std::size_t>(selectedChannel)].id : 0;
    const auto reopenHexion = hexionWindow ? editingHexionChannel : 0;
    const auto reopenSampler = samplerWindow ? editingSamplerChannel : 0;
    hexionWindow.reset();
    samplerWindow.reset();
    pluginWindow.reset();
    editingPlugin.reset();
    stopSamplerCacheWorker();
    history.restore(project, redo);
    hydrateProcessors();
    for (auto& channel : project.channels)
    {
        if (channel.instrument.runtime)
            channel.instrument.runtime->restoreState(channel.instrument.state);
        if (channel.instrument.kind == ProcessorKind::none && channel.sample)
        {
            if (channel.sample->audio.getNumSamples() <= 262'144 && !channel.sampler.hasOfflineStretch())
                channel.cachedSample = rebuildPrecomputedCache(*channel.sample, channel.sampler, project.bpm, deviceRate());
            else
                channel.cachedSample.reset();
        }
    }
    for (auto& bus : project.buses)
        for (auto& effect : bus.effects)
            if (effect.runtime)
                effect.runtime->restoreState(effect.state);
    ++projectEpoch;
    mixer.invalidateMenus(false);
    playlist.clearSelection();
    refreshProject(patternId, channelId);
    if (reopenHexion != 0)
        for (const auto& channel : project.channels)
            if (channel.id == reopenHexion && channel.instrument.kind == ProcessorKind::hexion)
                openHexion(channel.id, channel.name, channel.instrument.hexionPatch);
    if (reopenSampler != 0)
        for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
            if (project.channels[static_cast<std::size_t>(i)].id == reopenSampler
                && project.channels[static_cast<std::size_t>(i)].instrument.kind == ProcessorKind::none)
            {
                openSampler(i);
                const auto& reopened = project.channels[static_cast<std::size_t>(i)];
                if (reopened.sample && (reopened.sample->audio.getNumSamples() > 262'144 || reopened.sampler.hasOfflineStretch()))
                    scheduleSamplerCacheRebuild(reopened.id, true);
            }
    updateTitle();
    syncBrowser();
}

bool MainContentComponent::keyPressed(const juce::KeyPress& key)
{
    if (dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr)
        return false;
    const auto activePane = editorsWorkspace.active();
    const bool inPiano = activePane == Pane::piano;
    if (inPiano && piano.isEditing())
        return false;
    if (handleMidiKey(key))
        return true;
    if (inPiano && key == juce::KeyPress::escapeKey)
    {
        piano.clearSelection();
        return true;
    }
    const auto shortcut = normaliseShortcut(key);
    auto binding = std::find(keyBindings.begin(), keyBindings.end(), shortcut);
    const auto split = keyBindings.begin() + static_cast<std::size_t>(Shortcut::splitNotes);
    if (typingPiano.getToggleState() && *split == juce::KeyPress('S'))
    {
        if (binding == split)
            return inPiano;
        if (binding == keyBindings.end() && shortcut == juce::KeyPress('S', juce::ModifierKeys::shiftModifier, 0))
            binding = split;
    }
    if (binding == keyBindings.end())
        return false;
    switch (static_cast<Shortcut>(binding - keyBindings.begin()))
    {
        case Shortcut::playlist: showEditor(Pane::playlist); return true;
        case Shortcut::rack: showEditor(Pane::rack); return true;
        case Shortcut::piano: showEditor(Pane::piano); return true;
        case Shortcut::mixer: showEditor(Pane::mixer); return true;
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
            return inPiano || (activePane == Pane::playlist && playlist.deleteSelection());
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
        case Shortcut::midiSettings:
            if (firstMidiCommandPress(key.getKeyCode())) showSettings(SettingsPage::midi);
            return true;
        case Shortcut::typingPiano:
            if (firstMidiCommandPress(key.getKeyCode())) toggleTypingPiano();
            return true;
        case Shortcut::stepEntry:
            if (firstMidiCommandPress(key.getKeyCode())) toggleStepEntry();
            return true;
        case Shortcut::midiMappings:
            if (firstMidiCommandPress(key.getKeyCode())) showMidiMappings();
            return true;
        case Shortcut::metronome:
            if (firstMidiCommandPress(key.getKeyCode())) toggleMetronome();
            return true;
        case Shortcut::precount:
            if (firstMidiCommandPress(key.getKeyCode())) togglePrecount();
            return true;
        case Shortcut::tempoTapper:
            if (firstMidiCommandPress(key.getKeyCode())) showTempoTapper();
            return true;
        case Shortcut::count: break;
    }
    return false;
}

void MainContentComponent::refreshProject(int patternId, int channelId)
{
    resetMidiAssignments();
    const auto pattern = std::find_if(project.patterns.begin(), project.patterns.end(),
                                      [patternId](const auto& item) { return item.id == patternId; });
    activePattern = pattern == project.patterns.end() ? 0 : static_cast<int>(pattern - project.patterns.begin());
    const auto channel = std::find_if(project.channels.begin(), project.channels.end(),
                                      [channelId](const auto& item) { return item.id == channelId; });
    selectedChannel = channel == project.channels.end() ? (project.channels.empty() ? -1 : 0)
                                                       : static_cast<int>(channel - project.channels.begin());
    bpm.setValue(project.bpm, juce::dontSendNotification);
    if (tempoTapperWindow)
        tempoTapperWindow->component().setCurrentProjectBpm(project.bpm);
    channelPicker.clear(juce::dontSendNotification);
    for (const auto& source : project.channels)
        channelPicker.addItem(source.name, channelPicker.getNumItems() + 1);
    refreshRouting();
    refreshPatterns();
    mixer.refresh();
    clearMixerSolo.setEnabled(mixer.soloTracks().any());
    selectPattern(activePattern);
    resized();
}

void MainContentComponent::replaceProject(engine::Project next, const juce::File& file)
{
    finishRecording();
    if (audioEngine.getAudioRecorder().isRecording())
    {
        sequencer().endAudioRecording();
        audioEngine.getAudioRecorder().stopSession({});
    }
    mixer.setRecordingLocked(false);
    recordAudio.setToggleState(false, juce::dontSendNotification);
    disarmStepEntry();
    audioEngine.getLiveMidi().reset();
    sequencer().stop();
    rack.cancelInteraction();
    rack.setFilter(ChannelRackComponent::Filter::all);
    rackFilter.setSelectedId(static_cast<int>(rack.getFilter()), juce::dontSendNotification);
    browser.stopPreview();
    effectWindow.reset();
    hexionWindow.reset();
    samplerWindow.reset();
    stopSamplerCacheWorker();
    if (tempoTapperWindow)
    {
        tempoTapperWindow->setLookAndFeel(nullptr);
        tempoTapperWindow.reset();
    }
    pluginWindow.reset();
    editingPlugin.reset();
    project = std::move(next);
    hydrateProcessors();
    projectFile = file;
    ++projectEpoch;
    mixer.invalidateMenus(true);
    history.reset(project);
    playlist.clearSelection();
    refreshProject(0, 0);
    rackView.setViewPosition(0, 0);
    playlistView.setViewPosition(0, 0);
    pianoView.setViewPosition(0, (127 - rackStepPitch) * PianoRollComponent::rowHeight - 75);
    updateTitle();
    syncBrowser();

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
    finishRecording();
    flushMidiControlChanges(true);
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
    finishRecording();
    flushMidiControlChanges(true);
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
    browser.recordRecentItem({
        "fs:" + file.getFullPathName(),
        file.getFileNameWithoutExtension(),
        NodeKind::projectFile,
        IconType::projectFile,
        {},
        {},
        file,
        { PayloadKind::projectFile, file.getFullPathName() },
        { "Project" },
        juce::Time::getCurrentTime()
    });
    syncBrowser();
    setStatus("Saved " + file.getFileName());
    if (after)
        after();
}

void MainContentComponent::requestQuit()
{
    chooser.reset();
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
