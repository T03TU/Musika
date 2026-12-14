// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <vector>
#include "MidiMapping.h"

namespace musika::engine
{
struct LiveMidiEvent
{
    enum class Kind { note, control, releaseSource, reset };
    static constexpr unsigned keyboard = 1;
    static constexpr unsigned audition = static_cast<unsigned>(-1);

    Kind kind { Kind::note };
    unsigned source {};
    int channel {}, key {}, pitch {}, value {}, target {};
    double time {};
    float startOffset { 0.0f };

    bool sameKey(const LiveMidiEvent& other) const noexcept
    {
        return source == other.source && channel == other.channel && key == other.key;
    }
};

// MIDI callbacks and the keyboard share a serialized producer. Audio and UI each
// have their own bounded inbox and never take the producer lock to read it.
class LiveMidi
{
public:
    struct RecordedEvent
    {
        LiveMidiEvent input;
        unsigned take {};
        double beat {};
    };

    struct InputStatus
    {
        enum class State { disabled, connected, openFailed, disconnected };
        juce::String identifier, name;
        State state {};
        unsigned notesReceived {};
        bool isEnabled() const noexcept { return state != State::disabled; }
    };

    LiveMidi();
    ~LiveMidi();

    void setTarget(int channelId) noexcept { target.store(channelId); }
    void setPitchScale(int root, std::uint16_t scale);
    void setAudioAvailable(bool available) noexcept { audioAvailable.store(available); reset(); }
    void submit(LiveMidiEvent event, const juce::String& device = {});
    void preview(int channelId, int pitch, int velocity);
    void previewAt(int channelId, int pitch, int velocity, float startOffset);
    void setRoutes(std::vector<MidiRoute> next);
    void reset() noexcept { generation.fetch_add(1, std::memory_order_acq_rel); }
    bool readAudio(LiveMidiEvent& event) noexcept { return read(audio, event); }
    bool readEditor(LiveMidiEvent& event) noexcept { return read(editor, event); }
    bool activeRecently() const noexcept;
    unsigned recordingTake() const noexcept { return take.load(); }
    void setRecordingTake(unsigned number) noexcept { take.store(number); }
    double recordedThrough() const noexcept { return takeBeat.load(); }
    void setRecordedThrough(double beat) noexcept { takeBeat.store(beat); }
    void record(const LiveMidiEvent&, unsigned number, double beat) noexcept;
    bool readRecorded(RecordedEvent&) noexcept;
    unsigned failedTake() const noexcept { return failedRecording.load(); }

    void setEnabled(const juce::String& identifier, bool enabled);
    void restoreEnabled(juce::StringArray identifiers);
    void refreshDevices();
    const juce::StringArray& enabledIdentifiers() const noexcept { return enabled; }
    std::vector<InputStatus> inputStatuses() const;
    juce::String identifierFor(unsigned source) const;

private:
    struct Input;
    static constexpr int capacity = 2049;
    struct Queue
    {
        struct Entry { LiveMidiEvent event; unsigned generation; };
        juce::AbstractFifo fifo { capacity };
        std::array<Entry, capacity> entries {};
        unsigned seen {};

        bool push(const LiveMidiEvent&, unsigned epoch) noexcept;
    };

    bool read(Queue&, LiveMidiEvent&) noexcept;
    const Input* findInput(const juce::String& identifier) const;

    juce::SpinLock producer;
    Queue audio, editor;
    std::atomic<unsigned> generation { 0 };
    std::atomic<int> target {};
    std::atomic<bool> audioAvailable { true };
    std::atomic<double> lastNote { -1000.0 };
    std::array<int, 128> hardwarePitches {};
    std::vector<MidiRoute> routes;
    juce::AbstractFifo recordingFifo { capacity };
    std::array<RecordedEvent, capacity> recordingEvents {};
    std::atomic<unsigned> take {}, failedRecording {};
    std::atomic<double> takeBeat {};
    juce::StringArray enabled;
    juce::Array<juce::MidiDeviceInfo> availableInputs;
    juce::StringPairArray rememberedNames;
    std::vector<std::unique_ptr<Input>> inputs;
    unsigned nextSource { LiveMidiEvent::keyboard + 1 };
    juce::MidiDeviceListConnection devicesChanged;
};
}
