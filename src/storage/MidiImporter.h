// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Pattern.h"
#include <juce_core/juce_core.h>
#include <cstdint>
#include <vector>

namespace musika::engine
{
struct Project;
}

namespace musika::storage
{
// Single-timbral MIDI channel extracted from a Standard MIDI File (.mid).
// Channel 10 is always routed as percussion (isDrum = true, GM1 notes 35..81).
// Channels 1-9 and 11-16 carry their 0xCn program change (default program 1 / wire 0).
struct ImportedChannelTrack
{
    int midiChannel { 1 };   // 1-based MIDI channel [1 .. 16]; 10 = GM1 percussion
    int program { 1 };       // 1-based GM1 program [1 .. 128]; ignored when isDrum == true
    int wireProgram { 0 };   // 0-based MIDI wire byte [0 .. 127]
    bool isDrum { false };   // true when midiChannel == 10
    juce::String name;       // Track name or resolved GM1 preset name
    std::vector<engine::MidiNoteEvent> notes; // Start/duration in engine::Tick (960 PPQ)

    bool operator==(const ImportedChannelTrack&) const = default;
};

struct MidiImportResult
{
    bool ok { false };
    juce::String error;
    double bpm { 120.0 };              // First tempo meta-event BPM, or fallbackBpm if absent
    bool hasTempoEvent { false };
    int ppq { engine::ticksPerBeat };  // Source SMF PPQ division
    int format { 0 };                  // SMF format (0, 1, or 2)
    engine::Tick totalTicks { 0 };     // Total sequence length in engine::Tick (960 PPQ)
    std::vector<ImportedChannelTrack> tracks;
};

// Parses a Standard MIDI File (.mid) using juce::MidiFile (included in MidiImporter.cpp).
// Converts note start times and durations to engine::ticksPerBeat (960 PPQ).
MidiImportResult parseMidiFile(const juce::File& file, double fallbackBpm = 120.0);

// Applies a parsed MidiImportResult into project:
//   - Optionally updates project.bpm when applyBpm && importResult.hasTempoEvent.
//   - Creates one OCTAFORM instrument channel per ImportedChannelTrack
//     (GM1 melodic program for Ch.1-9/11-16, Standard Drum Kit for Ch.10).
//   - Appends imported notes to the target pattern (resizing bars if needed).
//   - Appends every newly created channel id to createdChannelIds.
// Returns true on success, or false if importResult.ok is false or channel limits are exceeded.
bool applyMidiImport(engine::Project& project, const MidiImportResult& importResult,
                     bool applyBpm, std::vector<int>& createdChannelIds);
} // namespace musika::storage
