// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace musika::engine
{
inline constexpr int maxMidiAssignments = 512;

struct MidiRoute
{
    juce::String device;
    int channel {}; // 0 matches every MIDI channel on this device.
    int target {};
    bool operator==(const MidiRoute&) const = default;
};

struct MidiControl
{
    juce::String device;
    int channel {}, number {};
    bool operator==(const MidiControl&) const = default;
};

enum class MidiParameter { channelGain, channelPan, masterGain };

struct MidiLink
{
    MidiControl control;
    MidiParameter parameter {};
    int target {}; // Channel ID. Zero is used for Master and for focus-aware links.
    bool operator==(const MidiLink&) const = default;
};
}
