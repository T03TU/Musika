// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/Project.h"
#include "octaform/Catalog.h"
#include "storage/MidiImporter.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <vector>

namespace
{
using namespace musika;
using Catch::Approx;

bool writeMidiFile(const juce::File& file, const juce::MidiFile& midi)
{
    file.deleteFile();
    juce::FileOutputStream out(file);
    if (!out.openedOk())
        return false;
    midi.writeTo(out);
    out.flush();
    return true;
}
} // namespace

TEST_CASE("MidiImporter parses multi-channel Type-1 SMF with GM1 programs and Ch.10 drums", "[midiimport]")
{
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(480);

    // Track 0: tempo meta-event (128 BPM)
    juce::MidiMessageSequence tempoSeq;
    tempoSeq.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(std::lround(60'000'000.0 / 128.0))), 0.0);
    midi.addTrack(tempoSeq);

    // Track 1: Ch 1 Acoustic Grand Piano (PC 0 -> GM1 prog 1)
    juce::MidiMessageSequence ch1;
    ch1.addEvent(juce::MidiMessage::programChange(1, 0), 0.0);
    ch1.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0.0);
    ch1.addEvent(juce::MidiMessage::noteOff(1, 60), 480.0);
    ch1.addEvent(juce::MidiMessage::noteOn(1, 64, 0.7f), 480.0);
    ch1.addEvent(juce::MidiMessage::noteOff(1, 64), 960.0);
    midi.addTrack(ch1);

    // Track 2: Ch 2 Violin (PC 40 -> GM1 prog 41)
    juce::MidiMessageSequence ch2;
    ch2.addEvent(juce::MidiMessage::programChange(2, 40), 0.0);
    ch2.addEvent(juce::MidiMessage::noteOn(2, 67, 0.75f), 0.0);
    ch2.addEvent(juce::MidiMessage::noteOff(2, 67), 960.0);
    midi.addTrack(ch2);

    // Track 3: Ch 10 Drums (notes 36, 38, 42)
    juce::MidiMessageSequence ch10;
    ch10.addEvent(juce::MidiMessage::noteOn(10, 36, 0.95f), 0.0);
    ch10.addEvent(juce::MidiMessage::noteOff(10, 36), 240.0);
    ch10.addEvent(juce::MidiMessage::noteOn(10, 38, 0.88f), 480.0);
    ch10.addEvent(juce::MidiMessage::noteOff(10, 38), 720.0);
    ch10.addEvent(juce::MidiMessage::noteOn(10, 42, 0.65f), 240.0);
    ch10.addEvent(juce::MidiMessage::noteOff(10, 42), 480.0);
    midi.addTrack(ch10);

    const juce::TemporaryFile tmp(".mid");
    REQUIRE(writeMidiFile(tmp.getFile(), midi));

    const auto result = storage::parseMidiFile(tmp.getFile(), 100.0);
    REQUIRE(result.ok);
    CHECK(result.hasTempoEvent);
    CHECK(result.bpm == Approx(128.0).margin(0.5));
    CHECK(result.ppq == 480);
    CHECK(result.format == 1);
    REQUIRE(result.tracks.size() == 3);

    auto findByCh = [&](int ch) -> const storage::ImportedChannelTrack*
    {
        for (const auto& t : result.tracks)
            if (t.midiChannel == ch)
                return &t;
        return nullptr;
    };

    const auto* piano = findByCh(1);
    const auto* violin = findByCh(2);
    const auto* drums = findByCh(10);
    REQUIRE(piano != nullptr);
    REQUIRE(violin != nullptr);
    REQUIRE(drums != nullptr);

    CHECK_FALSE(piano->isDrum);
    CHECK(piano->program == 1);
    CHECK(piano->wireProgram == 0);
    CHECK(piano->notes.size() == 2);
    CHECK(piano->name.isNotEmpty());
    // 480 source ticks -> 960 engine ticks (ratio 2x)
    CHECK(piano->notes[0].start == 0);
    CHECK(piano->notes[0].duration == 960);

    CHECK_FALSE(violin->isDrum);
    CHECK(violin->program == 41);
    CHECK(violin->wireProgram == 40);
    CHECK(violin->notes.size() == 1);
    CHECK(violin->name.containsIgnoreCase("Violin"));

    CHECK(drums->isDrum);
    CHECK(drums->notes.size() == 3);
    CHECK(drums->name.isNotEmpty());
}

TEST_CASE("MidiImporter handles overlaps, velocity-0 note-offs, CC64 sustain, and missing tempo", "[midiimport]")
{
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);

    juce::MidiMessageSequence seq;
    // Overlapping same-pitch notes on Ch 1 pitch 60
    seq.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(90)), 0.0);
    seq.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 480.0);
    // Note-on with velocity 0 acts as note-off
    seq.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(0)), 960.0);
    seq.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(0)), 1440.0);

    // CC64 sustain pedal holds pitch 64 past its note-off until pedal release
    seq.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 1920.0);
    seq.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)), 1920.0);
    seq.addEvent(juce::MidiMessage::noteOff(1, 64), 2400.0);
    seq.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 3840.0);
    midi.addTrack(seq);

    const juce::TemporaryFile tmp(".mid");
    REQUIRE(writeMidiFile(tmp.getFile(), midi));

    const auto result = storage::parseMidiFile(tmp.getFile(), 117.5);
    REQUIRE(result.ok);
    CHECK_FALSE(result.hasTempoEvent);
    CHECK(result.bpm == Approx(117.5));
    REQUIRE(result.tracks.size() == 1);

    const auto& notes = result.tracks[0].notes;
    REQUIRE(notes.size() == 3);

    int sustainedDuration = 0;
    int overlapCount = 0;
    for (const auto& n : notes)
    {
        if (n.noteNumber == 60)
        {
            ++overlapCount;
            CHECK(n.duration == 960);
        }
        else if (n.noteNumber == 64)
        {
            sustainedDuration = n.duration;
        }
    }
    CHECK(overlapCount == 2);
    // Held from 1920 until CC64=0 at 3840 -> duration == 1920 ticks
    CHECK(sustainedDuration == 1920);
}

TEST_CASE("MidiImporter applyMidiImport creates Octaform channels, extends bars, and respects applyBpm", "[midiimport]")
{
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);

    juce::MidiMessageSequence tempoSeq;
    tempoSeq.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(std::lround(60'000'000.0 / 145.0))), 0.0);
    midi.addTrack(tempoSeq);

    juce::MidiMessageSequence melodic;
    melodic.addEvent(juce::MidiMessage::programChange(3, 24), 0.0); // Acoustic Guitar (nylon), prog 25
    // Place note in bar 3 so pattern bars must grow from 1 to >= 3
    melodic.addEvent(juce::MidiMessage::noteOn(3, 55, 0.8f), 2.0 * engine::ticksPerBar);
    melodic.addEvent(juce::MidiMessage::noteOff(3, 55), 2.0 * engine::ticksPerBar + 960);
    midi.addTrack(melodic);

    juce::MidiMessageSequence drum;
    drum.addEvent(juce::MidiMessage::noteOn(10, 36, 0.9f), 0.0);
    drum.addEvent(juce::MidiMessage::noteOff(10, 36), 240.0);
    midi.addTrack(drum);

    const juce::TemporaryFile tmp(".mid");
    REQUIRE(writeMidiFile(tmp.getFile(), midi));
    const auto parsed = storage::parseMidiFile(tmp.getFile(), 120.0);
    REQUIRE(parsed.ok);

    SECTION("applyBpm = true updates BPM and creates matching factory patches")
    {
        engine::Project project;
        project.bpm = 110.0;
        std::vector<int> createdIds;
        REQUIRE(storage::applyMidiImport(project, parsed, true, createdIds));
        CHECK(project.bpm == Approx(145.0).margin(0.5));
        REQUIRE(createdIds.size() == 2);
        REQUIRE(project.channels.size() == 2);
        CHECK(project.patterns.front().data.getBars() >= 3);

        for (std::size_t i = 0; i < project.channels.size(); ++i)
        {
            const auto& ch = project.channels[i];
            CHECK(ch.instrument.kind == engine::ProcessorKind::octaform);
            REQUIRE(ch.instrument.octaformPatch != nullptr);
            CHECK(project.patterns.front().data.getChannels()[i].notes.size() == 1);
            if (i == 0)
            {
                CHECK(ch.instrument.octaformPatch->mode == octaform::PresetType::melodic);
                CHECK(ch.instrument.octaformPatch->program == 25);
            }
            else
            {
                CHECK(ch.instrument.octaformPatch->mode == octaform::PresetType::drum);
            }
        }
    }

    SECTION("applyBpm = false preserves existing BPM")
    {
        engine::Project project;
        project.bpm = 110.0;
        std::vector<int> createdIds;
        REQUIRE(storage::applyMidiImport(project, parsed, false, createdIds));
        CHECK(project.bpm == Approx(110.0));
        CHECK(createdIds.size() == 2);
    }
}

TEST_CASE("MidiImporter rejects missing, empty, and malformed files gracefully", "[midiimport]")
{
    const juce::File missing = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                   .getChildFile("musika_definitely_missing_123456.mid");
    missing.deleteFile();
    const auto missingRes = storage::parseMidiFile(missing);
    CHECK_FALSE(missingRes.ok);

    const juce::TemporaryFile empty(".mid");
    REQUIRE(empty.getFile().replaceWithData(nullptr, 0));
    CHECK_FALSE(storage::parseMidiFile(empty.getFile()).ok);

    const juce::TemporaryFile garbage(".mid");
    REQUIRE(garbage.getFile().replaceWithText("NOT_A_MIDI_FILE_HEADER_AT_ALL"));
    CHECK_FALSE(storage::parseMidiFile(garbage.getFile()).ok);

    // Truncated MThd header
    const juce::TemporaryFile truncated(".mid");
    const unsigned char truncBytes[] = { 'M', 'T', 'h', 'd', 0x00, 0x00, 0x00, 0x06, 0x00, 0x01 };
    REQUIRE(truncated.getFile().replaceWithData(truncBytes, sizeof(truncBytes)));
    CHECK_FALSE(storage::parseMidiFile(truncated.getFile()).ok);

    // applyMidiImport rejects failed result
    engine::Project project;
    std::vector<int> createdIds;
    CHECK_FALSE(storage::applyMidiImport(project, missingRes, true, createdIds));
    CHECK(createdIds.empty());
    CHECK(project.channels.empty());
}
