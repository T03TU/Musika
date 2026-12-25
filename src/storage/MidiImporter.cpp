// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MidiImporter.h"
#include "../engine/Project.h"
#include "../octaform/Catalog.h"
#include "../octaform/Patch.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace musika::storage
{
namespace
{
constexpr juce::int64 maxMidiFileBytes = 16LL * 1024LL * 1024LL;
constexpr int maxMidiTracks = 128;
constexpr std::size_t maxImportedNotesTotal = 200'000;
constexpr double minImportBpm = 20.0;
constexpr double maxImportBpm = 400.0;
constexpr engine::Tick maxTimelineTicks = engine::maxPatternBars * engine::ticksPerBar;

std::uint16_t readBeU16(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

std::uint32_t readBeU32(const std::uint8_t* p) noexcept
{
    return (static_cast<std::uint32_t>(p[0]) << 24)
        | (static_cast<std::uint32_t>(p[1]) << 16)
        | (static_cast<std::uint32_t>(p[2]) << 8)
        | static_cast<std::uint32_t>(p[3]);
}

bool validateSmfHeader(juce::InputStream& stream, juce::String& error)
{
    std::uint8_t header[14] {};
    if (stream.read(header, static_cast<int>(sizeof(header))) != static_cast<int>(sizeof(header)))
    {
        error = "MIDI file is empty or truncated.";
        return false;
    }
    if (header[0] != 'M' || header[1] != 'T' || header[2] != 'h' || header[3] != 'd')
    {
        error = "Invalid Standard MIDI File header.";
        return false;
    }
    const auto headerLength = readBeU32(header + 4);
    const auto format = readBeU16(header + 8);
    const auto trackCount = readBeU16(header + 10);
    const auto division = static_cast<std::int16_t>(readBeU16(header + 12));
    if (headerLength < 6 || headerLength > 1024)
    {
        error = "Corrupt MIDI header length.";
        return false;
    }
    if (format > 2)
    {
        error = "Unsupported MIDI file format.";
        return false;
    }
    if (trackCount == 0 || trackCount > static_cast<std::uint16_t>(maxMidiTracks))
    {
        error = "MIDI file track count is out of supported range (1..128).";
        return false;
    }
    if (division == 0)
    {
        error = "MIDI file has invalid timing division.";
        return false;
    }
    return true;
}

engine::Tick convertTimestampToEngineTicks(double timestamp, bool isSmpte, int sourcePpq, double bpm) noexcept
{
    if (!std::isfinite(timestamp) || timestamp <= 0.0)
        return 0;
    const double scaled = isSmpte
        ? (timestamp * (bpm / 60.0) * static_cast<double>(engine::ticksPerBeat))
        : (timestamp * (static_cast<double>(engine::ticksPerBeat) / static_cast<double>(std::max(1, sourcePpq))));
    if (!std::isfinite(scaled) || scaled <= 0.0)
        return 0;
    const double clamped = std::min(scaled, static_cast<double>(maxTimelineTicks));
    return static_cast<engine::Tick>(std::llround(clamped));
}

struct PendingNote
{
    engine::Tick start { 0 };
    float velocity { 0.8f };
};

struct SustainedNote
{
    int noteNumber { 60 };
    engine::Tick start { 0 };
    float velocity { 0.8f };
};

struct ChannelBucket
{
    bool hasProgram { false };
    int program { 1 };
    int wireProgram { 0 };
    std::vector<engine::MidiNoteEvent> notes;
};

bool emitNote(ChannelBucket& bucket, int noteNumber, engine::Tick start, engine::Tick endTick,
              float velocity, std::size_t& totalNotes, engine::Tick& maxTick, juce::String& error)
{
    if (start >= maxTimelineTicks)
        return true;
    if (totalNotes >= maxImportedNotesTotal)
    {
        error = "MIDI file exceeds the maximum supported note count (200,000).";
        return false;
    }
    const engine::Tick clampedEnd = std::clamp(std::max(endTick, start + 1), start + 1, maxTimelineTicks);
    engine::MidiNoteEvent ev;
    ev.noteNumber = std::clamp(noteNumber, 0, 127);
    ev.start = start;
    ev.duration = clampedEnd - start;
    ev.velocity = std::clamp(std::isfinite(velocity) ? velocity : 0.8f, 0.0f, 1.0f);
    bucket.notes.push_back(ev);
    ++totalNotes;
    maxTick = std::max(maxTick, clampedEnd);
    return true;
}
} // namespace

MidiImportResult parseMidiFile(const juce::File& file, double fallbackBpm)
{
    MidiImportResult result;
    const double safeFallback = std::clamp(std::isfinite(fallbackBpm) ? fallbackBpm : 120.0,
                                           minImportBpm, maxImportBpm);
    result.bpm = safeFallback;

    if (!file.existsAsFile())
    {
        result.error = "MIDI file does not exist.";
        return result;
    }

    const auto fileSize = file.getSize();
    if (fileSize <= 0)
    {
        result.error = "MIDI file is empty.";
        return result;
    }
    if (fileSize > maxMidiFileBytes)
    {
        result.error = "MIDI file exceeds the 16 MB safety limit.";
        return result;
    }

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
    {
        result.error = "Could not open MIDI file for reading.";
        return result;
    }

    if (!validateSmfHeader(stream, result.error))
        return result;
    if (!stream.setPosition(0))
    {
        result.error = "Could not seek MIDI file stream.";
        return result;
    }

    juce::MidiFile midi;
    int midiFormat = 0;
    if (!midi.readFrom(stream, false, &midiFormat))
    {
        result.error = "Failed to parse Standard MIDI File.";
        return result;
    }

    const int numTracks = midi.getNumTracks();
    if (numTracks <= 0 || numTracks > maxMidiTracks)
    {
        result.error = "MIDI file track count is out of supported range (1..128).";
        return result;
    }

    const short timeFormat = midi.getTimeFormat();
    if (timeFormat == 0)
    {
        result.error = "MIDI file has invalid timing division.";
        return result;
    }

    const bool isSmpte = timeFormat < 0;
    const int sourcePpq = isSmpte ? engine::ticksPerBeat : static_cast<int>(timeFormat);
    result.format = midiFormat;
    result.ppq = sourcePpq;

    // Extract initial tempo meta-event before converting timestamps for SMPTE files.
    juce::MidiMessageSequence tempoEvents;
    midi.findAllTempoEvents(tempoEvents);
    for (int i = 0; i < tempoEvents.getNumEvents(); ++i)
    {
        const auto* holder = tempoEvents.getEventPointer(i);
        if (holder == nullptr)
            continue;
        const auto& msg = holder->message;
        if (msg.isTempoMetaEvent())
        {
            const double secPerQuarter = msg.getTempoSecondsPerQuarterNote();
            if (std::isfinite(secPerQuarter) && secPerQuarter > 0.0)
            {
                result.bpm = std::clamp(60.0 / secPerQuarter, minImportBpm, maxImportBpm);
                result.hasTempoEvent = true;
                break;
            }
        }
    }

    if (isSmpte)
        midi.convertTimestampTicksToSeconds();

    std::array<ChannelBucket, 16> buckets {};
    std::size_t totalNotes = 0;
    std::size_t pendingNotes = 0; // active + sustained across all channels
    engine::Tick maxTick = 0;

    for (int t = 0; t < numTracks; ++t)
    {
        const auto* sequence = midi.getTrack(t);
        if (sequence == nullptr)
            continue;

        std::array<std::array<std::deque<PendingNote>, 128>, 16> activeNotes {};
        std::array<std::vector<SustainedNote>, 16> sustainedNotes {};
        std::array<bool, 16> sustainDown {};
        engine::Tick trackEndTick = 0;

        auto finishNoteOff = [&](std::size_t chIdx, int pitch, engine::Tick tick) -> bool
        {
            const auto pIdx = static_cast<std::size_t>(pitch);
            auto& queue = activeNotes[chIdx][pIdx];
            if (queue.empty())
                return true;
            const auto pending = queue.front();
            queue.pop_front();
            if (sustainDown[chIdx])
            {
                if (totalNotes + pendingNotes > maxImportedNotesTotal)
                {
                    result.error = "MIDI file exceeds the maximum supported note count (200,000).";
                    return false;
                }
                sustainedNotes[chIdx].push_back({ pitch, pending.start, pending.velocity });
                return true;
            }
            if (pendingNotes > 0)
                --pendingNotes;
            return emitNote(buckets[chIdx], pitch, pending.start, tick,
                            pending.velocity, totalNotes, maxTick, result.error);
        };

        const int numEvents = sequence->getNumEvents();
        for (int e = 0; e < numEvents; ++e)
        {
            const auto* holder = sequence->getEventPointer(e);
            if (holder == nullptr)
                continue;
            const auto& msg = holder->message;
            const engine::Tick tick = convertTimestampToEngineTicks(msg.getTimeStamp(), isSmpte, sourcePpq, result.bpm);
            trackEndTick = std::max(trackEndTick, tick);

            const int midiChannel = msg.getChannel();
            if (midiChannel < 1 || midiChannel > 16)
                continue;
            const auto chIdx = static_cast<std::size_t>(midiChannel - 1);
            auto& bucket = buckets[chIdx];

            if (msg.isProgramChange())
            {
                if (!bucket.hasProgram)
                {
                    const int wire = std::clamp(msg.getProgramChangeNumber(), 0, 127);
                    bucket.wireProgram = wire;
                    bucket.program = wire + 1;
                    bucket.hasProgram = true;
                }
                continue;
            }

            if (msg.isController() && msg.getControllerNumber() == 64)
            {
                const bool down = msg.getControllerValue() >= 64;
                if (!down && sustainDown[chIdx])
                {
                    for (const auto& held : sustainedNotes[chIdx])
                    {
                        if (pendingNotes > 0)
                            --pendingNotes;
                        if (!emitNote(bucket, held.noteNumber, held.start, tick,
                                      held.velocity, totalNotes, maxTick, result.error))
                            return result;
                    }
                    sustainedNotes[chIdx].clear();
                }
                sustainDown[chIdx] = down;
                continue;
            }

            if (msg.isNoteOn(false))
            {
                const int pitch = std::clamp(msg.getNoteNumber(), 0, 127);
                const auto pIdx = static_cast<std::size_t>(pitch);
                if (totalNotes + pendingNotes >= maxImportedNotesTotal)
                {
                    result.error = "MIDI file exceeds the maximum supported note count (200,000).";
                    return result;
                }
                activeNotes[chIdx][pIdx].push_back({ tick, std::clamp(msg.getFloatVelocity(), 0.0f, 1.0f) });
                ++pendingNotes;
                continue;
            }

            if (msg.isNoteOff(true))
            {
                // Handles both explicit 0x8n note-off and 0x9n velocity-0 note-on.
                const int pitch = std::clamp(msg.getNoteNumber(), 0, 127);
                if (!finishNoteOff(chIdx, pitch, tick))
                    return result;
            }
        }

        // Flush any dangling active or sustained notes at track end.
        for (std::size_t chIdx = 0; chIdx < 16; ++chIdx)
        {
            auto& bucket = buckets[chIdx];
            for (const auto& held : sustainedNotes[chIdx])
            {
                if (pendingNotes > 0)
                    --pendingNotes;
                if (!emitNote(bucket, held.noteNumber, held.start, trackEndTick,
                              held.velocity, totalNotes, maxTick, result.error))
                    return result;
            }
            for (std::size_t pIdx = 0; pIdx < 128; ++pIdx)
            {
                auto& queue = activeNotes[chIdx][pIdx];
                while (!queue.empty())
                {
                    const auto pending = queue.front();
                    queue.pop_front();
                    if (pendingNotes > 0)
                        --pendingNotes;
                    if (!emitNote(bucket, static_cast<int>(pIdx), pending.start, trackEndTick,
                                  pending.velocity, totalNotes, maxTick, result.error))
                        return result;
                }
            }
        }
    }

    for (std::size_t chIdx = 0; chIdx < 16; ++chIdx)
    {
        auto& bucket = buckets[chIdx];
        if (bucket.notes.empty())
            continue;
        std::stable_sort(bucket.notes.begin(), bucket.notes.end(),
            [](const engine::MidiNoteEvent& a, const engine::MidiNoteEvent& b)
            {
                return a.start != b.start ? a.start < b.start : a.noteNumber < b.noteNumber;
            });

        ImportedChannelTrack track;
        track.midiChannel = static_cast<int>(chIdx + 1);
        track.isDrum = (track.midiChannel == 10);
        if (track.isDrum)
        {
            track.program = 1;
            track.wireProgram = 0;
            track.name = "Drum Kit (Ch.10)";
        }
        else
        {
            track.program = std::clamp(bucket.program, 1, 128);
            track.wireProgram = std::clamp(bucket.wireProgram, 0, 127);
            track.name = octaform::gmProgram(track.program).name;
        }
        track.notes = std::move(bucket.notes);
        result.tracks.push_back(std::move(track));
    }

    if (result.tracks.empty())
    {
        result.error = "MIDI file contains no playable note events.";
        return result;
    }

    result.totalTicks = maxTick;
    result.ok = true;
    return result;
}

bool applyMidiImport(engine::Project& project, const MidiImportResult& importResult,
                     bool applyBpm, std::vector<int>& createdChannelIds)
{
    if (!importResult.ok || importResult.tracks.empty() || project.patterns.empty())
        return false;

    const std::size_t initialCreatedCount = createdChannelIds.size();
    bool appliedAny = false;

    for (const auto& track : importResult.tracks)
    {
        if (project.channels.size() >= static_cast<std::size_t>(engine::maxChannels))
            break;

        engine::SamplerChannel ch;
        ch.id = engine::nextId(project.channels);
        ch.name = track.name.trim().isNotEmpty()
            ? track.name.trim().substring(0, 80)
            : (track.isDrum ? juce::String("Drum Kit (Ch.10)")
                            : juce::String(octaform::gmProgram(track.program).name));
        ch.mix = { 0.8f, 0.0f, false };
        ch.destination = 0;
        ch.instrument.kind = engine::ProcessorKind::octaform;
        ch.instrument.name = "OCTAFORM";
        ch.instrument.mix = 1.0f;
        ch.instrument.bypass = false;
        ch.instrument.octaformPatch = octaform::compile(
            track.isDrum ? octaform::factoryDrumKitPatch(0)
                         : octaform::factoryMelodicPatch(track.program));

        const int chIdx = project.insertChannelAt(static_cast<int>(project.channels.size()), std::move(ch));
        if (chIdx < 0)
            break;

        const int channelId = project.channels[static_cast<std::size_t>(chIdx)].id;
        createdChannelIds.push_back(channelId);
        appliedAny = true;

        auto& targetPattern = project.patterns.front().data;
        auto& rows = targetPattern.getChannels();
        if (static_cast<std::size_t>(chIdx) < rows.size())
        {
            auto& row = rows[static_cast<std::size_t>(chIdx)];
            const std::size_t noteLimit = static_cast<std::size_t>(engine::maxNotesPerChannel);
            for (const auto& note : track.notes)
            {
                if (row.notes.size() >= noteLimit)
                    break;
                if (note.start < 0 || note.start >= maxTimelineTicks || note.duration < 1)
                    continue;
                const engine::Tick maxDuration = maxTimelineTicks - note.start;
                const engine::Tick clampedDuration = std::min(note.duration, maxDuration);
                if (clampedDuration < 1)
                    continue;
                const engine::Tick noteEnd = note.start + clampedDuration;
                const int neededBars = std::clamp(
                    ((noteEnd - 1) / engine::ticksPerBar) + 1,
                    targetPattern.getBars(),
                    engine::maxPatternBars);
                if (neededBars > targetPattern.getBars())
                    targetPattern.setBars(neededBars);

                engine::MidiNoteEvent ev = note;
                ev.noteNumber = std::clamp(note.noteNumber, 0, 127);
                ev.velocity = std::clamp(std::isfinite(note.velocity) ? note.velocity : 0.8f, 0.0f, 1.0f);
                ev.duration = clampedDuration;
                if (ev.start + ev.duration <= targetPattern.length())
                    row.notes.push_back(ev);
            }
        }
    }

    if (!appliedAny)
        return false;

    if (applyBpm && importResult.hasTempoEvent && std::isfinite(importResult.bpm))
        project.bpm = std::clamp(importResult.bpm, minImportBpm, maxImportBpm);

    return createdChannelIds.size() > initialCreatedCount;
}
} // namespace musika::storage
