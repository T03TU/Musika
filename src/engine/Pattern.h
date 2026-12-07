#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace musika::engine
{

struct MidiNoteEvent
{
    int noteNumber { 60 }; // Middle C (C4)
    double startBeat { 0.0 };
    double lengthBeats { 0.25 };
    float velocity { 0.8f };
};

struct ChannelData
{
    juce::String name { "Channel" };
    bool muted { false };
    float volume { 0.8f };
    float pan { 0.0f };
    int mixerTrack { 0 };
    std::array<bool, 16> steps {};
    std::vector<MidiNoteEvent> notes;
};

/**
 * Holds a single FL-style pattern containing multiple channels,
 * their 16-step sequencer states, and Piano Roll MIDI note events.
 */
class Pattern
{
public:
    explicit Pattern(juce::String patternName = "Pattern 1");

    const juce::String& getName() const noexcept { return name; }
    void setName(const juce::String& newName) { name = newName; }

    int addChannel(const juce::String& channelName);
    std::vector<ChannelData>& getChannels() noexcept { return channels; }
    const std::vector<ChannelData>& getChannels() const noexcept { return channels; }

    void toggleStep(int channelIndex, int stepIndex);
    void addNote(int channelIndex, const MidiNoteEvent& note);
    void removeNoteAt(int channelIndex, int noteNumber, double beat);

private:
    juce::String name;
    std::vector<ChannelData> channels;
};

} // namespace musika::engine
