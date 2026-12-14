// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MainWindow.h"
#include "ViewportLayout.h"
#include <algorithm>
#include <numeric>

namespace musika::ui
{
namespace
{
void place(juce::Rectangle<int>& row, juce::Component& control, int width)
{
    control.setBounds(row.removeFromLeft(width).reduced(3, 3));
}

void panelToggle(juce::TextButton& button, bool expanded, const juce::String& name)
{
    button.setToggleState(expanded, juce::dontSendNotification);
    button.setTooltip((expanded ? "Collapse " : "Expand ") + name);
    button.setTitle(button.getTooltip());
}
}

MainContentComponent::PaneToolbar::PaneToolbar()
{
    setViewedComponent(&strip, false);
    setScrollBarsShown(false, true);
    setScrollBarThickness(6);
}

MainContentComponent::PaneToolbar::~PaneToolbar()
{
    setViewedComponent(nullptr, false);
}

void MainContentComponent::PaneToolbar::setItems(std::initializer_list<Item> controls)
{
    items.assign(controls);
    for (const auto& [control, width] : items)
        strip.addAndMakeVisible(*control);
}

void MainContentComponent::PaneToolbar::resized()
{
    const int toolsWidth = std::accumulate(items.begin(), items.end(), 0,
        [](int width, const Item& item) { return width + item.second; });
    strip.setSize(std::max(toolsWidth, getWidth()), 30);
    juce::Viewport::resized();
    auto row = strip.getLocalBounds();
    for (const auto& [control, width] : items)
        place(row, *control, width);
}

void MainContentComponent::setupWorkspace()
{
    const auto addPane = [this](Pane pane, std::initializer_list<PaneToolbar::Item> tools,
                                std::initializer_list<juce::Component*> children, auto layout)
    {
        auto& body = editorsWorkspace.content(pane);
        auto& toolbar = paneTools[static_cast<std::size_t>(pane)];
        toolbar.setItems(tools);
        body.setWantsKeyboardFocus(true);
        body.addAndMakeVisible(toolbar);
        for (auto* child : children)
            body.addAndMakeVisible(*child);
        editorsWorkspace.setContentLayout(pane, [&toolbar, layout](juce::Rectangle<int> area)
        {
            toolbar.setBounds(area.removeFromTop(std::min(36, area.getHeight())));
            layout(area);
        });
    };

    addPane(Pane::rack, { { &rackFilter, 105 }, { &addInstrumentButton, 113 }, { &addRackAudio, 89 },
                         { &moveSequenceButton, 125 }, { &stepParameters, 123 }, { &stepParameter, 84 } }, { &rackView },
        [this](juce::Rectangle<int> area)
        {
            rackView.setBounds(area);
            fillViewport(rack, rackView, rack.contentWidth(), rack.contentHeight());
        });
    addPane(Pane::piano, { { &drawNotes, 36 }, { &selectNotes, 36 }, { &splitNotes, 36 },
                         { &stepEntryButton, 82 }, { &stepBack, 48 }, { &stepForward, 98 }, { &chordPicker, 156 },
                         { &pianoSnap, 68 }, { &pianoZoom, 67 }, { &velocityPanel, 72 }, { &notePanPanel, 72 },
                         { &duplicateNotes, 78 }, { &deleteNotes, 60 }, { &addPianoInstrument, 113 },
                         { &movePianoSequence, 125 }, { &noteSelection, 82 } }, { &pianoRuler, &noteLane, &pianoView },
        [this](juce::Rectangle<int> area)
        {
            const bool canPan = selectedChannel < 0
                || project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind != engine::ProcessorKind::vst3;
            const bool panLane = canPan && activeNoteControl == PianoRollComponent::NoteControl::pan;
            panelToggle(velocityPanel, noteControlsExpanded && !panLane, "the velocity lane");
            panelToggle(notePanPanel, noteControlsExpanded && panLane, "the note pan lane");
            notePanPanel.setEnabled(canPan);
            if (!canPan)
                notePanPanel.setTooltip("Use the Channel panel to pan a VST3 instrument.");
            piano.setNoteControl(panLane ? PianoRollComponent::NoteControl::pan : PianoRollComponent::NoteControl::velocity);
            pianoRuler.setBounds(area.removeFromTop(std::min(23, area.getHeight())));
            const int laneHeight = noteControlsExpanded ? std::clamp(area.getHeight() - 85, 0, 61) : 0;
            noteLane.setVisible(laneHeight > 0);
            noteLane.setBounds(area.removeFromBottom(laneHeight));
            pianoView.setBounds(area);
            fillViewport(piano, pianoView, PianoRollComponent::keyWidth + workingPattern.getBars() * 4 * piano.pixelsPerBeat,
                         PianoRollComponent::rows * PianoRollComponent::rowHeight);
            noteLane.repaint();
        });
    addPane(Pane::playlist, { { &playlistSnap, 73 }, { &playlistZoom, 73 }, { &addLane, 72 },
                              { &playlistClipFocus, 108 }, { &playlistStepMode, 54 },
                              { &playlistSlideMode, 56 }, { &playlistToolsButton, 62 } }, { &playlistView },
        [this](juce::Rectangle<int> area)
        {
            playlistView.setBounds(area);
            playlist.fit();
        });
    addPane(Pane::mixer, { { &addInsert, 85 }, { &clearMixerSolo, 93 } }, { &mixer }, [this](juce::Rectangle<int> area)
    {
        mixer.setBounds(area);
    });

    editorsWorkspace.onLayoutChanged = [this]
    {
        if (!rackView.isShowing())
            rack.cancelInteraction();
        resized();
        updateWorkspaceNavigation();
        saveWorkspaceSettings();
    };
    editorsWorkspace.onFocusChanged = [this] { updateWorkspaceNavigation(); };
}

void MainContentComponent::LibrarySplitter::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    const float cx = static_cast<float>(getWidth()) * 0.5f;
    g.setColour(palette.line.withAlpha(0.75f));
    g.drawLine(cx, 12.0f, cx, static_cast<float>(getHeight() - 12), 1.5f);
}

void MainContentComponent::resized()
{
    constexpr int gap = 10;
    const bool maximised = editorsWorkspace.isMaximised();
    const bool inspectChannel = !maximised && (editorsWorkspace.isOpen(Pane::rack) || editorsWorkspace.isOpen(Pane::piano));
    const bool showInspector = inspectChannel && channelExpanded;
    const bool showLibrary = !maximised && libraryExpanded;
    auto space = getLocalBounds();
    auto transport = space.removeFromTop(56).reduced(11, 9);
    transport.removeFromLeft(120);
    place(transport, fileButton, 58);
    constexpr int iconWidth = 40, playWidth = 46, volumeWidth = 78, tempoWidth = 96, positionWidth = 61;
    auto controls = transport.removeFromRight(playWidth + 8 * iconWidth + volumeWidth + tempoWidth + positionWidth);
    place(controls, playButton, playWidth);
    place(controls, stopButton, iconWidth);
    place(controls, recordAudio, iconWidth);
    outputVolume.setBounds(controls.removeFromLeft(volumeWidth));
    place(controls, modeButton, iconWidth);
    place(controls, metronomeButton, iconWidth);
    place(controls, precountButton, iconWidth);
    place(controls, bpm, tempoWidth);
    place(controls, tapTempoButton, iconWidth);
    place(controls, position, positionWidth);
    place(controls, audioButton, iconWidth);
    place(controls, settingsButton, iconWidth);
    projectTitle.setBounds(transport.reduced(7, 0));

    navigationBounds = space.removeFromTop(43);
    auto navigation = navigationBounds.reduced(11, 5);
    constexpr std::array tabWidths { 116, 105, 95, 78 };
    for (std::size_t i = 0; i < editors.size(); ++i)
        place(navigation, editors[i], tabWidths[i]);
    place(navigation, workspaceButton, 100);
    maximiseEditor.setBounds(navigation.removeFromRight(91).reduced(3, 3));
    panelToggle(libraryPanel, libraryExpanded, "the sample library");
    panelToggle(channelPanel, showInspector, "channel controls");
    libraryPanel.setBounds(navigation.removeFromRight(80).reduced(3, 3));
    libraryPanel.setVisible(!maximised);
    channelPanel.setVisible(inspectChannel);
    channelPanel.setBounds(navigation.removeFromRight(86).reduced(3, 3));

    footerBounds = space.removeFromBottom(28);
    auto footer = footerBounds.reduced(12, 2);
    outputStatus.setBounds(footer.removeFromRight(110));
    midiActivity.setBounds(footer.removeFromRight(103));
    if (exporting)
        cancelExport.setBounds(footer.removeFromRight(121).reduced(3, 1));
    status.setBounds(footer);

    space.reduce(12, gap);
    sidebarBounds = {};
    browser.setVisible(showLibrary);
    librarySplitter.setVisible(showLibrary);
    if (showLibrary)
    {
        const int maxSidebar = std::max(220, std::min(380, getWidth() / 3));
        const int width = juce::jlimit(220, maxSidebar, getWidth() < 1040 ? std::min(libraryWidth, 248) : libraryWidth);
        sidebarBounds = space.removeFromLeft(width);
        browser.setBounds(sidebarBounds.reduced(4));
        librarySplitter.setBounds(space.removeFromLeft(gap));
    }

    headerBounds = space.removeFromTop(35);
    auto header = headerBounds.reduced(6, 0);
    place(header, patternPicker, 134);
    place(header, newPattern, 66);
    place(header, duplicate, 78);
    place(header, rename, 66);
    place(header, bars, 77);
    for (auto* button : { &typingPiano, &typingOptions, &recordNotes, &midiMappings })
        place(header, *button, 40);
    space.removeFromTop(gap);

    inspectorBounds = {};
    if (showInspector)
    {
        inspectorBounds = space.removeFromRight(170);
        space.removeFromRight(gap);
        auto inspector = inspectorBounds.reduced(10, 7);
        const auto stack = [&inspector](juce::Component& control, int height)
        {
            control.setBounds(inspector.removeFromTop(height).reduced(0, 2));
        };
        stack(inspectorTitle, 32);
        stack(channelPicker, 33);
        stack(mute, 29);
        stack(gain, 33);
        stack(pan, 33);
        stack(routingTitle, 23);
        stack(routing, 33);
        inspector.removeFromTop(5);
        stack(relink, 32);
        stack(openSamplerButton, 30);
        stack(sampleStatus, 25);
    }
    for (auto* control : std::initializer_list<juce::Component*> {
         &inspectorTitle, &channelPicker, &mute, &gain, &pan, &routingTitle, &routing, &relink, &openSamplerButton, &sampleStatus })
        control->setVisible(showInspector);

    if (editorsWorkspace.getBounds() == space)
        editorsWorkspace.resized();
    else
        editorsWorkspace.setBounds(space);
    repaint();
}

void MainContentComponent::updateWorkspaceNavigation()
{
    const bool maximised = editorsWorkspace.isMaximised();
    maximiseEditor.setEnabled(editorsWorkspace.active().has_value());
    maximiseEditor.setButtonText(maximised ? "Restore" : "Maximise");
    maximiseEditor.setToggleState(maximised, juce::dontSendNotification);
    maximiseEditor.setTooltip(maximised ? "Restore the workspace layout" : "Maximise the active pane");
    for (const auto pane : Workspace::panes)
    {
        auto& button = editors[static_cast<std::size_t>(pane)];
        button.setToggleState(editorsWorkspace.active() == pane, juce::dontSendNotification);
        button.setTooltip(juce::String(editorsWorkspace.isOpen(pane) ? "Focus " : "Open ") + Workspace::name(pane));
    }
}

void MainContentComponent::showEditor(Pane pane)
{
    editorsWorkspace.show(pane);
    if (pane == Pane::piano && piano.isShowing())
        piano.grabKeyboardFocus();
    else if (editorsWorkspace.content(pane).isShowing())
        editorsWorkspace.content(pane).grabKeyboardFocus();
}

void MainContentComponent::openChannelPiano(int channel, engine::Tick tick)
{
    if (!juce::isPositiveAndBelow(channel, static_cast<int>(project.channels.size())) || piano.isEditing())
        return;
    if (channel != selectedChannel)
        selectChannel(channel);
    showEditor(Pane::piano);
    piano.reveal(tick);
}

void MainContentComponent::refreshRack()
{
    using Parameter = ChannelRackComponent::StepParameter;
    const bool instrumentsVisible = rack.getFilter() != ChannelRackComponent::Filter::audio;
    const auto panId = static_cast<int>(Parameter::pan);
    const bool canPan = rack.canEditStepPan();
    stepParameter.setItemEnabled(panId, canPan);
    if (!canPan && stepParameter.getSelectedId() == panId)
        stepParameter.setSelectedId(static_cast<int>(Parameter::velocity), juce::dontSendNotification);
    stepParameters.setEnabled(instrumentsVisible && selectedChannel >= 0);
    stepParameter.setEnabled(stepParameters.isEnabled() && stepParameters.getToggleState());
    rack.setStepParameters(stepParameters.getToggleState(), static_cast<Parameter>(stepParameter.getSelectedId()));
    fillViewport(rack, rackView, rack.contentWidth(), rack.contentHeight());
    rack.refreshRows();
}

void MainContentComponent::setRackFilter(ChannelRackComponent::Filter filter)
{
    rack.setFilter(filter);
    rackFilter.setSelectedId(static_cast<int>(filter), juce::dontSendNotification);
    refreshRack();
    updateMoveSequenceControl();
    rackView.setViewPosition(0, 0);
}

void MainContentComponent::revealRackRow(int y)
{
    if (y >= 0)
        rackView.setViewPosition(0, y);
}
}
