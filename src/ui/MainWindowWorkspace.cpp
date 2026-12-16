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
                         { &movePianoSequence, 125 }, { &midiMappings, 38 }, { &noteSelection, 82 } }, { &pianoRuler, &noteLane, &pianoView },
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

    const auto addToSection = [this](RibbonSectionId id, std::initializer_list<juce::Component*> controls)
    {
        auto& body = topRibbon.sectionBody(id);
        for (auto* c : controls)
            body.addAndMakeVisible(*c);
    };

    const auto scaled = [this](int px) -> int
    {
        return static_cast<int>(std::round(static_cast<float>(px) * topRibbon.densityScale()));
    };

    addToSection(RibbonSectionId::project, { &fileButton, &projectTitle });
    topRibbon.configureSection(RibbonSectionId::project, { 120, 165, true }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, fileButton, scaled(54));
        projectTitle.setBounds(row.reduced(4, 0));
    });

    addToSection(RibbonSectionId::pattern, { &patternPicker, &newPattern, &duplicate, &rename, &bars });
    topRibbon.configureSection(RibbonSectionId::pattern, { 290, 396, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, patternPicker, scaled(124));
        place(row, newPattern, scaled(62));
        place(row, duplicate, scaled(74));
        place(row, rename, scaled(62));
        place(row, bars, scaled(72));
    });

    addToSection(RibbonSectionId::input, { &typingPiano, &typingOptions, &recordNotes });
    topRibbon.configureSection(RibbonSectionId::input, { 112, 122, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, typingPiano, scaled(38));
        place(row, typingOptions, scaled(38));
        place(row, recordNotes, scaled(38));
    });

    addToSection(RibbonSectionId::transport, { &playButton, &stopButton, &recordAudio, &outputVolume, &modeButton });
    topRibbon.configureSection(RibbonSectionId::transport, { 228, 256, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, playButton, scaled(42));
        place(row, stopButton, scaled(36));
        place(row, recordAudio, scaled(36));
        outputVolume.setBounds(row.removeFromLeft(scaled(74)));
        place(row, modeButton, scaled(36));
    });

    addToSection(RibbonSectionId::metronome, { &metronomeButton, &precountButton });
    topRibbon.configureSection(RibbonSectionId::metronome, { 76, 86, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, metronomeButton, scaled(38));
        place(row, precountButton, scaled(38));
    });

    addToSection(RibbonSectionId::tempo, { &bpm, &tapTempoButton, &position });
    topRibbon.configureSection(RibbonSectionId::tempo, { 186, 206, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, bpm, scaled(92));
        place(row, tapTempoButton, scaled(36));
        place(row, position, scaled(60));
    });

    addToSection(RibbonSectionId::monitor, { &audioMonitor });
    topRibbon.configureSection(RibbonSectionId::monitor, { 148, 210, true }, [this](juce::Rectangle<int> area)
    {
        audioMonitor.setBounds(area.reduced(1, 2));
    });

    addToSection(RibbonSectionId::settings, { &audioButton, &settingsButton });
    topRibbon.configureSection(RibbonSectionId::settings, { 76, 86, false }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, audioButton, scaled(38));
        place(row, settingsButton, scaled(38));
    });

    addToSection(RibbonSectionId::editors, { &editors[0], &editors[1], &editors[2], &editors[3] });
    topRibbon.configureSection(RibbonSectionId::editors, { 310, 396, true }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        const std::array tabWidths { scaled(108), scaled(98), scaled(90), scaled(74) };
        const int totalPref = tabWidths[0] + tabWidths[1] + tabWidths[2] + tabWidths[3];
        const int avail = juce::jmax(1, row.getWidth());
        for (std::size_t i = 0; i < editors.size(); ++i)
        {
            const int w = (avail >= totalPref)
                ? tabWidths[i]
                : juce::jmax(44, tabWidths[i] * avail / totalPref);
            place(row, editors[i], w);
        }
    });

    addToSection(RibbonSectionId::workspace, { &workspaceButton, &channelPanel, &libraryPanel, &maximiseEditor });
    topRibbon.configureSection(RibbonSectionId::workspace, { 280, 356, true }, [this, scaled](juce::Rectangle<int> area)
    {
        auto row = area.reduced(0, 1);
        place(row, workspaceButton, scaled(94));
        maximiseEditor.setBounds(row.removeFromRight(scaled(84)).reduced(3, 2));
        if (libraryPanel.isVisible())
            libraryPanel.setBounds(row.removeFromRight(scaled(76)).reduced(3, 2));
        if (channelPanel.isVisible())
            channelPanel.setBounds(row.removeFromRight(scaled(82)).reduced(3, 2));
    });

    topRibbon.setPreferences(ribbonPrefs);
    audioMonitor.setMode(ribbonPrefs.monitorMode);
    for (auto* iconBtn : { &playButton, &stopButton, &recordAudio, &modeButton,
                           &metronomeButton, &precountButton, &tapTempoButton,
                           &audioButton, &settingsButton,
                           &typingPiano, &typingOptions, &recordNotes, &midiMappings })
        iconBtn->setIconScale(topRibbon.densityScale());
}

void MainContentComponent::applyRibbonPreferences()
{
    topRibbon.setPreferences(ribbonPrefs);
    audioMonitor.setMode(ribbonPrefs.monitorMode);
    for (auto* iconBtn : { &playButton, &stopButton, &recordAudio, &modeButton,
                           &metronomeButton, &precountButton, &tapTempoButton,
                           &audioButton, &settingsButton,
                           &typingPiano, &typingOptions, &recordNotes, &midiMappings })
        iconBtn->setIconScale(topRibbon.densityScale());
    resized();
    saveWorkspaceSettings();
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
    panelToggle(libraryPanel, libraryExpanded, "the sample library");
    panelToggle(channelPanel, showInspector, "channel controls");
    libraryPanel.setVisible(!maximised);
    channelPanel.setVisible(inspectChannel);

    juce::Rectangle<int> ribbonBounds;
    switch (ribbonPrefs.displayMode)
    {
        case RibbonDisplayMode::Hidden:
            topRibbon.setVisible(false);
            break;
        case RibbonDisplayMode::Floating:
            topRibbon.setVisible(true);
            ribbonBounds = juce::Rectangle<int>(10, 6, juce::jmax(200, getWidth() - 20), topRibbon.preferredHeight());
            break;
        case RibbonDisplayMode::AutoHide:
            topRibbon.setVisible(true);
            space.removeFromTop(TopRibbonComponent::autoHideStripHeight);
            ribbonBounds = topRibbon.isAutoHideExpanded()
                ? juce::Rectangle<int>(10, 4, juce::jmax(200, getWidth() - 20), topRibbon.preferredHeight())
                : juce::Rectangle<int>(0, 0, getWidth(), TopRibbonComponent::autoHideStripHeight);
            break;
        case RibbonDisplayMode::AlwaysVisible:
        default:
            topRibbon.setVisible(true);
            ribbonBounds = space.removeFromTop(topRibbon.preferredHeight());
            break;
    }

    if (topRibbon.isVisible())
    {
        if (topRibbon.getBounds() == ribbonBounds)
            topRibbon.resized();
        else
            topRibbon.setBounds(ribbonBounds);
        if (ribbonPrefs.displayMode == RibbonDisplayMode::Floating
            || (ribbonPrefs.displayMode == RibbonDisplayMode::AutoHide && topRibbon.isAutoHideExpanded()))
            topRibbon.toFront(false);
    }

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
