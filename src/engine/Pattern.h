// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace musika::engine
{
using Tick = int;
inline constexpr Tick ticksPerBeat = 960;
inline constexpr Tick ticksPerBar = 4 * ticksPerBeat;
inline constexpr Tick ticksPerStep = ticksPerBeat / 4;
inline constexpr int maxPatternBars = 16;
inline constexpr int maxNotesPerChannel = 16384;
inline constexpr int rackStepPitch = 72;
inline constexpr int legacyStepPitch = 60;

inline double toBeats(Tick ticks) noexcept { return static_cast<double>(ticks) / ticksPerBeat; }
inline Tick toTicks(double beats) noexcept { return static_cast<Tick>(std::lround(beats * ticksPerBeat)); }

enum class NoteFlags : std::uint16_t
{
    none       = 0,
    slide      = 1u << 0,
    portamento = 1u << 1,
    muted      = 1u << 2
};

struct MidiNoteEvent
{
    int noteNumber { 60 };
    Tick start {};
    Tick duration { ticksPerStep };
    float velocity { 0.8f };
    float pan {};
    std::uint8_t colorGroup { 0 };
    float release { 0.5f };
    float modX { 0.5f };
    float modY { 0.5f };
    float finePitchSemi { 0.0f };
    std::uint16_t flags { 0 };

    [[nodiscard]] constexpr bool isSlide() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::slide)) != 0;
    }

    [[nodiscard]] constexpr bool isPortamento() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::portamento)) != 0;
    }

    [[nodiscard]] constexpr bool isMuted() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::muted)) != 0;
    }

    bool operator==(const MidiNoteEvent&) const = default;
};

struct ChannelData
{
    using StepGrid = std::array<bool, maxPatternBars * 16>;
    juce::String name { "Channel" };
    StepGrid steps {};
    std::vector<MidiNoteEvent> notes;
    bool hasSequence() const noexcept;
    std::optional<StepGrid> rackSteps() const noexcept;
    bool setRackStep(int index, bool active);
    bool fillRackSteps(int stepCount, int interval);
    bool rotateRackSteps(int stepCount, int direction);
    bool operator==(const ChannelData&) const = default;
};

class Pattern
{
public:
    enum class MoveResult { moved, noSequence, invalidChannel, noteLimit };

    explicit Pattern(juce::String patternName = "Pattern 1");
    const juce::String& getName() const noexcept { return name; }
    void setName(const juce::String& newName) { name = newName; }
    int getBars() const noexcept { return bars; }
    bool operator==(const Pattern&) const = default;
    Tick length() const noexcept { return bars * ticksPerBar; }
    int stepCount() const noexcept { return bars * 16; }
    bool setBars(int newBars) noexcept;

    int addChannel(const juce::String& channelName);
    std::vector<ChannelData>& getChannels() noexcept { return channels; }
    const std::vector<ChannelData>& getChannels() const noexcept { return channels; }
    void toggleStep(int channelIndex, int stepIndex);
    bool toggleRackStep(int channelIndex, int stepIndex);
    void addNote(int channelIndex, const MidiNoteEvent& note);
    void removeNoteAt(int channelIndex, int noteNumber, Tick tick);
    MoveResult moveChannelSequence(int from, int to);

private:
    juce::String name;
    int bars { 1 };
    std::vector<ChannelData> channels;
};
}
