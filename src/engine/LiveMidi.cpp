// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "LiveMidi.h"
#include "MidiScale.h"
#include <algorithm>

namespace musika::engine
{
struct LiveMidi::Input final : juce::MidiInputCallback
{
    Input(LiveMidi& service, juce::String id, unsigned number)
        : owner(service), identifier(std::move(id)), source(number) {}

    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override
    {
        using Kind = LiveMidiEvent::Kind;
        if (message.isNoteOnOrOff())
        {
            const auto pitch = message.getNoteNumber();
            const int velocity = message.isNoteOn() ? message.getVelocity() : 0;
            if (velocity > 0)
                notesReceived.fetch_add(1, std::memory_order_relaxed);
            owner.submit({ Kind::note, source, message.getChannel(), pitch, pitch, velocity }, identifier);
        }
        else if (message.isController())
        {
            const auto controller = message.getControllerNumber();
            if (controller == 120 || controller == 123)
                owner.submit({ Kind::releaseSource, source, message.getChannel() });
            else
                owner.submit({ Kind::control, source, message.getChannel(), controller, 0,
                               message.getControllerValue() });
        }
    }

    LiveMidi& owner;
    juce::String identifier;
    unsigned source;
    std::atomic<unsigned> notesReceived {};
    std::unique_ptr<juce::MidiInput> device;
};

LiveMidi::LiveMidi()
    : devicesChanged(juce::MidiDeviceListConnection::make([this] { refreshDevices(); }))
{
    setPitchScale(0, midiScales.front().mask);
}

LiveMidi::~LiveMidi()
{
    devicesChanged.reset();
    inputs.clear();
}

bool LiveMidi::Queue::push(const LiveMidiEvent& event, unsigned epoch) noexcept
{
    const auto write = fifo.write(1);
    if (write.blockSize1 == 0)
        return false;
    entries[static_cast<std::size_t>(write.startIndex1)] = { event, epoch };
    return true;
}

void LiveMidi::submit(LiveMidiEvent event, const juce::String& device)
{
    const juce::SpinLock::ScopedLockType lock(producer);
    event.time = juce::Time::getMillisecondCounterHiRes();
    event.target = target.load();
    if (event.kind == LiveMidiEvent::Kind::note && event.value > 0 && device.isNotEmpty())
    {
        int routed = 0;
        for (const auto& route : routes)
            if (route.device == device)
            {
                if (route.channel == event.channel)
                {
                    routed = route.target;
                    break;
                }
                if (route.channel == 0)
                    routed = route.target;
            }
        if (routed != 0)
            event.target = routed;
    }
    if (event.kind == LiveMidiEvent::Kind::note && event.value > 0 && event.source != LiveMidiEvent::keyboard
        && event.pitch >= 0 && event.pitch < static_cast<int>(hardwarePitches.size()))
        event.pitch = hardwarePitches[static_cast<std::size_t>(event.pitch)];
    const auto epoch = generation.load(std::memory_order_acquire);
    if (event.kind == LiveMidiEvent::Kind::note)
        lastNote.store(event.time, std::memory_order_relaxed);
    const auto audioAccepted = event.kind == LiveMidiEvent::Kind::control || !audioAvailable.load() || audio.push(event, epoch);
    const auto editorAccepted = editor.push(event, epoch);
    if (!audioAccepted || !editorAccepted)
        reset();
}

void LiveMidi::setRoutes(std::vector<MidiRoute> next)
{
    const juce::SpinLock::ScopedLockType lock(producer);
    routes.swap(next);
}

void LiveMidi::preview(int channelId, int pitch, int velocity)
{
    previewAt(channelId, pitch, velocity, 0.0f);
}

void LiveMidi::previewAt(int channelId, int pitch, int velocity, float startOffset)
{
    const juce::SpinLock::ScopedLockType lock(producer);
    if (!audioAvailable.load() || pitch < 0 || pitch > 127)
        return;
    const auto time = juce::Time::getMillisecondCounterHiRes();
    lastNote.store(time, std::memory_order_relaxed);
    if (!audio.push({ LiveMidiEvent::Kind::note, LiveMidiEvent::audition, 1, pitch, pitch,
                      velocity, channelId, time, std::clamp(startOffset, 0.0f, 0.99f) },
                    generation.load(std::memory_order_acquire)))
        reset();
}

void LiveMidi::setPitchScale(int root, std::uint16_t scale)
{
    const juce::SpinLock::ScopedLockType lock(producer);
    for (int pitch = 0; pitch < static_cast<int>(hardwarePitches.size()); ++pitch)
        hardwarePitches[static_cast<std::size_t>(pitch)] = snapMidiPitch(pitch, root, scale);
}

bool LiveMidi::read(Queue& queue, LiveMidiEvent& event) noexcept
{
    const auto epoch = generation.load(std::memory_order_acquire);
    if (queue.seen != epoch)
    {
        queue.seen = epoch;
        event = { LiveMidiEvent::Kind::reset };
        return true;
    }
    int first, firstSize, second, secondSize;
    queue.fifo.prepareToRead(queue.fifo.getNumReady(), first, firstSize, second, secondSize);
    for (int i = 0; i < firstSize + secondSize; ++i)
    {
        const auto index = i < firstSize ? first + i : second + i - firstSize;
        const auto& entry = queue.entries[static_cast<std::size_t>(index)];
        if (entry.generation == epoch)
        {
            event = entry.event;
            queue.fifo.finishedRead(i + 1);
            return true;
        }
    }
    queue.fifo.finishedRead(firstSize + secondSize);
    return false;
}

bool LiveMidi::activeRecently() const noexcept
{
    return juce::Time::getMillisecondCounterHiRes() - lastNote.load(std::memory_order_relaxed) < 300.0;
}

void LiveMidi::record(const LiveMidiEvent& input, unsigned number, double beat) noexcept
{
    const auto write = recordingFifo.write(1);
    if (write.blockSize1 == 0)
        failedRecording.store(number);
    else
        recordingEvents[static_cast<std::size_t>(write.startIndex1)] = { input, number, beat };
}

bool LiveMidi::readRecorded(RecordedEvent& event) noexcept
{
    const auto read = recordingFifo.read(1);
    if (read.blockSize1 == 0)
        return false;
    event = recordingEvents[static_cast<std::size_t>(read.startIndex1)];
    return true;
}

void LiveMidi::setEnabled(const juce::String& identifier, bool enable)
{
    if (enable)
        enabled.addIfNotAlreadyThere(identifier);
    else
    {
        enabled.removeString(identifier);
        rememberedNames.remove(juce::StringRef(identifier));
    }
    refreshDevices();
}

void LiveMidi::restoreEnabled(juce::StringArray identifiers)
{
    enabled = std::move(identifiers);
    refreshDevices();
}

const LiveMidi::Input* LiveMidi::findInput(const juce::String& identifier) const
{
    const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const auto& item) { return item->identifier == identifier; });
    return input == inputs.end() ? nullptr : input->get();
}

std::vector<LiveMidi::InputStatus> LiveMidi::inputStatuses() const
{
    using State = InputStatus::State;
    std::vector<InputStatus> result;
    for (const auto& device : availableInputs)
    {
        const auto* input = findInput(device.identifier);
        const auto state = input ? State::connected : enabled.contains(device.identifier) ? State::openFailed : State::disabled;
        result.push_back({ device.identifier, device.name, state,
                           input ? input->notesReceived.load(std::memory_order_relaxed) : 0 });
    }
    for (const auto& identifier : enabled)
        if (std::none_of(result.begin(), result.end(), [&](const auto& status) { return status.identifier == identifier; }))
            result.push_back({ identifier, rememberedNames.getValue(identifier, "Saved MIDI input"), State::disconnected });
    return result;
}

juce::String LiveMidi::identifierFor(unsigned source) const
{
    const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const auto& item) { return item->source == source; });
    return input == inputs.end() ? juce::String() : (*input)->identifier;
}

void LiveMidi::refreshDevices()
{
    availableInputs = juce::MidiInput::getAvailableDevices();
    std::erase_if(inputs, [&](const auto& input)
    {
        if (enabled.contains(input->identifier) && std::any_of(availableInputs.begin(), availableInputs.end(),
            [&](const auto& device) { return device.identifier == input->identifier; }))
            return false;
        input->device.reset();
        submit({ LiveMidiEvent::Kind::releaseSource, input->source });
        return true;
    });
    for (const auto& device : availableInputs)
        if (enabled.contains(device.identifier))
        {
            rememberedNames.set(device.identifier, device.name);
            if (findInput(device.identifier))
                continue;
            auto input = std::make_unique<Input>(*this, device.identifier, nextSource++);
            input->device = juce::MidiInput::openDevice(device.identifier, input.get());
            if (input->device)
            {
                input->device->start();
                inputs.push_back(std::move(input));
            }
        }
}
}
