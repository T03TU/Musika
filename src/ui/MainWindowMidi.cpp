#include "MainWindow.h"
#include <algorithm>

namespace musika::ui
{
using namespace engine;

namespace
{
class MidiSettingsPanel final : public juce::Component, private juce::Timer
{
public:
    MidiSettingsPanel(LiveMidi& service, std::function<void()> onChange)
        : midi(service), changed(std::move(onChange))
    {
        addAndMakeVisible(status);
        addAndMakeVisible(list);
        list.setViewedComponent(&rows, false);
        refresh();
        startTimerHz(4);
    }

    ~MidiSettingsPanel() override
    {
        list.setViewedComponent(nullptr, false);
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(12);
        status.setBounds(bounds.removeFromTop(28));
        list.setBounds(bounds);
        rows.setSize(std::max(0, list.getMaximumVisibleWidth()), static_cast<int>(buttons.size()) * 32);
        for (std::size_t i = 0; i < buttons.size(); ++i)
            buttons[i]->setBounds(0, static_cast<int>(i) * 32, rows.getWidth(), 32);
    }

private:
    struct DeviceRow
    {
        juce::String id, name;
        bool enabled {}, connected {};
        bool operator==(const DeviceRow&) const = default;
    };

    void timerCallback() override { refresh(); }

    void refresh()
    {
        std::vector<DeviceRow> next;
        for (const auto& device : juce::MidiInput::getAvailableDevices())
            next.push_back({ device.identifier, device.name, midi.enabledIdentifiers().contains(device.identifier),
                             midi.isConnected(device.identifier) });
        for (const auto& id : midi.enabledIdentifiers())
            if (std::none_of(next.begin(), next.end(), [&](const auto& row) { return row.id == id; }))
                next.push_back({ id, "Disconnected input (" + id + ")", true, false });
        status.setText(next.empty() ? "Connect a MIDI controller to get started."
            : midi.activeRecently() ? "MIDI notes received" : "Enable the MIDI inputs you want to play.",
            juce::dontSendNotification);
        if (next == shown)
            return;
        shown = std::move(next);
        buttons.clear();
        for (const auto& row : shown)
        {
            auto name = row.name;
            if (row.enabled && !row.connected && !name.startsWith("Disconnected input"))
                name += " (unavailable)";
            auto button = std::make_unique<juce::ToggleButton>(name);
            auto* control = button.get();
            button->setToggleState(row.enabled, juce::dontSendNotification);
            button->onClick = [this, control, id = row.id]
            {
                midi.setEnabled(id, control->getToggleState());
                changed();
            };
            rows.addAndMakeVisible(*button);
            buttons.push_back(std::move(button));
        }
        resized();
    }

    LiveMidi& midi;
    std::function<void()> changed;
    juce::Label status;
    juce::Viewport list;
    juce::Component rows;
    std::vector<DeviceRow> shown;
    std::vector<std::unique_ptr<juce::ToggleButton>> buttons;
};
}

void MainContentComponent::showDeviceSettings(bool midiTab)
{
    releaseTypingKeys(true);
    auto tabs = std::make_unique<juce::TabbedComponent>(juce::TabbedButtonBar::TabsAtTop);
    const auto colour = theme.colours().panel;
    tabs->addTab("Audio", colour, new juce::AudioDeviceSelectorComponent(audioEngine.getDeviceManager(), 0, 0, 1, 2,
                                                                       false, false, true, false), true);
    tabs->addTab("MIDI Inputs", colour, new MidiSettingsPanel(audioEngine.getLiveMidi(), [safe = SafePointer(this)]
    {
        if (safe)
            safe->saveWorkspaceSettings();
    }), true);
    tabs->setCurrentTabIndex(midiTab ? 1 : 0);
    tabs->setSize(505, 410);
    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Audio Settings";
    dialog.dialogBackgroundColour = colour;
    dialog.content.setOwned(tabs.release());
    dialog.componentToCentreAround = this;
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.launchAsync();
}

void MainContentComponent::showTypingOptions()
{
    releaseTypingKeys(true);
    juce::PopupMenu octave, velocity, menu, layouts, roots, scales;
    for (int i = 2; i <= 8; ++i)
        octave.addItem(i, "C" + juce::String(i), true, typingOctave == i);
    for (const int value : { 25, 50, 75, 100, 127 })
        velocity.addItem(200 + value, juce::String(value), true, typingVelocity == value);
    menu.addSubMenu("Base octave", octave);
    menu.addSubMenu("Typing velocity", velocity);
    constexpr std::array layoutNames { "Chromatic", "Scale", "Major triads", "Minor triads", "4 × 4 drum pads" };
    for (int i = 0; i < static_cast<int>(layoutNames.size()); ++i)
        layouts.addItem(100 + i, layoutNames[static_cast<std::size_t>(i)], true, i == static_cast<int>(typingLayout));
    menu.addSubMenu("Typing layout", layouts);
    constexpr std::array rootNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < static_cast<int>(rootNames.size()); ++i)
        roots.addItem(400 + i, rootNames[static_cast<std::size_t>(i)], true, i == midiRoot);
    menu.addSubMenu("Scale root", roots);
    for (int i = 0; i < static_cast<int>(midiScales.size()); ++i)
        scales.addItem(500 + i, midiScales[static_cast<std::size_t>(i)].name, true, i == midiScale);
    menu.addSubMenu("Scale", scales);
    menu.addItem(1001, "Snap incoming notes to scale", true, snapIncoming);
    menu.addItem(1000, "Quantize recorded note starts", true, quantizeRecording);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&typingOptions),
        [safe = SafePointer(this)](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice == 1000)
                safe->quantizeRecording = !safe->quantizeRecording;
            else if (choice == 1001)
                safe->snapIncoming = !safe->snapIncoming;
            else if (choice >= 500)
                safe->midiScale = choice - 500;
            else if (choice >= 400)
                safe->midiRoot = choice - 400;
            else if (choice >= 200)
                safe->typingVelocity = choice - 200;
            else if (choice >= 100)
                safe->typingLayout = static_cast<TypingLayout>(choice - 100);
            else if (choice <= 8)
                safe->typingOctave = choice;
            safe->applyMidiScale();
            safe->saveWorkspaceSettings();
        });
}

void MainContentComponent::applyMidiScale()
{
    piano.scaleRoot = midiRoot;
    piano.scaleMask = midiScales[static_cast<std::size_t>(midiScale)].mask;
    audioEngine.getLiveMidi().setPitchScale(midiRoot, snapIncoming ? piano.scaleMask : midiScales.front().mask);
    piano.repaint();
}

void MainContentComponent::toggleTypingPiano()
{
    const bool enabled = !typingPiano.getToggleState();
    typingPiano.setToggleState(enabled, juce::dontSendNotification);
    if (!enabled)
        releaseTypingKeys(true);
    else if (selectedChannel < 0)
        setStatus("Select or add an instrument to play.");
}

void MainContentComponent::toggleStepEntry()
{
    if (stepEntry.isArmed())
    {
        disarmStepEntry();
        return;
    }
    if (sequencer().isPlaying() || piano.isEditing())
    {
        setStatus("Pause playback and finish editing before arming step entry.");
        return;
    }
    if (selectedChannel < 0)
    {
        setStatus("Select or add an instrument before arming step entry.");
        return;
    }
    finishRecording();
    if (sequencer().isSongMode())
        sequencer().setSongMode(false);
    showEditor(Pane::piano);
    seekStepEntry(toTicks(sequencer().position()));
}

void MainContentComponent::disarmStepEntry()
{
    if (!stepEntry.isArmed())
        return;
    stepEntry.disarm();
    refreshStepEntry();
}

void MainContentComponent::seekStepEntry(Tick tick)
{
    stepInputSince = juce::Time::getMillisecondCounterHiRes();
    stepEntry.seek(tick, piano.snap, workingPattern.length());
    refreshStepEntry();
}

void MainContentComponent::navigateStepEntry(bool forward)
{
    drainMidiInput();
    if (!stepEntry.isArmed())
        return;
    if (forward)
        stepEntry.forward();
    else
        stepEntry.backward();
    refreshStepEntry();
}

void MainContentComponent::refreshStepEntry()
{
    const auto previous = piano.stepCursor;
    piano.stepCursor = stepEntry.position();
    piano.stepPreview = stepEntry.pending();
    stepEntryButton.setToggleState(stepEntry.isArmed(), juce::dontSendNotification);
    stepBack.setEnabled(stepEntry.isArmed());
    stepForward.setEnabled(stepEntry.isArmed());
    if (piano.stepCursor && previous != piano.stepCursor)
        piano.reveal(*piano.stepCursor);
    piano.repaint();
    pianoRuler.repaint();
}

void MainContentComponent::drainMidiInput()
{
    LiveMidiEvent event;
    bool changed = false;
    bool missingTarget = false;
    auto& midi = audioEngine.getLiveMidi();
    for (int i = 0; i < 2048 && midi.readEditor(event); ++i)
    {
        if (event.kind == LiveMidiEvent::Kind::control)
        {
            handleMidiControl(event);
            continue;
        }
        if (event.kind == LiveMidiEvent::Kind::note && event.value > 0 && event.target == 0)
            missingTarget = true;
        if (!stepEntry.isArmed() || piano.isEditing() || isCurrentlyBlockedByAnotherModalComponent() || (event.time < stepInputSince
            && event.kind != LiveMidiEvent::Kind::reset))
            continue;
        if (event.kind == LiveMidiEvent::Kind::note && event.value > 0
            && (selectedChannel < 0 || event.target != project.channels[static_cast<std::size_t>(selectedChannel)].id))
            continue;
        const auto before = stepEntry.position();
        const auto notes = stepEntry.input(event);
        if (!notes.empty() && !piano.writeInputNotes(notes, true))
            seekStepEntry(*before);
        changed = true;
    }
    if (changed)
        refreshStepEntry();
    if (missingTarget)
        setStatus("Select or add an instrument to play.");
}

void MainContentComponent::toggleRecording()
{
    if (recording)
    {
        finishRecording();
        return;
    }
    if (selectedChannel < 0 || sequencer().isSongMode() || sequencer().isPlaying() || piano.isEditing()
        || audioEngine.getDeviceManager().getCurrentAudioDevice() == nullptr)
    {
        setStatus("Select an instrument, enable audio output, and pause in Pattern mode to arm recording.");
        return;
    }
    disarmStepEntry();
    auto& midi = audioEngine.getLiveMidi();
    drainRecording();
    midi.setRecordedThrough(sequencer().position());
    if (++nextTake == 0)
        ++nextTake;
    recording.emplace(nextTake, project.channels[static_cast<std::size_t>(selectedChannel)].id,
                      workingPattern.length(), quantizeRecording ? piano.snap : 1);
    midi.setRecordingTake(nextTake);
    recordNotes.setToggleState(true, juce::dontSendNotification);
    setStatus("Note recording armed. Press Play to start recording.");
}

void MainContentComponent::drainRecording()
{
    LiveMidi::RecordedEvent captured;
    auto& midi = audioEngine.getLiveMidi();
    while (midi.readRecorded(captured))
        if (recording)
            recording->input(captured);
}

void MainContentComponent::finishRecording()
{
    if (!recording)
        return;
    auto& midi = audioEngine.getLiveMidi();
    midi.setRecordingTake(0);
    drainRecording();
    recording->finish(midi.recordedThrough());
    const bool failed = recording->failed || midi.failedTake() == recording->id;
    auto notes = std::move(recording->notes);
    recording.reset();
    recordNotes.setToggleState(false, juce::dontSendNotification);
    if (failed)
        setStatus("The MIDI take exceeded recording capacity and was discarded.");
    else if (notes.empty())
        setStatus("Note recording disarmed.");
    else
    {
        piano.finishInteraction();
        if (piano.writeInputNotes(notes, false))
            setStatus("Recorded " + juce::String(static_cast<int>(notes.size())) + " notes.");
    }
}

bool MainContentComponent::canPlayTypingKeys(juce::Component* focus) const
{
    return focus != nullptr && (focus == this || isParentOf(focus))
        && !isCurrentlyBlockedByAnotherModalComponent()
        && dynamic_cast<juce::TextEditor*>(focus) == nullptr
        && dynamic_cast<juce::ComboBox*>(focus) == nullptr;
}

void MainContentComponent::globalFocusChanged(juce::Component* focus)
{
    if (!canPlayTypingKeys(focus))
        releaseTypingKeys(true);
    if (isCurrentlyBlockedByAnotherModalComponent())
        if (const auto stepTick = stepEntry.position(); stepTick && !stepEntry.pending().empty())
            seekStepEntry(*stepTick);
}

bool MainContentComponent::firstMidiCommandPress(int key)
{
    if (std::find(midiCommandKeys.begin(), midiCommandKeys.end(), key) != midiCommandKeys.end())
        return false;
    midiCommandKeys.push_back(key);
    return true;
}

bool MainContentComponent::keyStateChanged(bool isKeyDown)
{
    if (!isKeyDown)
        releaseTypingKeys(false);
    return false;
}

void MainContentComponent::releaseTypingKeys(bool all)
{
    std::erase_if(midiCommandKeys, [](int key) { return !juce::KeyPress::isKeyCurrentlyDown(key); });
    auto& midi = audioEngine.getLiveMidi();
    if (all)
    {
        if (heldTypingKeys.any())
            midi.submit({ LiveMidiEvent::Kind::releaseSource, LiveMidiEvent::keyboard });
        heldTypingKeys.reset();
        return;
    }
    bool released = false;
    for (std::size_t i = 0; i < typingPianoKeys.size(); ++i)
        if (heldTypingKeys.test(i) && !juce::KeyPress::isKeyCurrentlyDown(typingPianoKeys[i].code))
        {
            heldTypingKeys.reset(i);
            for (int voice = 0; voice < 3; ++voice)
                midi.submit({ LiveMidiEvent::Kind::note, LiveMidiEvent::keyboard, 0, static_cast<int>(i) * 3 + voice });
            released = true;
        }
    if (released)
        drainMidiInput();
}

bool MainContentComponent::handleMidiKey(const juce::KeyPress& key)
{
    if (key.getModifiers().withoutMouseButtons().getRawFlags() != 0
        || !canPlayTypingKeys(getCurrentlyFocusedComponent()))
        return false;
    const auto code = key.getKeyCode();
    if (stepEntry.isArmed() && (code == juce::KeyPress::numberPadMultiply || code == juce::KeyPress::numberPadDivide))
    {
        if (firstMidiCommandPress(code))
            navigateStepEntry(code == juce::KeyPress::numberPadMultiply);
        return true;
    }
    if (!typingPiano.getToggleState())
        return false;
    if (code >= juce::KeyPress::numberPad2 && code <= juce::KeyPress::numberPad8)
    {
        if (firstMidiCommandPress(code))
        {
            typingOctave = 2 + code - juce::KeyPress::numberPad2;
            setStatus("Typing piano octave C" + juce::String(typingOctave));
            saveWorkspaceSettings();
        }
        return true;
    }
    const auto mapped = std::find_if(typingPianoKeys.begin(), typingPianoKeys.end(),
        [code](const auto& candidate) { return candidate.code == code; });
    if (mapped == typingPianoKeys.end())
        return false;
    const auto pitches = typingPitches(*mapped, typingOctave, typingLayout, midiRoot, piano.scaleMask, snapIncoming);
    if (pitches.front() < 0)
        return false;
    const auto index = static_cast<std::size_t>(mapped - typingPianoKeys.begin());
    if (!heldTypingKeys.test(index))
    {
        heldTypingKeys.set(index);
        if (selectedChannel < 0)
            setStatus("Select or add an instrument to play.");
        else
        {
            for (int voice = 0; voice < static_cast<int>(pitches.size()) && pitches[static_cast<std::size_t>(voice)] >= 0; ++voice)
                audioEngine.getLiveMidi().submit({ LiveMidiEvent::Kind::note, LiveMidiEvent::keyboard, 0,
                                                  static_cast<int>(index) * 3 + voice,
                                                  pitches[static_cast<std::size_t>(voice)], typingVelocity });
            drainMidiInput();
        }
    }
    return true;
}
}
