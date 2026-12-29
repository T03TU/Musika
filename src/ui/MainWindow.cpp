// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MainWindow.h"
#include "ChordPresets.h"
#include "PianoRollTransformDialog.h"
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
        case PianoRollComponent::Tool::paint:
            g.fillRoundedRectangle(x + 2, y + 2, 14, 6, 1.5f);
            g.drawLine(x + 9, y + 8, x + 9, y + 16, 2.2f);
            break;
        case PianoRollComponent::Tool::drum:
            g.fillRoundedRectangle(x + 2, y + 4, 6, 4, 1.0f);
            g.fillRoundedRectangle(x + 10, y + 4, 6, 4, 1.0f);
            g.fillRoundedRectangle(x + 2, y + 10, 6, 4, 1.0f);
            g.fillRoundedRectangle(x + 10, y + 10, 6, 4, 1.0f);
            break;
        case PianoRollComponent::Tool::mute:
            g.drawEllipse(x + 2, y + 2, 14, 14, 1.6f);
            g.drawLine(x + 4, y + 14, x + 14, y + 4, 1.6f);
            break;
        case PianoRollComponent::Tool::scrub:
        {
            juce::Path play;
            play.addTriangle(x + 4, y + 3, x + 4, y + 15, x + 15, y + 9);
            g.strokePath(play, juce::PathStrokeType(1.5f));
            break;
        }
        case PianoRollComponent::Tool::zoom:
            g.drawEllipse(x + 2, y + 2, 10, 10, 1.5f);
            g.drawLine(x + 10.5f, y + 10.5f, x + 16, y + 16, 1.8f);
            break;
    }
}

MainContentComponent::MainContentComponent(engine::AudioEngine& engine,
                                           bool deferStartup,
                                           bool skipAudioDeviceReinit)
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
    loadWorkspaceSettings(skipAudioDeviceReinit);
    refreshLoopControls();
    applyMidiScale();
    applyWorkspaceTheme();
    pluginWindowHost.setWorkspaceBoundsProvider([this] { return pluginWorkspaceScreenBounds(); });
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
        &topRibbon, &browser, &librarySplitter, &editorsWorkspace,
        &midiActivity,
        &channelPicker, &routing, &mute, &gain, &pan, &relink, &openSamplerButton, &sampleStatus, &status,
        &cancelExport, &inspectorTitle, &outputStatus, &routingTitle })
        addAndMakeVisible(*component);

    audioMonitor.onModeChanged = [this](AudioMonitorComponent::Mode mode)
    {
        ribbonPrefs.monitorMode = mode;
        topRibbon.setPreferences(ribbonPrefs);
        saveWorkspaceSettings();
    };
    topRibbon.onPreferencesChanged = [this](const RibbonPreferences& updated)
    {
        ribbonPrefs = updated;
        audioMonitor.setMode(ribbonPrefs.monitorMode);
        resized();
        saveWorkspaceSettings();
    };
    topRibbon.onLayoutHeightChanged = [this] { resized(); };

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
            if (sequencer().isPlaying())
            {
                sequencer().stop();
                updateTransport();
                return;
            }
            if (recordAudio.getToggleState() && !audioEngine.getAudioRecorder().isRecording())
            {
                startAudioRecordingSession();
                if (!audioEngine.getAudioRecorder().isRecording())
                    return;
            }
            sequencer().togglePlay();
            updateTransport();
        }
    };
    stopButton.setTooltip("Stop (double-click to reset to 1:1)");
    stopButton.onClick = [this]
    {
        finishRecording();
        if (audioEngine.getAudioRecorder().isRecording())
            stopAudioRecordingSession();
        audioEngine.getLiveMidi().reset();
        if (stepEntry.isArmed())
            seekStepEntry(0);
        const double now = juce::Time::getMillisecondCounterHiRes();
        const bool isDoubleClick = (now - lastStopClickMs) <= static_cast<double>(juce::MouseEvent::getDoubleClickTimeout());
        lastStopClickMs = now;
        if (isDoubleClick || !sequencer().isPlaying())
            sequencer().resetToStartOfProject();
        else
            sequencer().stop();
        browser.stopPreview();
        updateTransport();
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
    loopButton.onClick = [this]
    {
        const bool next = !sequencer().isLoopEnabled();
        sequencer().setLoopEnabled(next);
        playlist.loopEnabled = next;
        playlist.repaint();
        refreshLoopControls();
        saveWorkspaceSettings();
        setStatus(next ? "Loop enabled." : "Loop disabled.");
    };
    autoScrollButton.onClick = [this]
    {
        if (autoScrollMode == AutoScrollMode::off)
            autoScrollMode = (lastActiveAutoScrollMode == AutoScrollMode::off)
                ? AutoScrollMode::page : lastActiveAutoScrollMode;
        else
            autoScrollMode = AutoScrollMode::off;
        refreshLoopControls();
        saveWorkspaceSettings();
        setStatus(autoScrollMode == AutoScrollMode::off ? "Auto-scroll disabled."
                  : autoScrollMode == AutoScrollMode::continuous ? "Auto-scroll: Continuous follow."
                  : "Auto-scroll: Page turn.");
    };
    autoScrollRightClick.onPopup = [this] { showAutoScrollMenu(); };
    autoScrollButton.addMouseListener(&autoScrollRightClick, false);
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
    bpm.setTooltip("Project tempo (BPM). Drag or double-click to edit, right-click for Tempo Tapper (Ctrl+F5) or Automation.");
    const auto attachInspectorAuto = [this](RightClickListener& listener, juce::Component& comp,
                                            bool nested, int paramIdx, const juce::String& label)
    {
        listener.onPopup = [this, &comp, paramIdx, label]
        {
            if (selectedChannel < 0 || selectedChannel >= static_cast<int>(project.channels.size()))
                return;
            const auto& ch = project.channels[static_cast<std::size_t>(selectedChannel)];
            if (ch.isAutomation())
                return;
            const AutomationTarget target { AutomationDomain::channel, ch.id, -1, paramIdx, -1, ch.name + ": " + label };
            showTargetAutomationMenu(*this, comp, target,
                [this](const AutomationTarget& t) { createAutomationClipForTarget(t); },
                [this](int autoId, const AutomationTarget& t) { linkTargetToAutomationClip(autoId, t); },
                [this] { return listAutomationClipSummaries(); });
        };
        comp.addMouseListener(&listener, nested);
    };
    attachInspectorAuto(gainRightClick, gain, true, AutomationParam::chGain, "Volume");
    attachInspectorAuto(panRightClick, pan, true, AutomationParam::chPan, "Pan");
    attachInspectorAuto(muteRightClick, mute, false, AutomationParam::chMute, "Mute");
    audioButton.onClick = [this] { showSettings(SettingsPage::audio); };
    typingPiano.onClick = [this] { toggleTypingPiano(); };
    typingOptions.onClick = [this] { showTypingOptions(); };
    recordNotes.onClick = [this] { toggleRecording(); };
    midiMappings.onClick = [this] { showMidiMappings(); };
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
        if (!controlDragging)
            playlist.fit();
        publishEdit(!controlDragging, controlDragging ? EditKind::liveParam : EditKind::full);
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
    rackFilter.addItem("Automation", static_cast<int>(ChannelRackComponent::Filter::automation));
    rackFilter.setSelectedId(static_cast<int>(rack.getFilter()), juce::dontSendNotification);
    rackFilter.onChange = [this] { setRackFilter(static_cast<ChannelRackComponent::Filter>(rackFilter.getSelectedId())); };

    playlistClipFocus.setTitle("Clip focus");
    playlistClipFocus.setTooltip("Foreground clip layer for overlapping Playlist clips");
    playlistClipFocus.addItem("Audio", static_cast<int>(PlaylistComponent::ClipFocus::audio) + 1);
    playlistClipFocus.addItem("Automation", static_cast<int>(PlaylistComponent::ClipFocus::automation) + 1);
    playlistClipFocus.addItem("Pattern", static_cast<int>(PlaylistComponent::ClipFocus::pattern) + 1);
    playlistClipFocus.setSelectedId(static_cast<int>(playlist.getClipFocus()) + 1, juce::dontSendNotification);
    playlistClipFocus.onChange = [this]
    {
        const int idx = playlistClipFocus.getSelectedId() - 1;
        if (idx >= 0 && idx <= static_cast<int>(PlaylistComponent::ClipFocus::pattern))
            playlist.setClipFocus(static_cast<PlaylistComponent::ClipFocus>(idx));
    };
    playlistStepMode.setClickingTogglesState(true);
    playlistStepMode.setTooltip("Step-draw automation points in the Playlist");
    playlistStepMode.onClick = [this] { playlist.stepMode = playlistStepMode.getToggleState(); };
    playlistSlideMode.setClickingTogglesState(true);
    playlistSlideMode.setTooltip("Slide subsequent automation points when dragging");
    playlistSlideMode.onClick = [this] { playlist.slideMode = playlistSlideMode.getToggleState(); };
    playlistToolsButton.setTooltip("Playlist Tools & Last tweaked VST3 parameter automation");
    playlistToolsButton.onClick = [this] { showPlaylistToolsMenu(); };
    addRackAudio.onClick = [this] { chooseRackAudio(); };
    addRackAudio.setTooltip("Add audio to the Channel Rack (playable in Piano Roll)");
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
    pianoChannelPicker.setTitle("Piano Roll channel");
    pianoChannelPicker.setTooltip("Switch channel in Piano Roll");
    pianoChannelPicker.setTextWhenNothingSelected("No channel");
    pianoChannelPicker.onChange = [this]
    {
        if (!piano.isEditing())
            selectChannel(pianoChannelPicker.getSelectedItemIndex());
        if (piano.isShowing())
            piano.grabKeyboardFocus();
    };
    newPattern.onClick = [this] { createPattern(false); };
    duplicate.onClick = [this] { createPattern(true); };
    rename.onClick = [this] { renamePattern(); };
    deletePatternButton.setTooltip("Delete the active pattern");
    deletePatternButton.onClick = [this]
    {
        if (juce::isPositiveAndBelow(activePattern, static_cast<int>(project.patterns.size())))
            deletePattern(project.patterns[static_cast<std::size_t>(activePattern)].id);
    };
    addInstrumentButton.onClick = [this] { showInstruments(addInstrumentButton); };
    moveSequenceButton.onClick = [this] { showMoveSequenceMenu(moveSequenceButton); };
    moveSequenceButton.setTooltip("Move this channel's notes and steps in the active pattern to another channel.");
    relink.onClick = [this]
    {
        if (selectedChannel < 0)
            return;
        const auto& ch = project.channels[static_cast<std::size_t>(selectedChannel)];
        if (ch.isAutomation())
            openAutomationEditor(ch.id);
        else if (isHostedInstrument(ch.instrument.kind))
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
    splitNotes.setTooltip("Split / Slice notes (C). Click a note or drag a slice line across notes.");

    piano.onAuditionNote = [this](int pitch, float vel)
    {
        if (juce::isPositiveAndBelow(selectedChannel, static_cast<int>(project.channels.size())))
        {
            const int chId = project.channels[static_cast<std::size_t>(selectedChannel)].id;
            audioEngine.getLiveMidi().preview(chId, pitch, std::clamp(juce::roundToInt(vel * 127.0f), 1, 127));
        }
    };
    piano.onSwitchChannel = [this](int channelIndex) { selectChannel(channelIndex); };

    pianoNoteMenuButton.setTooltip("Additional drawing tools (Paint, Drum, Mute, Scrub, Zoom), Slide/Porta flags, and Color Groups 1-16.");
    pianoNoteMenuButton.onClick = [this, setTool]
    {
        juce::PopupMenu menu;
        menu.addSectionHeader("Tools");
        menu.addItem(1, "Paint (B)", true, piano.getTool() == PianoRollComponent::Tool::paint);
        menu.addItem(2, "Drum Paint (Shift+B)", true, piano.getTool() == PianoRollComponent::Tool::drum);
        menu.addItem(3, "Mute (T)", true, piano.getTool() == PianoRollComponent::Tool::mute);
        menu.addItem(4, "Scrub (Y)", true, piano.getTool() == PianoRollComponent::Tool::scrub);
        menu.addItem(5, "Zoom (Z)", true, piano.getTool() == PianoRollComponent::Tool::zoom);
        menu.addSeparator();
        menu.addSectionHeader("Note Articulation");
        menu.addItem(10, "Slide Mode (S)", true, piano.slideMode);
        menu.addItem(11, "Portamento Mode (O)", true, piano.portaMode);
        juce::PopupMenu colorMenu;
        for (int c = 0; c < 16; ++c)
            colorMenu.addItem(100 + c, "Channel " + juce::String(c + 1), true, piano.activeColorGroup == c);
        menu.addSubMenu("Color Group (Ch " + juce::String(piano.activeColorGroup + 1) + ")", colorMenu);

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pianoNoteMenuButton),
                           [safe = SafePointer(this), setTool](int result)
        {
            if (!safe || result <= 0)
                return;
            if (result == 1) setTool(PianoRollComponent::Tool::paint);
            else if (result == 2) setTool(PianoRollComponent::Tool::drum);
            else if (result == 3) setTool(PianoRollComponent::Tool::mute);
            else if (result == 4) setTool(PianoRollComponent::Tool::scrub);
            else if (result == 5) setTool(PianoRollComponent::Tool::zoom);
            else if (result == 10) safe->piano.setSlideMode(!safe->piano.slideMode);
            else if (result == 11) safe->piano.setPortaMode(!safe->piano.portaMode);
            else if (result >= 100 && result < 116)
                safe->piano.setColorGroup(static_cast<std::uint8_t>(result - 100));
        });
    };

    pianoViewMenuButton.setTooltip("Grid overlays (Ghost Channels, Scale Lock) and per-note Control Lane selector.");
    pianoViewMenuButton.onClick = [this]
    {
        const bool canPan = selectedChannel < 0
            || project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind != engine::ProcessorKind::vst3;
        juce::PopupMenu menu;
        menu.addSectionHeader("Grid Overlays");
        menu.addItem(1, "Ghost Channels (Alt+V)", true, piano.ghostChannels);
        menu.addItem(2, "Scale Lock", true, piano.scaleLock);
        menu.addSeparator();
        menu.addSectionHeader("Control Lane");
        menu.addItem(10, "Show Control Lane", true, noteControlsExpanded);
        menu.addItem(20, "Velocity", true, noteControlsExpanded && activeNoteControl == PianoRollComponent::NoteControl::velocity);
        menu.addItem(21, "Note Pan", canPan, noteControlsExpanded && canPan && activeNoteControl == PianoRollComponent::NoteControl::pan);
        menu.addItem(22, "Release", true, noteControlsExpanded && activeNoteControl == PianoRollComponent::NoteControl::release);
        menu.addItem(23, "Mod X (Cutoff)", true, noteControlsExpanded && activeNoteControl == PianoRollComponent::NoteControl::modX);
        menu.addItem(24, "Mod Y (Resonance)", true, noteControlsExpanded && activeNoteControl == PianoRollComponent::NoteControl::modY);
        menu.addItem(25, "Fine Pitch", true, noteControlsExpanded && activeNoteControl == PianoRollComponent::NoteControl::finePitch);

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pianoViewMenuButton),
                           [safe = SafePointer(this)](int result)
        {
            if (!safe || result <= 0)
                return;
            if (result == 1) safe->piano.setGhostChannels(!safe->piano.ghostChannels);
            else if (result == 2) safe->piano.setScaleLock(!safe->piano.scaleLock);
            else if (result == 10)
            {
                safe->noteControlsExpanded = !safe->noteControlsExpanded;
                safe->resized();
                safe->saveWorkspaceSettings();
            }
            else if (result >= 20 && result <= 25)
            {
                constexpr std::array<PianoRollComponent::NoteControl, 6> lanes {{
                    PianoRollComponent::NoteControl::velocity,
                    PianoRollComponent::NoteControl::pan,
                    PianoRollComponent::NoteControl::release,
                    PianoRollComponent::NoteControl::modX,
                    PianoRollComponent::NoteControl::modY,
                    PianoRollComponent::NoteControl::finePitch
                }};
                safe->noteControlsExpanded = true;
                safe->activeNoteControl = lanes[static_cast<std::size_t>(result - 20)];
                safe->resized();
                safe->saveWorkspaceSettings();
            }
        });
    };

    pianoInsertMenuButton.setTooltip("Step Entry controls and Chord Stamp presets.");
    pianoInsertMenuButton.onClick = [this, setTool]
    {
        juce::PopupMenu menu;
        menu.addSectionHeader("Step Entry");
        menu.addItem(1, stepEntry.isArmed() ? "Disarm Step Entry" : "Arm Step Entry", true, stepEntry.isArmed());
        menu.addItem(2, "Step Back (Numpad /)", stepEntry.isArmed());
        menu.addItem(3, "Step Forward / Tie (Numpad *)", stepEntry.isArmed());
        menu.addSeparator();
        juce::PopupMenu chordMenu;
        for (int i = 0; i < static_cast<int>(chords::presets.size()); ++i)
            chordMenu.addItem(100 + i, chords::presets[static_cast<std::size_t>(i)].name, true, piano.getChordPreset() == i);
        menu.addSubMenu("Chord Stamp (" + juce::String(chords::presets[static_cast<std::size_t>(piano.getChordPreset())].name) + ")", chordMenu);

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pianoInsertMenuButton),
                           [safe = SafePointer(this), setTool](int result)
        {
            if (!safe || result <= 0)
                return;
            if (result == 1) safe->toggleStepEntry();
            else if (result == 2) safe->navigateStepEntry(false);
            else if (result == 3) safe->navigateStepEntry(true);
            else if (result >= 100 && result < 100 + static_cast<int>(chords::presets.size()))
            {
                safe->piano.setChordPreset(result - 100);
                setTool(PianoRollComponent::Tool::draw);
            }
        });
    };

    pianoScoreMenuButton.setTooltip("Selection actions, algorithmic score transformers, and channel routing.");
    pianoScoreMenuButton.onClick = [this]
    {
        const bool hasSelection = piano.selectionSize() > 0;
        const auto& channels = workingPattern.getChannels();
        const bool canMoveSeq = channels.size() > 1
            && juce::isPositiveAndBelow(selectedChannel, static_cast<int>(channels.size()))
            && channels[static_cast<std::size_t>(selectedChannel)].hasSequence();

        juce::PopupMenu menu;
        menu.addSectionHeader("Selection");
        menu.addItem(1, "Duplicate", hasSelection);
        menu.addItem(2, "Delete", hasSelection);
        menu.addItem(3, "Select All");
        menu.addSeparator();
        menu.addSectionHeader("Algorithmic Tools");
        menu.addItem(10, "Quick Quantize");
        menu.addItem(11, "Arpeggiator");
        menu.addItem(12, "Strumizer");
        menu.addItem(13, "Chopper");
        menu.addItem(14, "Randomizer");
        menu.addItem(18, "Humanize");
        menu.addItem(15, "Flip Vertical");
        menu.addItem(16, "Legato");
        menu.addItem(17, "Limit to Scale");
        menu.addSeparator();
        menu.addSectionHeader("Channel");
        menu.addItem(20, "+ Add Instrument...");
        menu.addItem(21, "Move Sequence...", canMoveSeq);
        menu.addItem(22, "MIDI Mappings...");

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pianoScoreMenuButton),
                           [safe = SafePointer(this)](int result)
        {
            if (!safe || result <= 0)
                return;
            using T = PianoRollComponent::Transform;
            if (result == 1) safe->piano.duplicateSelected();
            else if (result == 2) safe->piano.deleteSelected();
            else if (result == 3) safe->piano.selectAll();
            else if (result >= 10 && result <= 18)
            {
                constexpr std::array<T, 9> kinds {{
                    T::quantize, T::arpeggiate, T::strumize, T::chop,
                    T::randomize, T::flipVertical, T::legato, T::limitToScale,
                    T::humanize
                }};
                showPianoRollTransformDialog(safe->piano, kinds[static_cast<std::size_t>(result - 10)],
                                             &safe->pianoScoreMenuButton);
            }
            else if (result == 20) safe->showInstruments(safe->pianoScoreMenuButton);
            else if (result == 21) safe->showMoveSequenceMenu(safe->pianoScoreMenuButton);
            else if (result == 22) safe->showMidiMappings();
            safe->piano.grabKeyboardFocus();
        });
    };

    piano.onSelectionChanged = [this] { updatePianoControls(); };
    piano.onStatus = [this](const juce::String& message) { setStatus(message); };
    updatePianoControls();

    rack.onChannelSelected = [this](int channel) { selectChannel(channel); };
    rack.onOpenSampler = [this](int channel) { openSampler(channel); };
    rack.onOpenAudioSampler = [this](int assetId) { openAudioAssetInSampler(assetId); };
    rack.onOpenAutomationEditor = [this](int channelId) { openAutomationEditor(channelId); };
    rack.onPlaceAutomation = [this](int channelId)
    {
        const auto* ch = project.findAutomationChannel(channelId);
        if (ch == nullptr)
            return;
        const Tick len = std::max<Tick>(1, ch->automation->lengthTicks);
        const int lane = findAvailableAutomationLane(0, len);
        placeAutomationClipOnPlaylist(channelId, lane, 0);
        setPlaylistClipFocus(PlaylistComponent::ClipFocus::automation);
        showEditor(Pane::playlist);
        playlist.selectAutomationClip(channelId);
    };
    rack.onDeleteAutomation = [this](int channelId) { removeChannelById(channelId); };
    rack.onRemoveChannel = [this](int channelId) { removeChannelById(channelId); };
    rack.onDuplicateChannel = [this](int channelId) { duplicateChannelById(channelId); };
    rack.onReplaceChannel = [this](int channelId, const juce::String& payload) { replaceChannelById(channelId, payload); };
    rack.onOpenInstrument = [this](int channelId) { openInstrumentById(channelId); };
    rack.onCustomizeChannel = [this](int channelId, const juce::String& name, std::uint32_t colourArgb, std::uint16_t iconId)
    {
        customizeChannelById(channelId, name, colourArgb, iconId);
    };
    rack.onChannelDestinationChanged = [this](int chIdx, int newBus)
    {
        if (!juce::isPositiveAndBelow(chIdx, static_cast<int>(project.channels.size())))
            return;
        project.setChannelDestination(chIdx, newBus);
        const auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
        if (samplerWindow && editingSamplerChannel == ch.id)
        {
            samplerWindow->editor().syncFromChannel(ch.name, ch.file, ch.sample, ch.cachedSample,
                                                    ch.mix, ch.destination, static_cast<int>(project.buses.size()),
                                                    project.bpm, ch.sampler);
            samplerWindow->updateTitle(ch.name, ch.destination, project.busDisplayName(ch.destination));
        }
        mixer.refresh();
        refreshRouting();
        refreshChannel();
        publishEdit(true);
    };
    rack.listReplaceableInstruments = [this] { return listReplaceableInstruments(); };
    rack.onCreateAutomationClip = [this](const AutomationTarget& target) { createAutomationClipForTarget(target); };
    rack.onLinkToAutomationClip = [this](int autoId, const AutomationTarget& target) { linkTargetToAutomationClip(autoId, target); };
    rack.listAutomationClips = [this] { return listAutomationClipSummaries(); };
    rack.queryAutomatedValue = [this](const AutomationTarget& target) { return sequencer().getAutomatedTargetValue(target); };
    rack.queryChannelActivity = [this](int ch) { return sequencer().channelMeter(ch); };
    rack.onSoloChannel = [this](int)
    {
        refreshChannel();
        playlist.repaint();
        publishEdit(true, EditKind::full);
    };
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
        if (!commit && juce::isPositiveAndBelow(channel, static_cast<int>(project.channels.size())))
        {
            const auto& m = project.channels[static_cast<std::size_t>(channel)].mix;
            sequencer().setLiveChannelMix(channel, m.gain, m.pan, m.muted);
            publishEdit(false, EditKind::liveMix);
            return;
        }
        publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
    };
    rack.onCopyChannelPattern = [this](int ch)
    {
        selectChannel(ch);
        copySelectedRackRow();
    };
    rack.onPasteChannelPattern = [this](int ch)
    {
        selectChannel(ch);
        pasteToSelectedRackRow();
    };
    rack.canPasteChannelPattern = [this] { return rackRowClipboard.has_value(); };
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
    playlist.queryLaneActivity = [this](int lane) { return sequencer().laneMeter(lane); };
    mixer.onLiveMixEdit = [this] { publishEdit(false, EditKind::liveMix); };
    mixer.onEdit = [this](bool commit) { publishEdit(commit, commit ? EditKind::full : EditKind::liveParam); };
    mixer.onCreateAutomationClip = [this](const AutomationTarget& target) { createAutomationClipForTarget(target); };
    mixer.onLinkToAutomationClip = [this](int autoId, const AutomationTarget& target) { linkTargetToAutomationClip(autoId, target); };
    mixer.listAutomationClips = [this] { return listAutomationClipSummaries(); };
    mixer.queryAutomatedValue = [this](const AutomationTarget& target) { return sequencer().getAutomatedTargetValue(target); };
    mixer.onSoloChange = [this]
    {
        clearMixerSolo.setEnabled(mixer.soloTracks().any());
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id, mixer.soloTracks(), projectEpoch);
    };
    mixer.onBusNameChanged = [this]
    {
        refreshRouting();
        refreshRack();
        if (samplerWindow && editingSamplerChannel > 0)
            if (const auto* ch = project.findChannel(editingSamplerChannel))
                samplerWindow->updateTitle(ch->name, ch->destination, project.busDisplayName(ch->destination));
    };
    clearMixerSolo.onClick = [this] { mixer.clearSolo(); };
    clearMixerSolo.setEnabled(false);
    mixer.onStatus = playlist.onStatus = [this](const juce::String& message) { setStatus(message); };
    rack.onImport = rack.onImportAudio = browser.onAddSample = [this](const juce::File& file) { importSample(file); };
    browser.onAddAudioSource = [this](const juce::File& file) { importAudio(file); };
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
    browser.onDeletePattern = [this](int patternId) { deletePattern(patternId); };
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
    browser.onCreateAutomationClip = [this](const AutomationTarget& target) { createAutomationClipForTarget(target); };
    browser.onLinkToAutomationClip = [this](int autoId, const AutomationTarget& target) { linkTargetToAutomationClip(autoId, target); };
    browser.listAutomationClips = [this] { return listAutomationClipSummaries(); };
    browser.onOpenAutomationEditor = [this](int channelId) { openAutomationEditor(channelId); };
    browser.getFileSettings = [this] { return fileSettings; };
    browser.onOpenInExternalEditor = [this](const juce::File& file, std::optional<storage::ExternalToolSlot> tool)
    {
        openFileInExternalEditor(file, std::move(tool));
    };
    playlist.onOpenInExternalEditor = [this](const juce::File& file)
    {
        openFileInExternalEditor(file);
    };
    browser.onDeleteInitializedControl = [this](const AutomationTarget& target)
    {
        if (project.removeInitializedControl(target))
        {
            publishEdit(true);
            repaintAllAutomationIndicators();
            setStatus("Removed initialized control: " + target.displayName);
        }
    };
    browser.onClearInitializedControls = [this]
    {
        if (!project.initializedControls.empty())
        {
            project.initializedControls.clear();
            publishEdit(true);
            repaintAllAutomationIndicators();
            setStatus("Cleared all initialized controls.");
        }
    };
    rack.onRemoveAudio = [this](int id)
    {
        if (project.removeUnusedAudioSource(id))
            publishEdit();
    };
    playlist.onImport = [this](const juce::File& file, int lane, Tick tick) { importAudio(file, AudioPlacement { lane, tick }); };
    playlist.onPlaceAudio = [this](int id, int lane, Tick tick) { placeRackAudio(id, lane, tick); };
    playlist.onPlacePattern = [this](int patId, int lane, Tick tick) { placePatternClip(patId, lane, tick); };
    playlist.onPlaceAutomation = [this](int channelId, int lane, Tick tick) { placeAutomationClipOnPlaylist(channelId, lane, tick); };
    playlist.onOpenAutomationEditor = [this](int channelId) { openAutomationEditor(channelId); };
    playlist.onAutomateAudioClip = [this](int clipId, int paramIndex)
    {
        const auto it = std::find_if(project.clips.begin(), project.clips.end(),
            [clipId](const Clip& c) { return c.id == clipId && c.isAudio(); });
        if (it == project.clips.end())
            return;
        const auto* asset = project.findAsset(it->assetId);
        const juce::String name = asset != nullptr ? asset->file.getFileName() : ("Audio Clip " + juce::String(clipId));
        const juce::String paramName = paramIndex == AutomationParam::acPan ? "Pan" : "Volume";
        createAutomationClipForTarget({ AutomationDomain::audioClip, clipId, -1, paramIndex, -1, name + ": " + paramName });
    };
    rack.onRelinkAudio = playlist.onRelink = [this](int assetId) { relinkAudio(assetId); };
    playlist.onOpenAudioSampler = [this](int assetId) { openAudioAssetInSampler(assetId); };
    playlist.onOpenPattern = [this](int patId)
    {
        if (piano.isEditing())
            return;
        for (int i = 0; i < static_cast<int>(project.patterns.size()); ++i)
        {
            if (project.patterns[static_cast<std::size_t>(i)].id == patId)
            {
                selectPattern(i);
                refreshPatterns();
                showEditor(Pane::rack);
                return;
            }
        }
    };
    playlist.onSeek = [this](double beat)
    {
        finishRecording();
        sequencer().seek(beat, true);
        updateTransport();
    };
    playlist.onTimeSelectionChanged = [this](std::optional<std::pair<Tick, Tick>> sel)
    {
        syncSequencerLoopRange();
        if (sel.has_value() && sel->second > sel->first)
        {
            const double startBeat = toBeats(sel->first);
            if (sequencer().isSongMode())
                sequencer().seek(startBeat, true);
            else if (startBeat < toBeats(workingPattern.length()))
                sequencer().seek(startBeat, false);
            updateTransport();
            const int startBar = static_cast<int>(std::floor(startBeat / 4.0)) + 1;
            const int endBar = static_cast<int>(std::ceil(toBeats(sel->second) / 4.0)) + 1;
            setStatus("Loop range set: Bar " + juce::String(startBar)
                      + " " + juce::String::charToString(0x2013) + " Bar "
                      + juce::String(endBar) + " (Ctrl+D to clear).");
        }
        else
        {
            setStatus("Loop range cleared.");
        }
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
    for (const int presetBars : { 1, 2, 4, 8, 16, 32, 64 })
        bars.addItem(juce::String(presetBars) + (presetBars == 1 ? " bar" : " bars"), presetBars);
    bars.setEditableText(true);
    bars.setTitle("Pattern length");
    bars.setTooltip("Pattern length in bars (select or type any bar count)");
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
    piano.onZoomChanged = [this] { pianoRuler.repaint(); noteLane.repaint(); };
    playlist.onZoomChanged = [] {};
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
    if (!deferStartup)
    {
        runStartupPluginCatalog();
        directoryManager.loadConfig(libraryConfig());
        directoryManager.rescanAll();
        runStartupWorkspaceUi();
        runStartupRoutingAndMidi();
    }
}

void MainContentComponent::runStartupPluginCatalog()
{
    pluginManager.loadKnownPlugins(pluginCatalog());
}

void MainContentComponent::startStartupLibraryScan(std::function<void()> onDone)
{
    cancelStartupWorkers();
    const auto cfgFile = libraryConfig();
    directoryManager.loadConfig(cfgFile);
    startupScanWorker = std::jthread([this, safe = SafePointer(this), onDone = std::move(onDone)](std::stop_token token) mutable
    {
        if (!token.stop_requested())
            directoryManager.rescanAll();
        if (token.stop_requested())
            return;
        juce::MessageManager::callAsync([safe, onDone = std::move(onDone)]() mutable
        {
            if (safe != nullptr && onDone)
                onDone();
        });
    });
}

void MainContentComponent::cancelStartupWorkers()
{
    startupScanWorker.request_stop();
    if (startupScanWorker.joinable())
        startupScanWorker.join();
}

void MainContentComponent::runStartupWorkspaceUi()
{
    if (startupWorkspaceReady)
        return;
    startupWorkspaceReady = true;
    browser.loadBrowserState(browserStateFile());
    syncBrowser();
    setupWorkspace();
    setSize(1300, 800);
    replaceProject({});
    sequencer().setSongMode(true);
    updateWorkspaceNavigation();
}

void MainContentComponent::runStartupRoutingAndMidi()
{
    if (startupRoutingReady)
        return;
    startupRoutingReady = true;
    audioEngine.getDeviceManager().addChangeListener(this);
    mixer.setAvailableInputs(audioEngine.getAvailableInputChannels());
    mixer.setSampleRate(deviceRate());
    juce::Desktop::getInstance().addFocusChangeListener(this);
    launchStartupExternalTools();
    startTimerHz(30);
}

MainContentComponent::~MainContentComponent()
{
    stopTimer();
    cancelStartupWorkers();
    metronomeButton.removeMouseListener(&metronomeRightClick);
    precountButton.removeMouseListener(&precountRightClick);
    autoScrollButton.removeMouseListener(&autoScrollRightClick);
    bpm.removeMouseListener(&bpmRightClick);
    gain.removeMouseListener(&gainRightClick);
    pan.removeMouseListener(&panRightClick);
    mute.removeMouseListener(&muteRightClick);
    chooser.reset();
    browser.stopPreview();
    if (startupRoutingReady)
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
    if (auto* window = aboutWindow.getComponent())
    {
        window->setContentOwned(nullptr, false);
        window->setLookAndFeel(nullptr);
        window->exitModalState(0);
    }
    if (startupRoutingReady)
        juce::Desktop::getInstance().removeFocusChangeListener(this);
    audioEngine.getLiveMidi().reset();
    automationWindow.reset();
    effectWindow.reset();
    hexionWindow.reset();
    octaformWindow.reset();
    kinetikWindow.reset();
    samplerWindow.reset();
    stopSamplerCacheWorker();
    if (tempoTapperWindow)
    {
        tempoTapperWindow->setLookAndFeel(nullptr);
        tempoTapperWindow.reset();
    }
    pluginWindow.reset();
    editingPlugin.reset();
    pluginWindowHost.setOwnerWindow(nullptr);
    backupWorker.request_stop();
    if (backupWorker.joinable())
        backupWorker.join();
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
    browser.syncDawState({
        &project,
        &history,
        &pluginManager,
        &globalMidiLinks,
        projectFile,
        storage::BackupStore::resolveDirectory(fileSettings, projectFile),
        storage::BackupStore::projectNameFor(projectFile)
    });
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
    const auto userProjects = fileSettings.resolvedUserDataFolder().getChildFile("Projects");
    if (userProjects.isDirectory())
        return userProjects;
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
    const bool lightTheme = palette.background.getPerceivedBrightness() > 0.5f;
    const auto badge = lightTheme
        ? palette.panel.interpolatedWith(palette.canvas, 0.55f)
        : palette.panel.interpolatedWith(palette.raised, 0.65f);
    auto accent = palette.accent;
    const auto badgeBrightness = badge.getPerceivedBrightness();
    const auto accentBrightness = accent.getPerceivedBrightness();
    if (lightTheme)
    {
        const auto maxBrightness = std::max(0.05f, badgeBrightness - 0.30f);
        if (accentBrightness > maxBrightness && accentBrightness > 0.001f)
            accent = accent.interpolatedWith(juce::Colours::black, (accentBrightness - maxBrightness) / accentBrightness);
    }
    else
    {
        const auto minBrightness = std::min(0.95f, badgeBrightness + 0.35f);
        if (accentBrightness < minBrightness && accentBrightness < 0.999f)
            accent = accent.interpolatedWith(juce::Colours::white, (minBrightness - accentBrightness) / (1.0f - accentBrightness));
    }

    const auto highlight = accent.interpolatedWith(palette.text, lightTheme ? 0.35f : 0.55f);
    juce::ColourGradient shades(palette.panel, 0.0f, 0.0f, highlight, 1.0f, 0.0f, false);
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

void MainContentComponent::updateAutoHideRibbonState()
{
    if (ribbonPrefs.displayMode != RibbonDisplayMode::AutoHide)
        return;

    const auto mouseScreen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt();
    const auto localPos = getLocalPoint(nullptr, mouseScreen);
    const bool overHotZone = getLocalBounds().removeFromTop(
        topRibbon.isAutoHideExpanded() ? topRibbon.preferredHeight() + 8
                                       : TopRibbonComponent::autoHideStripHeight + 6).contains(localPos);
    const bool interacting = topRibbon.isMouseOver(true) || topRibbon.isDragActive()
        || (juce::Component::getCurrentlyModalComponent() != nullptr);

    if (overHotZone || interacting)
    {
        autoHideCollapseTicks = 0;
        if (!topRibbon.isAutoHideExpanded())
        {
            topRibbon.setAutoHideExpanded(true);
            resized();
        }
    }
    else if (topRibbon.isAutoHideExpanded())
    {
        if (++autoHideCollapseTicks >= 8)
        {
            autoHideCollapseTicks = 0;
            topRibbon.setAutoHideExpanded(false);
            resized();
        }
    }
}

void MainContentComponent::attachPluginWindowHost(juce::Component* ownerWindow)
{
    pluginWindowHost.setOwnerWindow(ownerWindow);
}

juce::Rectangle<int> MainContentComponent::pluginWorkspaceScreenBounds() const
{
    auto area = getLocalBounds();
    if (area.isEmpty())
        return {};
    if (topRibbon.isVisible() && ribbonPrefs.displayMode == RibbonDisplayMode::AlwaysVisible)
        area.removeFromTop(topRibbon.getHeight());
    else if (ribbonPrefs.displayMode == RibbonDisplayMode::AutoHide)
        area.removeFromTop(TopRibbonComponent::autoHideStripHeight);
    area.removeFromBottom(footerBounds.getHeight());
    if (area.isEmpty())
        return {};
    return localAreaToGlobal(area);
}

void MainContentComponent::showRibbonModeMenu(juce::Component* anchor)
{
    juce::PopupMenu menu;
    menu.addSectionHeader("Ribbon Display Mode");
    menu.addItem(1, "Ribbon always visible", true, ribbonPrefs.displayMode == RibbonDisplayMode::AlwaysVisible);
    menu.addItem(2, "Auto-hide ribbon", true, ribbonPrefs.displayMode == RibbonDisplayMode::AutoHide);
    menu.addItem(3, "Floating ribbon", true, ribbonPrefs.displayMode == RibbonDisplayMode::Floating);
    menu.addItem(4, "Hide ribbon", true, ribbonPrefs.displayMode == RibbonDisplayMode::Hidden);
    menu.addSeparator();
    menu.addSectionHeader("Icon & UI Density");
    menu.addItem(10, "Compact", true, ribbonPrefs.density == RibbonDensity::Compact);
    menu.addItem(11, "Default", true, ribbonPrefs.density == RibbonDensity::Default);
    menu.addItem(12, "Comfortable", true, ribbonPrefs.density == RibbonDensity::Comfortable);
    menu.addSeparator();
    menu.addItem(20, "Customize in Settings...");

    auto opts = juce::PopupMenu::Options();
    if (anchor != nullptr)
        opts = opts.withTargetComponent(anchor);

    menu.showMenuAsync(opts, [safe = SafePointer(this)](int result)
    {
        if (!safe || result == 0)
            return;
        if (result == 1)      safe->ribbonPrefs.displayMode = RibbonDisplayMode::AlwaysVisible;
        else if (result == 2) safe->ribbonPrefs.displayMode = RibbonDisplayMode::AutoHide;
        else if (result == 3) safe->ribbonPrefs.displayMode = RibbonDisplayMode::Floating;
        else if (result == 4) safe->ribbonPrefs.displayMode = RibbonDisplayMode::Hidden;
        else if (result == 10) safe->ribbonPrefs.density = RibbonDensity::Compact;
        else if (result == 11) safe->ribbonPrefs.density = RibbonDensity::Default;
        else if (result == 12) safe->ribbonPrefs.density = RibbonDensity::Comfortable;
        else if (result == 20)
        {
            safe->showSettings(SettingsPage::workspace);
            return;
        }
        safe->applyRibbonPreferences();
    });
}

void MainContentComponent::paint(juce::Graphics& g)
{
    const auto& palette = theme.colours();
    g.fillAll(palette.background);
    g.setColour(palette.panel);
    g.fillRect(footerBounds);
    g.setColour(palette.line);
    g.drawHorizontalLine(footerBounds.getY(), 0.0f, static_cast<float>(getWidth()));

    const float radius = juce::jmax(2.0f, theme.cornerRadius());
    for (const auto& area : { sidebarBounds, inspectorBounds })
    {
        if (area.isEmpty())
            continue;
        g.setColour(palette.panel);
        g.fillRoundedRectangle(area.toFloat(), radius);
        g.setColour(palette.line);
        g.drawRoundedRectangle(area.toFloat().reduced(0.5f), radius, 1.0f);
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
    noteControlsExpanded = activeNoteControl != control || !noteControlsExpanded;
    activeNoteControl = control;
    resized();
    saveWorkspaceSettings();
}

void MainContentComponent::updatePianoControls()
{
    const auto count = piano.selectionSize();
    noteSelection.setText(count == 0 ? juce::String() : juce::String(count) + " selected", juce::dontSendNotification);
    noteLane.repaint();
}

void MainContentComponent::timerCallback()
{
    audioMonitor.refresh();
    updateAutoHideRibbonState();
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
    const juce::String nextMidiText = mapped ? midiMappingStatus : audioEngine.getLiveMidi().activeRecently() ? "MIDI activity" : "MIDI idle";
    if (nextMidiText != transportCache.midiText)
    {
        transportCache.midiText = nextMidiText;
        midiActivity.setText(nextMidiText, juce::dontSendNotification);
    }
    if (std::exchange(pendingSequencerPublish, false)
        && juce::isPositiveAndBelow(activePattern, static_cast<int>(project.patterns.size())))
    {
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id,
                            mixer.soloTracks(), projectEpoch);
    }
    sequencer().collectRetired();
    prepareProcessorRates();
    if (effectWindow && !effectWindow->isVisible())
        effectWindow.reset();
    if (hexionWindow && !hexionWindow->isVisible())
    {
        hexionWindow->editor().finishGesture();
        hexionWindow.reset();
    }
    if (octaformWindow && !octaformWindow->isVisible())
    {
        octaformWindow->editor().finishGesture();
        octaformWindow.reset();
    }
    if (kinetikWindow && !kinetikWindow->isVisible())
    {
        kinetikWindow->editor().finishGesture();
        kinetikWindow.reset();
    }
    if (std::exchange(pendingSequencerPublish, false)
        && juce::isPositiveAndBelow(activePattern, static_cast<int>(project.patterns.size())))
    {
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id,
                            mixer.soloTracks(), projectEpoch);
    }
    if (samplerWindow && !samplerWindow->isVisible())
        samplerWindow.reset();
    if (automationWindow && !automationWindow->isVisible())
    {
        automationWindow.reset();
        editingAutomationChannel = 0;
    }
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
    const bool isPlayingNow = sequencer().isPlaying();
    if (automationWindow && automationWindow->isVisible())
    {
        if (const auto* autoCh = project.findAutomationChannel(editingAutomationChannel); autoCh != nullptr && autoCh->automation)
        {
            const auto telemetry = sequencer().getAutomationTelemetry(editingAutomationChannel);
            const double songTicks = std::max(0.0, sequencer().position() * static_cast<double>(ticksPerBeat));
            double localTick = songTicks;
            if (sequencer().isSongMode())
            {
                const Clip* activeClip = nullptr;
                const Clip* firstClip = nullptr;
                for (const auto& clip : project.clips)
                {
                    if (!clip.isAutomation() || clip.automationChannelId != editingAutomationChannel)
                        continue;
                    if (firstClip == nullptr || clip.start < firstClip->start)
                        firstClip = &clip;
                    if (songTicks >= static_cast<double>(clip.start)
                        && songTicks <= static_cast<double>(clip.start + clip.automationLength))
                    {
                        activeClip = &clip;
                        break;
                    }
                }
                if (activeClip != nullptr)
                    localTick = static_cast<double>(activeClip->automationStart)
                        + (songTicks - static_cast<double>(activeClip->start));
                else if (firstClip != nullptr)
                    localTick = static_cast<double>(firstClip->automationStart)
                        + std::clamp(songTicks - static_cast<double>(firstClip->start),
                                     0.0, static_cast<double>(firstClip->automationLength));
            }

            std::vector<double> targetOutputs;
            const auto& links = autoCh->automation->targets;
            targetOutputs.reserve(links.size());
            if (cachedFormulaChannelId != editingAutomationChannel)
            {
                cachedFormulaChannelId = editingAutomationChannel;
                cachedAutomationFormulas.clear();
            }
            if (cachedAutomationFormulas.size() != links.size())
                cachedAutomationFormulas.resize(links.size());

            const double inputScaled = (isPlayingNow && telemetry.active)
                ? telemetry.scaled
                : evaluateAutomationClip(*autoCh->automation, std::max(0.0, localTick)).scaled;
            for (std::size_t i = 0; i < links.size(); ++i)
            {
                const auto& link = links[i];
                if (isPlayingNow && telemetry.active)
                {
                    if (const auto liveVal = sequencer().getAutomatedTargetValue(link.target))
                    {
                        targetOutputs.push_back(*liveVal);
                        continue;
                    }
                }
                const auto trimmed = link.formula.trim();
                if (trimmed.isEmpty() || trimmed.equalsIgnoreCase("Input"))
                {
                    targetOutputs.push_back(std::clamp(inputScaled, 0.0, 1.0));
                    continue;
                }
                auto& cache = cachedAutomationFormulas[i];
                if (cache.formula != link.formula)
                {
                    juce::String err;
                    cache.formula = link.formula;
                    cache.valid = compileAutomationFormula(link.formula, cache.bytecode, err);
                }
                targetOutputs.push_back(cache.valid
                    ? std::clamp(cache.bytecode.evaluate(inputScaled), 0.0, 1.0)
                    : std::clamp(inputScaled, 0.0, 1.0));
            }
            automationWindow->updateLiveTelemetry(telemetry, localTick, isPlayingNow, targetOutputs);
        }
        else
        {
            automationWindow.reset();
            editingAutomationChannel = 0;
            cachedFormulaChannelId = 0;
            cachedAutomationFormulas.clear();
        }
    }
    const auto autoGen = sequencer().automationChangeGeneration();
    if ((isPlayingNow || wasPlayingForAutomation) && project.hasActiveAutomation()
        && (autoGen != lastAutomationUiGeneration || !isPlayingNow))
    {
        lastAutomationUiGeneration = autoGen;
        repaintAllAutomationIndicators();
    }
    wasPlayingForAutomation = isPlayingNow;
    if (wasPlayingForBackup && !isPlayingNow)
        handleBackupDecision(backupScheduler.onTransportStop(dirtySinceLastBackup));
    wasPlayingForBackup = isPlayingNow;
    handleBackupDecision(backupScheduler.tick(storage::BackupScheduler::Clock::now(), isPlayingNow, dirtySinceLastBackup));
    const bool hasOutput = audioEngine.getDeviceManager().getCurrentAudioDevice() != nullptr;
    if (!transportCache.initialized || hasOutput != transportCache.hasOutput)
    {
        transportCache.hasOutput = hasOutput;
        outputStatus.setText(hasOutput ? "Audio ready" : "No audio output", juce::dontSendNotification);
        const auto& palette = theme.colours();
        outputStatus.setColour(juce::Label::textColourId, hasOutput ? palette.signal : palette.accent);
    }
    if (mixer.isShowing())
        mixer.refreshMeters();
    if (rackView.isShowing())
        rack.refreshActivityMeters();
    if (playlistView.isShowing())
        playlist.refreshActivityMeters();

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
        prepareProcessorRates();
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

    const auto folder = storage::DirectoryManager::recordedAudioFolder(projectFile, fileSettings.resolvedUserDataFolder());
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
    const double startBeat = sequencer().startPosition(song);
    using Icon = WorkspaceIconButton::Icon;
    if (!transportCache.initialized || playing != transportCache.playing)
    {
        playButton.setPresentation(playing ? Icon::pause : Icon::play, playing ? "Pause" : "Play");
        playButton.setToggleState(playing, juce::dontSendNotification);
        transportCache.playing = playing;
    }
    if (!transportCache.initialized || song != transportCache.song)
    {
        modeButton.setPresentation(song ? Icon::songMode : Icon::patternMode, song ? "Song mode" : "Pattern mode");
        transportCache.song = song;
    }

    const double beatStep = 4.0 / static_cast<double>(metronomeSettings.timeSigDenom);
    const double barBeats = static_cast<double>(metronomeSettings.timeSigNum) * beatStep;
    const auto& palette = theme.colours();
    int barNum = 1;
    int beatInBar = 1;
    if (precounting)
    {
        const int barsTotal = std::max(1, metronomeSettings.precountBars);
        const double totalBeats = static_cast<double>(barsTotal) * barBeats;
        const double elapsed = std::max(0.0, totalBeats - sequencer().precountRemainingBeats());
        barNum = -(barsTotal - std::min(barsTotal - 1, static_cast<int>(elapsed / barBeats)));
        beatInBar = (static_cast<int>(elapsed / beatStep) % metronomeSettings.timeSigNum) + 1;
    }
    else
    {
        barNum = static_cast<int>(beat / barBeats) + 1;
        beatInBar = (static_cast<int>(beat / beatStep) % metronomeSettings.timeSigNum) + 1;
    }
    if (!transportCache.initialized || precounting != transportCache.precounting)
    {
        position.setColour(juce::Label::textColourId, precounting ? palette.accent : palette.text);
        transportCache.precounting = precounting;
    }
    if (!transportCache.initialized || barNum != transportCache.barNum || beatInBar != transportCache.beatInBar)
    {
        position.setText(juce::String(barNum) + " : " + juce::String(beatInBar), juce::dontSendNotification);
        transportCache.barNum = barNum;
        transportCache.beatInBar = beatInBar;
    }

    const double prevPlaylist = transportCache.playlistPlayhead;
    const double prevRack = transportCache.rackPlayhead;
    const double prevPiano = transportCache.pianoPlayhead;
    const double prevStart = transportCache.startMarkerBeat;

    playlist.playhead = song ? beat : -1.0;
    rack.playhead = piano.playhead = song ? -1.0 : beat;
    playlist.startMarkerBeat = song ? startBeat : 0.0;
    piano.startMarkerBeat = song ? 0.0 : startBeat;

    transportCache.playlistPlayhead = playlist.playhead;
    transportCache.rackPlayhead = rack.playhead;
    transportCache.pianoPlayhead = piano.playhead;
    transportCache.startMarkerBeat = startBeat;
    transportCache.initialized = true;

    applyAutoScroll(playing, song, precounting, beat);

    const bool startChanged = std::abs(prevStart - startBeat) > 1.0e-6;
    if (rackView.isShowing() && std::abs(prevRack - rack.playhead) > 1.0e-6)
        rack.repaintPlayhead(prevRack, rack.playhead);
    if (pianoView.isShowing())
    {
        if (startChanged)
            pianoRuler.repaint();
        if (std::abs(prevPiano - piano.playhead) > 1.0e-6)
            piano.repaintPlayhead(prevPiano, piano.playhead, startChanged ? nullptr : &pianoRuler);
    }
    if (playlistView.isShowing())
    {
        if (startChanged)
            playlist.repaint(0, 0, playlist.getWidth(), 40);
        if (std::abs(prevPlaylist - playlist.playhead) > 1.0e-6)
            playlist.repaintPlayhead(prevPlaylist, playlist.playhead);
    }
}

void MainContentComponent::applyMetronomeSettings(bool save)
{
    metronomeSettings.previewBus = juce::jlimit(0, static_cast<int>(project.buses.size()) - 1, metronomeSettings.previewBus);
    sequencer().setMetronomeSettings(metronomeSettings);
    refreshMetronomeControls();
    if (save)
        saveWorkspaceSettings();
}

void MainContentComponent::syncSequencerLoopRange()
{
    const auto sel = playlist.getTimeSelection();
    if (sel.has_value() && sel->second > sel->first)
        sequencer().setLoopRange(toBeats(sel->first), toBeats(sel->second));
    else
        sequencer().clearLoopRange();
}

void MainContentComponent::applyAutoScroll(bool playing, bool song, bool precounting, double beat)
{
    if (!playing || precounting || autoScrollMode == AutoScrollMode::off || beat < 0.0 || !std::isfinite(beat))
        return;

    if (song && playlistView.isShowing() && !playlist.isInteracting())
    {
        AutoScrollMetrics m;
        m.viewX = playlistView.getViewPositionX();
        m.viewWidth = playlistView.getViewWidth();
        m.contentWidth = playlist.getWidth();
        m.fixedHeaderWidth = 108;
        m.playheadX = 108 + juce::roundToInt(beat * static_cast<double>(playlist.pixelsPerBar) / 4.0);
        if (const auto nextX = computeAutoScrollX(autoScrollMode, m))
            playlistView.setViewPosition(*nextX, playlistView.getViewPositionY());
    }

    if (!song && pianoView.isShowing() && !piano.isEditing())
    {
        AutoScrollMetrics m;
        m.viewX = pianoView.getViewPositionX();
        m.viewWidth = pianoView.getViewWidth();
        m.contentWidth = piano.getWidth();
        m.fixedHeaderWidth = PianoRollComponent::keyWidth;
        m.playheadX = PianoRollComponent::keyWidth
            + juce::roundToInt(static_cast<double>(toTicks(beat)) * static_cast<double>(piano.pixelsPerBeat)
                               / static_cast<double>(ticksPerBeat));
        if (const auto nextX = computeAutoScrollX(autoScrollMode, m))
            pianoView.setViewPosition(*nextX, pianoView.getViewPositionY());
    }

    if (!song && rackView.isShowing() && !rack.isEditingMix())
    {
        const int stepCount = std::max(1, workingPattern.stepCount());
        const double stepWidth = static_cast<double>(std::max(1, rack.getWidth() - 348 - 16))
            / static_cast<double>(stepCount);
        AutoScrollMetrics m;
        m.viewX = rackView.getViewPositionX();
        m.viewWidth = rackView.getViewWidth();
        m.contentWidth = rack.getWidth();
        m.fixedHeaderWidth = 348;
        m.playheadX = 348 + juce::roundToInt(beat * 4.0 * stepWidth);
        if (const auto nextX = computeAutoScrollX(autoScrollMode, m))
            rackView.setViewPosition(*nextX, rackView.getViewPositionY());
    }
}

void MainContentComponent::showAutoScrollMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Off", true, autoScrollMode == AutoScrollMode::off);
    menu.addItem(2, "Page turn", true, autoScrollMode == AutoScrollMode::page);
    menu.addItem(3, "Continuous follow", true, autoScrollMode == AutoScrollMode::continuous);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&autoScrollButton),
        [safe = SafePointer(this)](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice == 1)
                safe->autoScrollMode = AutoScrollMode::off;
            else if (choice == 2)
                safe->autoScrollMode = safe->lastActiveAutoScrollMode = AutoScrollMode::page;
            else if (choice == 3)
                safe->autoScrollMode = safe->lastActiveAutoScrollMode = AutoScrollMode::continuous;
            safe->refreshLoopControls();
            safe->saveWorkspaceSettings();
        });
}

void MainContentComponent::refreshLoopControls()
{
    const bool loopOn = sequencer().isLoopEnabled();
    playlist.loopEnabled = loopOn;
    loopButton.setToggleState(loopOn, juce::dontSendNotification);
    loopButton.setTooltip(loopOn
        ? "Loop playback (Enabled). Ctrl+drag the Playlist ruler to set a loop range."
        : "Loop playback (Disabled). Click to enable looping.");

    const bool scrollOn = autoScrollMode != AutoScrollMode::off;
    autoScrollButton.setToggleState(scrollOn, juce::dontSendNotification);
    const juce::String modeLabel = autoScrollMode == AutoScrollMode::page ? "Page turn"
        : autoScrollMode == AutoScrollMode::continuous ? "Continuous follow"
        : "Off";
    autoScrollButton.setTooltip("Auto-scroll: " + modeLabel
        + ". Left-click to toggle, right-click to choose mode.");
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
    const auto clips = listAutomationClipSummaries();
    juce::PopupMenu menu;
    menu.addItem(1, "Tap tempo... (Ctrl+F5)");
    menu.addSeparator();
    menu.addItem(2, "Reset to 130.0 BPM");
    menu.addSeparator();
    addAutomationMenuItems(menu, clips, 9001, 9100);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bpm),
        [safe = SafePointer(this), clips, epoch = projectEpoch](int choice)
        {
            if (!safe || safe->projectEpoch != epoch || choice == 0)
                return;
            const AutomationTarget bpmTarget { AutomationDomain::transportBpm, 0, -1, AutomationParam::trBpm, -1, "Tempo (BPM)" };
            if (handleAutomationMenuChoice(choice, bpmTarget, clips,
                    [safe](const AutomationTarget& t) { safe->createAutomationClipForTarget(t); },
                    [safe](int autoId, const AutomationTarget& t) { safe->linkTargetToAutomationClip(autoId, t); },
                    9001, 9100))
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
    deletePatternButton.setEnabled(project.patterns.size() > 1);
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
    const int barCount = workingPattern.getBars();
    if (bars.indexOfItemId(barCount) >= 0)
        bars.setSelectedId(barCount, juce::dontSendNotification);
    else
        bars.setText(juce::String(barCount) + (barCount == 1 ? " bar" : " bars"), juce::dontSendNotification);
    deletePatternButton.setEnabled(project.patterns.size() > 1);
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

void MainContentComponent::deletePattern(int patternId)
{
    if (piano.isEditing())
        return;
    if (project.patterns.size() <= 1)
    {
        setStatus("Cannot delete the last remaining pattern.");
        return;
    }
    const auto* pat = project.findPattern(patternId);
    if (pat == nullptr)
        return;

    finishRecording();
    disarmStepEntry();
    rack.cancelInteraction();

    const int clipCount = project.countPatternClips(patternId);
    if (clipCount <= 0)
    {
        performDeletePattern(patternId);
        return;
    }

    const juce::String msg = "Delete \"" + pat->data.getName() + "\" and remove its "
        + juce::String(clipCount) + (clipCount == 1 ? " clip" : " clips") + " from the Playlist?";
    auto alert = std::make_unique<juce::AlertWindow>("Delete pattern", msg, juce::MessageBoxIconType::WarningIcon);
    alert->addButton("Delete", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* dialog = alert.release();
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), epoch = projectEpoch, patternId](int result)
        {
            if (safe != nullptr && safe->projectEpoch == epoch && result == 1)
                safe->performDeletePattern(patternId);
        }), true);
}

void MainContentComponent::performDeletePattern(int patternId)
{
    const auto* pat = project.findPattern(patternId);
    if (pat == nullptr || project.patterns.size() <= 1)
        return;
    const juce::String deletedName = pat->data.getName();
    if (!project.removePattern(patternId))
        return;

    playlist.clearSelection();
    activePattern = std::clamp(activePattern, 0, static_cast<int>(project.patterns.size()) - 1);
    selectPattern(activePattern);
    refreshPatterns();
    publishEdit(true);
    setStatus("Deleted " + deletedName + ".");
}

void MainContentComponent::refreshChannelPickers()
{
    channelPicker.clear(juce::dontSendNotification);
    pianoChannelPicker.clear(juce::dontSendNotification);
    int id = 1;
    for (const auto& source : project.channels)
    {
        channelPicker.addItem(source.name, id);
        pianoChannelPicker.addItem(source.name, id);
        ++id;
    }
    channelPicker.setSelectedItemIndex(selectedChannel, juce::dontSendNotification);
    pianoChannelPicker.setSelectedItemIndex(selectedChannel, juce::dontSendNotification);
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
    pianoChannelPicker.setSelectedItemIndex(selectedChannel, juce::dontSendNotification);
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
    const int prevSelected = routing.getSelectedId();
    routing.clear(juce::dontSendNotification);
    routing.addItem(project.busDisplayName(0), 1);
    for (int i = 1; i < static_cast<int>(project.buses.size()); ++i)
    {
        const auto& bus = project.buses[static_cast<std::size_t>(i)];
        const auto label = bus.name.isNotEmpty() ? (juce::String(i) + ": " + bus.name)
                                                 : ("Insert " + juce::String(i));
        routing.addItem(label, i + 1);
    }
    if (prevSelected > 0 && prevSelected <= static_cast<int>(project.buses.size()))
        routing.setSelectedId(prevSelected, juce::dontSendNotification);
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
    const bool autoClip = source.isAutomation();
    const bool hosted = isHostedInstrument(source.instrument.kind);
    const bool sampler = source.instrument.kind == ProcessorKind::none;
    gain.setEnabled(!autoClip);
    pan.setEnabled(!autoClip);
    routing.setEnabled(!autoClip);
    sampleStatus.setText(autoClip ? "Automation Clip"
                         : hosted && !source.instrument.runtime ? "Instrument unavailable"
                         : sampler && !source.sample ? "Missing sample" : "", juce::dontSendNotification);
    relink.setButtonText(autoClip ? "Edit automation" : hosted ? "Open instrument" : "Relink");
    relink.setEnabled(autoClip || hosted || sampler);
    relink.setTooltip(autoClip ? "Open Automation Clip Editor"
                      : hosted ? "Open the selected instrument" : source.file.getFullPathName());
    openSamplerButton.setEnabled(sampler);
    if (samplerWindow && editingSamplerChannel == source.id && !samplerWindow->editor().isEditing())
    {
        samplerWindow->editor().syncFromChannel(source.name, source.file, source.sample, source.cachedSample,
                                                source.mix, source.destination, static_cast<int>(project.buses.size()),
                                                project.bpm, source.sampler);
        samplerWindow->updateTitle(source.name, source.destination, project.busDisplayName(source.destination));
    }
}

void MainContentComponent::updateChannelMix()
{
    if (selectedChannel < 0)
        return;
    auto& source = project.channels[static_cast<std::size_t>(selectedChannel)];
    source.mix = { static_cast<float>(gain.getValue()), static_cast<float>(pan.getValue()), mute.getToggleState() };
    const int prevDest = source.destination;
    const int nextDest = std::max(0, routing.getSelectedId() - 1);
    project.setChannelDestination(selectedChannel, nextDest);
    if (prevDest != source.destination)
    {
        mixer.refresh();
        refreshRouting();
    }
    if (samplerWindow && editingSamplerChannel == source.id)
    {
        samplerWindow->editor().syncFromChannel(source.name, source.file, source.sample, source.cachedSample,
                                                source.mix, source.destination, static_cast<int>(project.buses.size()),
                                                project.bpm, source.sampler);
        samplerWindow->updateTitle(source.name, source.destination, project.busDisplayName(source.destination));
    }
    if (controlDragging && prevDest == source.destination)
    {
        sequencer().setLiveChannelMix(selectedChannel, source.mix.gain, source.mix.pan, source.mix.muted);
        publishEdit(false, EditKind::liveMix);
        return;
    }
    publishEdit(!controlDragging, controlDragging ? EditKind::liveParam : EditKind::full);
}

void MainContentComponent::changePatternLength()
{
    finishRecording();
    int length = bars.getSelectedId();
    if (length <= 0)
    {
        auto raw = bars.getText().trim();
        if (raw.endsWithIgnoreCase("bars"))
            raw = raw.dropLastCharacters(4).trim();
        else if (raw.endsWithIgnoreCase("bar"))
            raw = raw.dropLastCharacters(3).trim();
        if (raw.containsOnly("0123456789") && raw.isNotEmpty())
            length = raw.getIntValue();
    }
    const auto id = project.patterns[static_cast<std::size_t>(activePattern)].id;
    const auto exceedsTimeline = length > 0 && std::any_of(project.clips.begin(), project.clips.end(), [id, length](const auto& clip)
    {
        return clip.patternId == id && clip.start + length * ticksPerBar > timelineLimit;
    });
    const auto restoreBarsDisplay = [this]
    {
        const int cur = workingPattern.getBars();
        if (bars.indexOfItemId(cur) >= 0)
            bars.setSelectedId(cur, juce::dontSendNotification);
        else
            bars.setText(juce::String(cur) + (cur == 1 ? " bar" : " bars"), juce::dontSendNotification);
    };
    if (length < 1 || length > maxPatternBars || exceedsTimeline || !workingPattern.setBars(length))
    {
        restoreBarsDisplay();
        setStatus(length < 1 || length > maxPatternBars ? "Enter a bar count between 1 and " + juce::String(maxPatternBars) + "."
                  : exceedsTimeline ? "This pattern would extend past the Playlist limit."
                                    : "Remove steps or notes beyond the new pattern end first.");
        return;
    }
    restoreBarsDisplay();
    rack.cancelInteraction();
    publishEdit();
    resized();
}

void MainContentComponent::copySelectedRackRow()
{
    auto& channels = workingPattern.getChannels();
    if (!juce::isPositiveAndBelow(selectedChannel, static_cast<int>(channels.size()))
        || rack.getFilter() == ChannelRackComponent::Filter::audio)
        return;
    const auto& row = channels[static_cast<std::size_t>(selectedChannel)];
    rackRowClipboard = RackRowClipboard { row.steps, row.notes, workingPattern.getBars() };
    setStatus("Copied pattern for " + row.name + ".");
}

void MainContentComponent::pasteToSelectedRackRow()
{
    auto& channels = workingPattern.getChannels();
    if (!rackRowClipboard || !juce::isPositiveAndBelow(selectedChannel, static_cast<int>(channels.size()))
        || rack.getFilter() == ChannelRackComponent::Filter::audio || piano.isEditing())
        return;

    finishRecording();
    rack.cancelInteraction();

    if (rackRowClipboard->sourceBars > workingPattern.getBars())
    {
        const int targetBars = rackRowClipboard->sourceBars;
        const int patId = project.patterns[static_cast<std::size_t>(activePattern)].id;
        const bool exceedsTimeline = std::any_of(project.clips.begin(), project.clips.end(),
            [patId, targetBars](const auto& clip)
            {
                return clip.patternId == patId && clip.start + targetBars * ticksPerBar > timelineLimit;
            });
        if (!exceedsTimeline && workingPattern.setBars(targetBars))
        {
            if (bars.indexOfItemId(targetBars) >= 0)
                bars.setSelectedId(targetBars, juce::dontSendNotification);
            else
                bars.setText(juce::String(targetBars) + (targetBars == 1 ? " bar" : " bars"), juce::dontSendNotification);
        }
    }

    auto& dest = channels[static_cast<std::size_t>(selectedChannel)];
    dest.steps = rackRowClipboard->steps;
    dest.steps.trimTo(static_cast<std::size_t>(workingPattern.stepCount()));
    dest.notes.clear();
    const Tick maxTick = workingPattern.length();
    for (auto note : rackRowClipboard->notes)
    {
        if (note.start < 0 || note.start >= maxTick)
            continue;
        note.duration = std::min(note.duration, maxTick - note.start);
        if (note.duration > 0)
            dest.notes.push_back(note);
    }

    piano.setChannelIndex(selectedChannel);
    updateMoveSequenceControl();
    publishEdit();
    resized();
    setStatus("Pasted pattern to " + dest.name + ".");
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

void MainContentComponent::publishEdit(bool commit, EditKind kind)
{
    dirtySinceLastBackup = true;
    if (!commit && kind != EditKind::full)
    {
        if (!dirty)
        {
            dirty = true;
            const auto name = projectFile == juce::File() ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension();
            projectTitle.setText(name + " *", juce::dontSendNotification);
        }
        if (kind == EditKind::liveParam)
            pendingSequencerPublish = true;
        return;
    }

    pendingSequencerPublish = false;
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
    if (automationWindow)
    {
        if (project.findAutomationChannel(editingAutomationChannel) == nullptr)
        {
            automationWindow.reset();
            editingAutomationChannel = 0;
        }
        else
        {
            automationWindow->syncFromProject();
        }
    }
    updateMoveSequenceControl();
    refreshRack();
    playlist.fit();
    playlist.repaint();
    updateTitle();
    if (std::exchange(lastSyncedHistoryRev, history.currentRevision()) != history.currentRevision())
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
        || (octaformWindow && octaformWindow->editor().isEditing())
        || (kinetikWindow && kinetikWindow->editor().isEditing())
        || (samplerWindow && samplerWindow->editor().isEditing())
        || (automationWindow && automationWindow->isEditing()))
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
    const auto reopenOctaform = octaformWindow ? editingOctaformChannel : 0;
    const auto reopenKinetik = kinetikWindow ? editingKinetikChannel : 0;
    const auto reopenSampler = samplerWindow ? editingSamplerChannel : 0;
    const auto reopenAutomation = automationWindow ? editingAutomationChannel : 0;
    automationWindow.reset();
    editingAutomationChannel = 0;
    hexionWindow.reset();
    octaformWindow.reset();
    kinetikWindow.reset();
    editingKinetikChannel = 0;
    samplerWindow.reset();
    pluginWindow.reset();
    editingPlugin.reset();
    stopSamplerCacheWorker();
    history.restore(project, redo);
    dirtySinceLastBackup = true;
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
    if (reopenOctaform != 0)
        for (const auto& channel : project.channels)
            if (channel.id == reopenOctaform && channel.instrument.kind == ProcessorKind::octaform)
                openOctaform(channel.id, channel.name, channel.instrument.octaformPatch);
    if (reopenKinetik != 0)
        for (const auto& channel : project.channels)
            if (channel.id == reopenKinetik && channel.instrument.kind == ProcessorKind::kinetik)
                openKinetik(channel.id, channel.name, channel.instrument.kinetikPatch);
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
    if (reopenAutomation != 0 && project.findAutomationChannel(reopenAutomation) != nullptr)
        openAutomationEditor(reopenAutomation);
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
    if (inPiano && piano.selectionSize() > 0 && piano.keyPressed(key))
        return true;
    if (activePane == Pane::rack && key == juce::KeyPress(juce::KeyPress::F2Key)
        && juce::isPositiveAndBelow(selectedChannel, static_cast<int>(project.channels.size())))
    {
        const auto& ch = project.channels[static_cast<std::size_t>(selectedChannel)];
        showChannelCustomizeDialog(this, ch,
            [safe = SafePointer(this), id = ch.id](juce::String newName, std::uint32_t newCol, std::uint16_t newIcon)
            {
                if (safe)
                    safe->customizeChannelById(id, newName, newCol, newIcon);
            });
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
        case Shortcut::deselectNotes:
            if (inPiano && piano.selectionSize() > 0)
            {
                piano.clearSelection();
                return true;
            }
            if (playlist.getTimeSelection().has_value())
            {
                playlist.clearTimeSelection();
                return true;
            }
            if (activePane == Pane::playlist && !playlist.getSelectedClips().empty())
            {
                playlist.clearSelection();
                playlist.repaint();
                return true;
            }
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
            else if (activePane == Pane::rack) copySelectedRackRow();
            return inPiano || activePane == Pane::rack;
        case Shortcut::pasteNotes:
            if (inPiano) piano.pasteNotes();
            else if (activePane == Pane::rack) pasteToSelectedRackRow();
            return inPiano || activePane == Pane::rack;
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
    refreshChannelPickers();
    refreshRouting();
    refreshPatterns();
    mixer.refresh();
    clearMixerSolo.setEnabled(mixer.soloTracks().any());
    selectPattern(activePattern);
    if (automationWindow)
    {
        if (const auto* autoCh = project.findAutomationChannel(editingAutomationChannel))
        {
            automationWindow->syncFromProject();
            automationWindow->updateTitle(autoCh->name);
        }
        else
        {
            automationWindow.reset();
            editingAutomationChannel = 0;
        }
    }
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
    sequencer().resetToStartOfProject();
    rack.cancelInteraction();
    rack.setFilter(ChannelRackComponent::Filter::all);
    rackFilter.setSelectedId(static_cast<int>(rack.getFilter()), juce::dontSendNotification);
    browser.stopPreview();
    automationWindow.reset();
    editingAutomationChannel = 0;
    effectWindow.reset();
    hexionWindow.reset();
    octaformWindow.reset();
    kinetikWindow.reset();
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
    project.autoInitializeControls = autoInitializeControls;
    hydrateProcessors();
    projectFile = file;
    ++projectEpoch;
    dirtySinceLastBackup = false;
    wasPlayingForBackup = false;
    backupScheduler.reset();
    mixer.invalidateMenus(true);
    history.reset(project);
    lastSyncedHistoryRev = history.currentRevision();
    playlist.clearSelection();
    playlist.clearTimeSelection();
    sequencer().clearLoopRange();
    refreshProject(0, 0);
    rackView.setViewPosition(0, 0);
    playlistView.setViewPosition(0, 0);
    pianoView.setViewPosition(0, (127 - rackStepPitch) * piano.rowHeight - 75);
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
    menu.addItem(13, "Revert to last backup",
                 !mediaBusy && storage::BackupStore::latestFor(fileSettings, projectFile).has_value());
    menu.addItem(14, "Import MIDI (.mid)...", !mediaBusy);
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
    menu.addItem(12, "About Musika...");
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
                case 12: safe->showAboutDialog(); break;
                case 13: safe->revertToLastBackup(); break;
                case 14: safe->importMidiFile(); break;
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
    if (fileSettings.autosave != storage::AutosaveMode::never)
    {
        runBackup(true);
    }
    else
    {
        dirtySinceLastBackup = false;
        backupScheduler.markBackupWritten(storage::BackupScheduler::Clock::now());
    }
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
    if (automationWindow)
        automationWindow->finishGesture();
    confirmDiscard([safe = SafePointer(this)]
    {
        if (safe)
        {
            if (safe->automationWindow)
            {
                safe->automationWindow->closeButtonPressed();
                safe->automationWindow.reset();
            }
            safe->editingAutomationChannel = 0;
        }
        juce::JUCEApplication::getInstance()->quit();
    });
}

std::vector<std::pair<int, juce::String>> MainContentComponent::listAutomationClipSummaries() const
{
    std::vector<std::pair<int, juce::String>> result;
    for (const auto& ch : project.channels)
        if (ch.isAutomation())
            result.emplace_back(ch.id, ch.name);
    return result;
}

void MainContentComponent::setPlaylistClipFocus(PlaylistComponent::ClipFocus focus)
{
    playlist.setClipFocus(focus);
    playlistClipFocus.setSelectedId(static_cast<int>(focus) + 1, juce::dontSendNotification);
}

void MainContentComponent::placeAutomationClipOnPlaylist(int channelId, int lane, Tick start)
{
    const auto* ch = project.findAutomationChannel(channelId);
    if (ch == nullptr || !project.placeAutomationClip(channelId, lane, start))
    {
        setStatus("This automation clip could not be placed there.");
        return;
    }
    playlist.fit();
    publishEdit();
    playlist.repaint();
    setStatus("Placed " + ch->name + " on the Playlist.");
}

int MainContentComponent::findAvailableAutomationLane(Tick startTick, Tick endTick, int preferredLane)
{
    const auto laneOverlaps = [&](int lane)
    {
        for (const auto& clip : project.clips)
        {
            if (clip.lane != lane)
                continue;
            const Tick len = std::max<Tick>(1, static_cast<Tick>(std::llround(
                project.clipBeats(clip) * static_cast<double>(ticksPerBeat))));
            if (clip.start < endTick && (clip.start + len) > startTick)
                return true;
        }
        return false;
    };

    if (preferredLane >= 0)
    {
        if (preferredLane < project.lanes.size() && !laneOverlaps(preferredLane))
            return preferredLane;
        if (preferredLane == project.lanes.size() && project.lanes.size() < maxLanes)
        {
            project.lanes.add("Lane " + juce::String(project.lanes.size() + 1));
            return preferredLane;
        }
    }

    for (int lane = 0; lane < project.lanes.size(); ++lane)
        if (!laneOverlaps(lane))
            return lane;

    if (project.lanes.size() < maxLanes)
    {
        const int newLane = project.lanes.size();
        project.lanes.add("Lane " + juce::String(newLane + 1));
        return newLane;
    }
    return preferredLane >= 0 && preferredLane < project.lanes.size() ? preferredLane : 0;
}

double MainContentComponent::currentNormalizedTargetValue(const AutomationTarget& target) const
{
    if (target.domain == AutomationDomain::vst3Instrument)
    {
        if (const auto* ch = project.findChannel(target.objectId);
            ch != nullptr && ch->instrument.runtime)
        {
            if (auto* p = ch->instrument.runtime->cachedParameter(target.paramIndex))
                return std::clamp(static_cast<double>(p->getValue()), 0.0, 1.0);
        }
    }
    else if (target.domain == AutomationDomain::vst3Effect)
    {
        if (juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
        {
            const auto& bus = project.buses[static_cast<std::size_t>(target.objectId)];
            if (juce::isPositiveAndBelow(target.slotIndex, static_cast<int>(bus.effects.size())))
            {
                const auto& slot = bus.effects[static_cast<std::size_t>(target.slotIndex)];
                if (slot.runtime)
                    if (auto* p = slot.runtime->cachedParameter(target.paramIndex))
                        return std::clamp(static_cast<double>(p->getValue()), 0.0, 1.0);
            }
        }
    }

    if (const auto desc = describeAutomationTarget(project, target))
        return nativeToNormalized(*desc, desc->defaultValue);
    return 0.5;
}

void MainContentComponent::openAutomationEditor(int channelId)
{
    const auto* ch = project.findAutomationChannel(channelId);
    if (ch == nullptr)
        return;

    if (!automationWindow || editingAutomationChannel != channelId)
    {
        if (automationWindow)
            automationWindow->finishGesture();
        automationWindow.reset();
        editingAutomationChannel = channelId;

        auto editor = std::make_unique<AutomationClipEditor>(channelId, project);
        editor->onEdit = [safe = SafePointer(this), epoch = projectEpoch, channelId](bool commit)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            if (safe->automationWindow && safe->editingAutomationChannel == channelId)
                if (const auto* updated = safe->project.findAutomationChannel(channelId))
                    safe->automationWindow->updateTitle(updated->name);
            safe->refreshRack();
            safe->playlist.repaint();
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
            safe->repaintAllAutomationIndicators();
        };
        editor->onLocateTarget = [safe = SafePointer(this), epoch = projectEpoch](const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->locateAutomationTarget(target);
        };
        editor->onAnimateTarget = [safe = SafePointer(this), epoch = projectEpoch](const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->animateAutomationTarget(target);
        };
        editor->onConvertToEvents = [safe = SafePointer(this), epoch = projectEpoch](int autoChId)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->convertAutomationToEvents(autoChId);
        };
        editor->onSelectInPlaylist = [safe = SafePointer(this), epoch = projectEpoch](int autoChId)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->selectAutomationInPlaylist(autoChId);
        };
        editor->onStatus = [safe = SafePointer(this)](const juce::String& message)
        {
            if (safe)
                safe->setStatus(message);
        };

        automationWindow = std::make_unique<AutomationClipWindow>(ch->name + " - Automation Clip", std::move(editor),
                                                                  &pluginWindowHost, &theme);
        automationWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
        {
            return safe != nullptr && safe->keyPressed(key);
        };
    }
    else
    {
        automationWindow->syncFromProject();
        automationWindow->updateTitle(ch->name);
    }

    automationWindow->setVisible(true);
    automationWindow->toFront(true);
}

void MainContentComponent::createAutomationClipForTarget(const AutomationTarget& target)
{
    if (project.channels.size() >= maxChannels)
    {
        setStatus("This project already has 128 channels.");
        return;
    }

    const double normVal = currentNormalizedTargetValue(target);
    if (project.autoInitializeControls)
        project.setInitializedControl(target, normVal);

    Tick startTick = 0;
    Tick endTick = 4 * ticksPerBar;
    if (const auto sel = playlist.getTimeSelection(); sel.has_value() && sel->second > sel->first)
    {
        startTick = std::clamp(sel->first, 0, timelineLimit - 1);
        endTick = std::clamp(sel->second, startTick + 1, timelineLimit);
    }
    else
    {
        Tick songEndTicks = 0;
        for (const auto& clip : project.clips)
        {
            const Tick clipEnd = clip.start + static_cast<Tick>(std::llround(
                project.clipBeats(clip) * static_cast<double>(ticksPerBeat)));
            songEndTicks = std::max(songEndTicks, clipEnd);
        }
        startTick = 0;
        endTick = std::clamp(std::max<Tick>(4 * ticksPerBar, songEndTicks), 1, timelineLimit);
    }
    const Tick spanTicks = std::max<Tick>(1, endTick - startTick);

    AutomationClipData data;
    data.lengthTicks = spanTicks;
    data.nodes = {
        AutomationNode { 0, normVal, 0.0, CurveType::singleCurve },
        AutomationNode { spanTicks, normVal, 0.0, CurveType::singleCurve }
    };
    data.targets.push_back(AutomationTargetLink { target, "Input", 10.0f });

    const juce::String baseName = target.displayName.isNotEmpty() ? target.displayName : juce::String("Automation");
    const juce::String clipName = (baseName.substring(0, 72) + " (Auto)").substring(0, 80);
    const int newIdx = project.addAutomationChannel(clipName, std::move(data));
    if (newIdx < 0)
    {
        setStatus("Could not create automation clip.");
        return;
    }

    const int newChannelId = project.channels[static_cast<std::size_t>(newIdx)].id;
    workingPattern.addChannel(clipName);
    refreshChannelPickers();

    int preferredLane = -1;
    if (target.domain == AutomationDomain::audioClip)
    {
        for (const auto& clip : project.clips)
        {
            if (clip.isAudio() && clip.id == target.objectId)
            {
                preferredLane = clip.lane + 1;
                break;
            }
        }
    }

    const int lane = findAvailableAutomationLane(startTick, startTick + spanTicks, preferredLane);
    project.placeAutomationClip(newChannelId, lane, startTick, spanTicks, 0);
    setPlaylistClipFocus(PlaylistComponent::ClipFocus::automation);
    publishEdit(true);
    playlist.selectAutomationClip(newChannelId);
    repaintAllAutomationIndicators();
    openAutomationEditor(newChannelId);
    setStatus("Created automation clip: " + clipName);
}

void MainContentComponent::linkTargetToAutomationClip(int autoChannelId, const AutomationTarget& target)
{
    auto* ch = project.findAutomationChannel(autoChannelId);
    if (ch == nullptr || !ch->automation)
        return;

    const bool alreadyLinked = std::any_of(ch->automation->targets.begin(), ch->automation->targets.end(),
        [&target](const AutomationTargetLink& link) { return link.target.matchesTarget(target); });
    if (alreadyLinked)
    {
        setStatus(target.displayName + " is already linked to " + ch->name + ".");
        if (automationWindow && editingAutomationChannel == autoChannelId)
            automationWindow->syncFromProject();
        return;
    }

    if (static_cast<int>(ch->automation->targets.size()) >= maxAutomationTargets)
    {
        setStatus("This automation clip has reached the maximum of " + juce::String(maxAutomationTargets) + " linked targets.");
        return;
    }

    ch->automation->targets.push_back(AutomationTargetLink { target, "Input", 10.0f });
    if (project.autoInitializeControls)
        project.setInitializedControl(target, currentNormalizedTargetValue(target));

    publishEdit(true);
    if (automationWindow && editingAutomationChannel == autoChannelId)
        automationWindow->syncFromProject();
    repaintAllAutomationIndicators();
    setStatus("Linked " + target.displayName + " to " + ch->name + ".");
}

void MainContentComponent::locateAutomationTarget(const AutomationTarget& target)
{
    const auto findChannelIndex = [&](int channelId) -> int
    {
        for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
            if (project.channels[static_cast<std::size_t>(i)].id == channelId)
                return i;
        return -1;
    };

    switch (target.domain)
    {
        case AutomationDomain::channel:
        {
            const int idx = findChannelIndex(target.objectId);
            if (idx >= 0)
            {
                if (rack.getFilter() == ChannelRackComponent::Filter::audio
                    || rack.getFilter() == ChannelRackComponent::Filter::automation)
                    setRackFilter(ChannelRackComponent::Filter::all);
                selectChannel(idx);
                showEditor(Pane::rack);
                revealRackRow(rack.instrumentRowY(idx));
            }
            break;
        }
        case AutomationDomain::sampler:
        {
            const int idx = findChannelIndex(target.objectId);
            if (idx >= 0)
            {
                selectChannel(idx);
                openSampler(idx);
            }
            break;
        }
        case AutomationDomain::hexion:
        {
            const int idx = findChannelIndex(target.objectId);
            if (idx >= 0 && project.channels[static_cast<std::size_t>(idx)].instrument.kind == ProcessorKind::hexion)
            {
                const auto& ch = project.channels[static_cast<std::size_t>(idx)];
                selectChannel(idx);
                openHexion(ch.id, ch.name, ch.instrument.hexionPatch);
            }
            break;
        }
        case AutomationDomain::vst3Instrument:
        {
            const int idx = findChannelIndex(target.objectId);
            if (idx >= 0)
            {
                selectChannel(idx);
                openInstrument();
            }
            break;
        }
        case AutomationDomain::bus:
        {
            if (juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
                showEditor(Pane::mixer);
            break;
        }
        case AutomationDomain::busEffect:
        {
            if (juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
            {
                const auto& chain = project.buses[static_cast<std::size_t>(target.objectId)].effects;
                if (juce::isPositiveAndBelow(target.slotIndex, static_cast<int>(chain.size())))
                {
                    showEditor(Pane::mixer);
                    editEffect(target.objectId, static_cast<std::size_t>(target.slotIndex));
                }
            }
            break;
        }
        case AutomationDomain::vst3Effect:
        {
            if (juce::isPositiveAndBelow(target.objectId, static_cast<int>(project.buses.size())))
            {
                auto& chain = project.buses[static_cast<std::size_t>(target.objectId)].effects;
                if (juce::isPositiveAndBelow(target.slotIndex, static_cast<int>(chain.size())))
                {
                    auto& slot = chain[static_cast<std::size_t>(target.slotIndex)];
                    showEditor(Pane::mixer);
                    if (slot.runtime || loadProcessor(slot))
                    {
                        publishEdit(false);
                        showPluginEditor(slot);
                    }
                }
            }
            break;
        }
        case AutomationDomain::audioClip:
        {
            showEditor(Pane::playlist);
            setPlaylistClipFocus(PlaylistComponent::ClipFocus::audio);
            playlist.selectClipById(target.objectId);
            break;
        }
        case AutomationDomain::transportBpm:
        {
            bpm.grabKeyboardFocus();
            break;
        }
    }

    animateAutomationTarget(target);
}

void MainContentComponent::animateAutomationTarget(const AutomationTarget& target)
{
    rack.animateTarget(target);
    mixer.animateTarget(target);
    if (effectWindow)
        if (auto* ed = dynamic_cast<EffectEditor*>(effectWindow->getContentComponent()))
            ed->animateTarget(target);
    if (samplerWindow)
        samplerWindow->editor().animateTarget(target);
    if (hexionWindow)
        hexionWindow->editor().animateTarget(target);
    if (target.displayName.isNotEmpty())
        setStatus("Target: " + target.displayName);
}

void MainContentComponent::convertAutomationToEvents(int channelId)
{
    const auto* autoCh = project.findAutomationChannel(channelId);
    if (autoCh == nullptr || !autoCh->automation)
        return;

    const auto& clipData = *autoCh->automation;
    int targetChannelIdx = -1;
    if (selectedChannel >= 0 && selectedChannel < static_cast<int>(project.channels.size())
        && !project.channels[static_cast<std::size_t>(selectedChannel)].isAutomation())
    {
        targetChannelIdx = selectedChannel;
    }
    else
    {
        for (const auto& link : clipData.targets)
        {
            if (link.target.domain == AutomationDomain::channel || link.target.domain == AutomationDomain::sampler
                || link.target.domain == AutomationDomain::hexion || link.target.domain == AutomationDomain::vst3Instrument)
            {
                for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
                {
                    if (project.channels[static_cast<std::size_t>(i)].id == link.target.objectId
                        && !project.channels[static_cast<std::size_t>(i)].isAutomation())
                    {
                        targetChannelIdx = i;
                        break;
                    }
                }
                if (targetChannelIdx >= 0)
                    break;
            }
        }
        if (targetChannelIdx < 0)
        {
            for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
            {
                if (!project.channels[static_cast<std::size_t>(i)].isAutomation())
                {
                    targetChannelIdx = i;
                    break;
                }
            }
        }
    }

    auto& patRows = workingPattern.getChannels();
    if (targetChannelIdx >= 0 && targetChannelIdx < static_cast<int>(patRows.size()))
    {
        auto& row = patRows[static_cast<std::size_t>(targetChannelIdx)];
        const bool panMode = stepParameter.getSelectedId() == static_cast<int>(ChannelRackComponent::StepParameter::pan);
        const int steps = workingPattern.stepCount();

        for (int s = 0; s < steps; ++s)
        {
            if (row.steps[static_cast<std::size_t>(s)])
            {
                row.steps[static_cast<std::size_t>(s)] = false;
                row.notes.push_back(MidiNoteEvent { rackStepPitch, s * ticksPerStep, ticksPerStep, 1.0f, 0.0f });
            }
        }

        if (row.notes.empty())
        {
            for (int s = 0; s < steps; ++s)
            {
                const Tick stepStart = s * ticksPerStep;
                const double val = evaluateAutomationClip(clipData, static_cast<double>(stepStart)).scaled;
                const float vel = panMode ? 0.8f : static_cast<float>(std::clamp(val, 0.05, 1.0));
                const float notePan = panMode ? static_cast<float>(std::clamp(val * 2.0 - 1.0, -1.0, 1.0)) : 0.0f;
                row.notes.push_back(MidiNoteEvent { rackStepPitch, stepStart, ticksPerStep, vel, notePan });
            }
        }
        else
        {
            for (auto& note : row.notes)
            {
                const double val = evaluateAutomationClip(clipData, static_cast<double>(note.start)).scaled;
                if (panMode)
                    note.pan = static_cast<float>(std::clamp(val * 2.0 - 1.0, -1.0, 1.0));
                else
                    note.velocity = static_cast<float>(std::clamp(val, 0.01, 1.0));
            }
        }

        juce::SystemClipboard::copyTextToClipboard(encodeAutomationStateJson(clipData));
        publishEdit(true);
        piano.repaint();
        noteLane.repaint();
        setStatus("Baked " + autoCh->name + (panMode ? " into step pan for " : " into step velocity for ")
                  + project.channels[static_cast<std::size_t>(targetChannelIdx)].name + ".");
        return;
    }

    juce::SystemClipboard::copyTextToClipboard(encodeAutomationStateJson(clipData));
    publishEdit(true);
    setStatus("Copied automation events JSON for " + autoCh->name + " to clipboard.");
}

void MainContentComponent::selectAutomationInPlaylist(int channelId)
{
    setPlaylistClipFocus(PlaylistComponent::ClipFocus::automation);
    showEditor(Pane::playlist);
    if (playlist.selectAutomationClip(channelId))
        setStatus("Selected automation clip in Playlist.");
    else
        setStatus("No instances of this automation clip are placed on the Playlist.");
}

std::optional<std::pair<AutomationTarget, double>> MainContentComponent::findLastTweakedVstTarget() const
{
    std::uint64_t bestSeq = 0;
    std::optional<std::pair<AutomationTarget, double>> best;

    for (const auto& ch : project.channels)
    {
        if (ch.instrument.kind == ProcessorKind::vst3 && ch.instrument.runtime)
        {
            const auto lt = ch.instrument.runtime->getLastTweaked();
            if (lt.paramIndex >= 0 && lt.seq > bestSeq)
            {
                bestSeq = lt.seq;
                auto* param = ch.instrument.runtime->cachedParameter(lt.paramIndex);
                const juce::String pName = param != nullptr ? param->getName(64) : ("Param " + juce::String(lt.paramIndex));
                const double val = param != nullptr ? static_cast<double>(param->getValue()) : static_cast<double>(lt.value);
                best = std::make_pair(
                    AutomationTarget { AutomationDomain::vst3Instrument, ch.id, -1, lt.paramIndex, -1, ch.name + ": " + pName },
                    std::clamp(val, 0.0, 1.0));
            }
        }
    }

    for (int busIdx = 0; busIdx < static_cast<int>(project.buses.size()); ++busIdx)
    {
        const auto& bus = project.buses[static_cast<std::size_t>(busIdx)];
        const juce::String busName = busIdx == 0 ? "Master" : ("Insert " + juce::String(busIdx));
        for (int slotIdx = 0; slotIdx < static_cast<int>(bus.effects.size()); ++slotIdx)
        {
            const auto& slot = bus.effects[static_cast<std::size_t>(slotIdx)];
            if (slot.kind == ProcessorKind::vst3 && slot.runtime)
            {
                const auto lt = slot.runtime->getLastTweaked();
                if (lt.paramIndex >= 0 && lt.seq > bestSeq)
                {
                    bestSeq = lt.seq;
                    auto* param = slot.runtime->cachedParameter(lt.paramIndex);
                    const juce::String pName = param != nullptr ? param->getName(64) : ("Param " + juce::String(lt.paramIndex));
                    const double val = param != nullptr ? static_cast<double>(param->getValue()) : static_cast<double>(lt.value);
                    best = std::make_pair(
                        AutomationTarget { AutomationDomain::vst3Effect, busIdx, slotIdx, lt.paramIndex, -1,
                                           busName + " " + slot.name + ": " + pName },
                        std::clamp(val, 0.0, 1.0));
                }
            }
        }
    }

    return best;
}

void MainContentComponent::showPlaylistToolsMenu()
{
    const auto lastTweaked = findLastTweakedVstTarget();
    const auto clips = listAutomationClipSummaries();

    juce::PopupMenu lastTweakedSub;
    if (lastTweaked.has_value())
    {
        lastTweakedSub.addSectionHeader(lastTweaked->first.displayName);
        addAutomationMenuItems(lastTweakedSub, clips, 9001, 9100);
    }
    else
    {
        lastTweakedSub.addItem(-1, "(No VST3 parameter tweaked yet)", false);
    }

    juce::PopupMenu menu;
    menu.addSubMenu("Last tweaked", lastTweakedSub);
    menu.addSeparator();
    menu.addItem(1, "Clear time selection", playlist.getTimeSelection().has_value());

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&playlistToolsButton),
        [safe = SafePointer(this), epoch = projectEpoch, lastTweaked, clips](int choice)
        {
            if (!safe || safe->projectEpoch != epoch || choice == 0)
                return;
            if (lastTweaked.has_value()
                && handleAutomationMenuChoice(choice, lastTweaked->first, clips,
                       [safe](const AutomationTarget& t) { safe->createAutomationClipForTarget(t); },
                       [safe](int autoId, const AutomationTarget& t) { safe->linkTargetToAutomationClip(autoId, t); },
                       9001, 9100))
                return;
            if (choice == 1)
                safe->playlist.clearTimeSelection();
        });
}

void MainContentComponent::repaintAllAutomationIndicators()
{
    rack.repaintAutomationIndicators();
    mixer.repaintAutomationIndicators();
    if (effectWindow)
        if (auto* ed = dynamic_cast<EffectEditor*>(effectWindow->getContentComponent()))
            ed->repaintAutomationIndicators();
    if (samplerWindow)
        samplerWindow->editor().repaintAutomationIndicators();
    if (hexionWindow)
        hexionWindow->editor().repaintAutomationIndicators();
}

void MainContentComponent::handleBackupDecision(storage::BackupDecision decision)
{
    if (decision == storage::BackupDecision::remind)
        setStatus("Reminder: Remember to save your project (Ctrl+S).");
    else if (decision == storage::BackupDecision::writeBackup)
        runBackup(false);
}

void MainContentComponent::runBackup(bool manualOverwrite)
{
    if (backupInFlight.load() && !manualOverwrite)
        return;
    if (backupWorker.joinable())
        backupWorker.join();

    capturePluginState();
    const auto dir = storage::BackupStore::resolveDirectory(fileSettings, projectFile);
    const auto projName = storage::BackupStore::projectNameFor(projectFile);
    const auto fileName = storage::BackupStore::fileName(projName, juce::Time::getCurrentTime(), manualOverwrite);

    juce::MemoryBlock bytes;
    if (const auto serResult = storage::ProjectSerializer::serialiseToMemory(project, dir, bytes); serResult.failed())
    {
        setStatus("Backup failed: " + serResult.getErrorMessage());
        return;
    }

    dirtySinceLastBackup = false;
    backupScheduler.markBackupWritten(storage::BackupScheduler::Clock::now());
    backupInFlight.store(true);

    const int maxKeep = fileSettings.maxBackups;
    auto* inFlight = &backupInFlight;
    backupWorker = std::jthread([safe = SafePointer(this), inFlight, dir, fileName, maxKeep, manualOverwrite, bytes = std::move(bytes)](std::stop_token) mutable
    {
        juce::File written;
        const auto res = storage::BackupStore::write(dir, fileName, bytes, &written);
        if (res.wasOk())
            storage::BackupStore::prune(dir, maxKeep);

        inFlight->store(false);

        juce::MessageManager::callAsync([safe, res, written, manualOverwrite]
        {
            if (!safe)
                return;
            if (res.failed())
                safe->setStatus("Backup failed: " + res.getErrorMessage());
            else
            {
                safe->syncBrowser();
                if (!manualOverwrite)
                    safe->setStatus("Autosaved backup: " + written.getFileName());
            }
        });
    });
}

void MainContentComponent::revertToLastBackup()
{
    if (mediaBusy)
        return;
    const auto latest = storage::BackupStore::latestFor(fileSettings, projectFile);
    if (!latest.has_value() || !latest->existsAsFile())
    {
        setStatus("No backup found for this project.");
        return;
    }
    confirmDiscard([safe = SafePointer(this), backupFile = *latest]
    {
        if (safe)
            safe->loadProjectFile(backupFile);
    });
}

void MainContentComponent::notifyRiskyOperation()
{
    handleBackupDecision(backupScheduler.beforeRiskyOperation(dirtySinceLastBackup));
}

void MainContentComponent::launchStartupExternalTools()
{
    const auto startupTools = storage::ExternalTools::toolsForMode(
        fileSettings, storage::ExternalLaunchMode::atStartup);
    int failed = 0;
    for (const auto& tool : startupTools)
        if (!storage::ExternalTools::launch(tool))
            ++failed;
    if (failed > 0)
        setStatus(juce::String(failed) + " startup external tool(s) could not be launched.");
}

void MainContentComponent::openFileInExternalEditor(const juce::File& file,
                                                    std::optional<storage::ExternalToolSlot> explicitTool)
{
    if (!file.existsAsFile())
    {
        setStatus("Audio file does not exist on disk.");
        return;
    }
    const auto tool = explicitTool.has_value() ? explicitTool : storage::ExternalTools::defaultAudioEditor(fileSettings);
    if (!tool.has_value())
    {
        setStatus("No external audio editor configured in Settings -> File.");
        return;
    }
    if (!storage::ExternalTools::launch(*tool, file))
        setStatus("Could not launch external tool: " + tool->executable.getFileName());
    else
        setStatus("Opened " + file.getFileName() + " in " + tool->displayName() + ".");
}

void MainContentComponent::resetAllSettings()
{
    fileSettings = {};
    backupScheduler.configure(fileSettings.autosave);
    storage::UserDataLayout::provision(fileSettings.resolvedUserDataFolder());
    themePreset = 0;
    themeOverrides = {};
    ribbonPrefs.resetAll();
    keyBindings = defaultShortcuts();
    autoInitializeControls = true;
    project.autoInitializeControls = true;
    applyWorkspaceTheme();
    applyRibbonPreferences();
    syncBrowser();
    setStatus("All preferences restored to defaults.");
    if (auto* w = settingsWindow.getComponent())
    {
        if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(w->getContentComponent()))
        {
            for (int i = 0; i < tabs->getNumTabs(); ++i)
                if (auto* fp = dynamic_cast<FileSettingsPanel*>(tabs->getTabContentComponent(i)))
                    fp->setState(fileSettings, directoryManager.getDirectories());
        }
        juce::MessageManager::callAsync([safe = SafePointer(this)]
        {
            if (safe)
                if (auto* win = safe->settingsWindow.getComponent())
                    win->exitModalState(0);
        });
    }
}

namespace
{
class TitleBarRibbonButton final : public juce::Button
{
public:
    TitleBarRibbonButton() : juce::Button("Ribbon Display Mode")
    {
        setTooltip("Ribbon display mode & icon density");
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        const auto& pal = workspace::colours(*this);
        const auto area = getLocalBounds().toFloat().reduced(2.0f, 3.0f);
        if (pressed)
        {
            g.setColour(pal.accent.withAlpha(0.24f));
            g.fillRoundedRectangle(area, 4.0f);
        }
        else if (hovered)
        {
            g.setColour(pal.raised);
            g.fillRoundedRectangle(area, 4.0f);
        }
        g.setColour(hovered ? pal.accent : pal.muted);
        const float cx = area.getCentreX();
        const float cy = area.getCentreY();
        g.drawRoundedRectangle(cx - 7.0f, cy - 5.0f, 14.0f, 10.0f, 1.5f, 1.25f);
        g.fillRect(cx - 5.5f, cy - 3.5f, 11.0f, 2.5f);
        g.drawLine(cx - 5.0f, cy + 2.0f, cx + 5.0f, cy + 2.0f, 1.1f);
    }
};
}

MainWindow::MainWindow(const juce::String& name, engine::AudioEngine& engine,
                       bool deferStartup, bool skipAudioDeviceReinit)
    : DocumentWindow(name, workspace::palettes.front().background, allButtons, false)
{
    setUsingNativeTitleBar(false);
    setTitleBarHeight(WorkspaceTheme::customTitleBarHeight);
    setTitleBarButtonsRequired(allButtons, false);
    setResizable(true, false);
    setResizeLimits(920, 535, 4096, 2160);
    centreWithSize(1300, 800);
    auto* content = new MainContentComponent(engine, deferStartup, skipAudioDeviceReinit);
    setContentOwned(content, false);
    setLookAndFeel(&content->workspaceTheme());
    setBackgroundColour(content->workspaceTheme().colours().background);

    ribbonModeButton = std::make_unique<TitleBarRibbonButton>();
    ribbonModeButton->onClick = [this]
    {
        if (auto* c = dynamic_cast<MainContentComponent*>(getContentComponent()))
            c->showRibbonModeMenu(ribbonModeButton.get());
    };
    juce::Component::addAndMakeVisible(ribbonModeButton.get());

    addToDesktop();
    content->attachPluginWindowHost(this);
    const auto logo = content->getHeaderLogo().isValid() ? content->getHeaderLogo() : brandIcon();
    if (auto* peer = getPeer())
        peer->setIcon(brandIcon());
    setIcon(logo);
    if (!deferStartup)
        revealFromSplash();
}

void MainWindow::revealFromSplash()
{
    setVisible(true);
    // Always open in fullscreen mode; centreWithSize(1300, 800) above preserves
    // the restore size when clicking the custom title bar's restore button.
    setFullScreen(true);
    resized();
    toFront(true);
}

MainContentComponent* MainWindow::contentComponent() noexcept
{
    return dynamic_cast<MainContentComponent*>(getContentComponent());
}

MainWindow::~MainWindow()
{
    ribbonModeButton.reset();
    setLookAndFeel(nullptr);
}

void MainWindow::resized()
{
    DocumentWindow::resized();
    if (ribbonModeButton != nullptr)
    {
        constexpr int buttonWidth = 36;
        const int rightEdge = getWidth() - 3 * buttonWidth - 6;
        ribbonModeButton->setBounds(rightEdge - 28, 4, 28, WorkspaceTheme::customTitleBarHeight - 8);
        ribbonModeButton->toFront(false);
    }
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
