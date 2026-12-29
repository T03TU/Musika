// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/ProjectSerializer.h"
#include "engine/Sequencer.h"
#include "engine/StreamSource.h"
#include "engine/ProjectHistory.h"

using namespace musika::engine;
using musika::storage::ProjectSerializer;

TEST_CASE("A project round-trips patterns, stable references, sample paths, and mix settings")
{
    const juce::TemporaryFile target(".musika");
    const auto& file = target.getFile();
    const auto source = file.getParentDirectory().getChildFile("samples").getChildFile("missing.wav");
    Project before;
    before.bpm = 109.5;
    before.addChannel("Drums", source, {});
    before.patterns.front().data.getChannels().front().steps[4] = true;
    before.channels.front().destination = 2;
    auto variation = before.patterns.front().data;
    variation.setName("Variation");
    variation.getChannels().front().notes.push_back({ 64, toTicks(1.5), toTicks(0.5), 0.75f, -0.5f });
    before.patterns.push_back({ 11, variation });
    before.clips = { { 1, 2, 5 * ticksPerBar, 11 } };
    static_cast<MixSettings&>(before.buses[2]) = { 0.5f, -0.25f, true };

    REQUIRE(ProjectSerializer::saveProject(file, before).wasOk());
    const auto saved = juce::JSON::parse(file);
    const auto channels = saved.getProperty("channels", {});
    REQUIRE(channels.size() == 1);
    CHECK_FALSE(juce::File::isAbsolutePath((*channels.getArray())[0].getProperty("file", {}).toString()));

    Project after;
    REQUIRE(ProjectSerializer::loadProject(file, after).wasOk());
    CHECK(after.bpm == 109.5);
    REQUIRE(after.channels.size() == 1);
    CHECK(after.channels.front().file == source);
    CHECK(after.channels.front().sample == nullptr);
    REQUIRE(after.patterns.size() == 2);
    CHECK(after.patterns[1].id == 11);
    CHECK(after.patterns[1].data.getName() == "Variation");
    const auto& row = after.patterns[1].data.getChannels().front();
    CHECK(row.steps[4]);
    REQUIRE(row.notes.size() == 1);
    CHECK(row.notes.front().noteNumber == 64);
    CHECK(row.notes.front().pan == -0.5f);
    CHECK(after.channels.front().destination == 2);
    REQUIRE(after.clips.size() == 1);
    CHECK(after.clips.front().patternId == 11);
    CHECK(after.clips.front().start == 5 * ticksPerBar);
    CHECK(after.buses[2].gain == 0.5f);
    CHECK(after.buses[2].pan == -0.25f);
    CHECK(after.buses[2].muted);
}

TEST_CASE("Legacy prototype files restore editable sequences without sample references")
{
    const juce::TemporaryFile target(".musika");
    REQUIRE(target.getFile().replaceWithText(R"json({
        "version":"0.1.0", "bpm":125, "patternName":"Old",
        "channels":[{"name":"Kick","steps":[true,false,false,false,false,false,false,false,
                                               false,false,false,false,false,false,false,false],
                     "notes":[{"noteNumber":60,"startBeat":1.0,"lengthBeats":0.25,"velocity":0.8}]}]
    })json"));
    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), loaded).wasOk());
    CHECK(loaded.bpm == 125);
    CHECK(loaded.patterns.front().data.getName() == "Old");
    REQUIRE(loaded.channels.size() == 1);
    CHECK(loaded.channels.front().file == juce::File());
    CHECK(loaded.patterns.front().data.getChannels().front().steps[0]);
    CHECK(loaded.patterns.front().data.getChannels().front().notes.size() == 1);
    CHECK(loaded.patterns.front().data.getChannels().front().notes.front().pan == 0.0f);
}

TEST_CASE("Unsupported and malformed manifests leave the open project intact")
{
    const juce::TemporaryFile target(".musika");
    Project current;
    current.bpm = 90;
    for (const auto* contents : { "{", "{\"schemaVersion\":2}", "{\"schemaVersion\":1,\"bpm\":120,\"channels\":[]}" })
    {
        REQUIRE(target.getFile().replaceWithText(contents));
        CHECK(ProjectSerializer::loadProject(target.getFile(), current).failed());
        CHECK(current.bpm == 90);
    }
}

TEST_CASE("Schema v6 round-trips mixer processing and validates Compressor sources")
{
    const juce::TemporaryFile target(".musika");
    Project before;
    REQUIRE(editRoute(before.buses, 1, 2, RouteEdit::sidechain) == RouteResult::changed);
    auto& bus = before.buses[2];
    bus.bypassEffects = bus.invertPolarity = bus.swapStereo = bus.circularPan = true;
    bus.stereoWidth = 1.75f;
    bus.gain = maxBusGain;
    bus.trackEQ = defaultEffectParameters(ProcessorKind::equalizer);
    (*bus.trackEQ)[1] = 5.0f;
    auto& slot = bus.effects.emplace_back();
    slot.kind = ProcessorKind::compressor;
    slot.name = "Compressor";
    slot.sidechainSource = 1;
    REQUIRE(ProjectSerializer::saveProject(target.getFile(), before).wasOk());
    auto manifest = juce::JSON::parse(target.getFile());
    CHECK(static_cast<int>(manifest.getProperty("schemaVersion", {})) == 6);
    Project after;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), after).wasOk());
    CHECK(after == before);

    auto buses = manifest.getProperty("buses", {});
    auto effects = (*buses.getArray())[2].getProperty("effects", {});
    (*effects.getArray())[0].getDynamicObject()->setProperty("sidechainSource", 3);
    REQUIRE(target.getFile().replaceWithText(juce::JSON::toString(manifest)));
    CHECK(ProjectSerializer::loadProject(target.getFile(), after).failed());
    CHECK(after == before);
}

TEST_CASE("Schema v7 persists MIDI assignments and preserves captured notes")
{
    const juce::TemporaryFile target(".musika");
    Project project;
    project.addChannel("Keys", {}, {});
    project.midiRoutes = { { "device", 2, 1 }, { "device", 0, 1 } };
    project.midiLinks = { { { "device", 2, 1 }, MidiParameter::channelPan, 1 },
                          { { "device", 2, 2 }, MidiParameter::masterGain, 0 } };
    project.patterns.front().data.addNote(0, { 77, ticksPerStep, 2 * ticksPerStep, 0.5f });
    REQUIRE(ProjectSerializer::saveProject(target.getFile(), project).wasOk());
    auto manifest = juce::JSON::parse(target.getFile());
    CHECK(static_cast<int>(manifest.getProperty("schemaVersion", {})) == 7);
    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), loaded).wasOk());
    CHECK(loaded == project);

    auto routes = manifest.getProperty("midiRoutes", {});
    (*routes.getArray())[0].getDynamicObject()->setProperty("target", 999);
    REQUIRE(target.getFile().replaceWithText(juce::JSON::toString(manifest)));
    CHECK(ProjectSerializer::loadProject(target.getFile(), loaded).failed());
    CHECK(loaded == project);
}

TEST_CASE("A Rack audio source survives save and reopen before its first Playlist placement")
{
    const juce::TemporaryFile target(".musika");
    const juce::TemporaryFile media(".wav");
    const unsigned char wav[] = {
        'R', 'I', 'F', 'F', 38, 0, 0, 0, 'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 64, 31, 0, 0,
        128, 62, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 2, 0, 0, 0, 0, 64
    };
    REQUIRE(media.getFile().replaceWithData(wav, sizeof(wav)));
    Project original;
    original.assets.push_back({ 3, media.getFile(), 8000, 1, {}, true });
    auto& effect = original.buses.front().effects.emplace_back();
    effect.kind = ProcessorKind::equalizer;
    effect.name = "EQ";
    effect.parameters = defaultEffectParameters(effect.kind);
    REQUIRE(ProjectSerializer::saveProject(target.getFile(), original).wasOk());
    CHECK(static_cast<int>(juce::JSON::parse(target.getFile()).getProperty("schemaVersion", {})) == 5);

    Project reopened;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), reopened).wasOk());
    CHECK(reopened.clips.empty());
    REQUIRE(reopened.assets.size() == 1);
    CHECK(reopened.assets.front().keepInRack);
    CHECK(reopened.assets.front().stream != nullptr);
    CHECK(reopened.buses.front().effects == original.buses.front().effects);
    ProjectHistory history;
    history.reset(reopened);
    REQUIRE(reopened.placeAudio(3, 2, ticksPerBar));
    REQUIRE(history.commit(reopened));
    CHECK_FALSE(reopened.removeUnusedAudioSource(3));
    REQUIRE(history.restore(reopened, false));
    CHECK(reopened.clips.empty());
    CHECK(reopened.findAsset(3) != nullptr);
    REQUIRE(history.restore(reopened, true));
    CHECK(reopened.clips.front().assetId == 3);
}

TEST_CASE("Saved sample references restore audible playback and survive a missing file")
{
    const juce::TemporaryFile manifest(".musika");
    const juce::TemporaryFile media(".wav");
    const juce::TemporaryFile moved(".wav");

    // PCM WAV, mono, 8 kHz, one 16-bit frame at half scale.
    const unsigned char wav[] = {
        'R', 'I', 'F', 'F', 38, 0, 0, 0, 'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 64, 31, 0, 0,
        128, 62, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 2, 0, 0, 0, 0, 64
    };
    REQUIRE(media.getFile().replaceWithData(wav, sizeof(wav)));
    auto sample = ProjectSerializer::decodeSample(media.getFile());
    REQUIRE(sample != nullptr);

    Project original;
    original.addChannel("Pulse", media.getFile(), std::move(sample));
    original.patterns.front().data.getChannels().front().steps[0] = true;

    const auto firstFrame = [](const Project& project)
    {
        Sequencer sequencer;
        juce::AudioBuffer<float> audio(2, 1);
        sequencer.publish(project, 1);
        sequencer.togglePlay();
        sequencer.render(audio.getArrayOfWritePointers(), 2, 1, 8000);
        return audio.getSample(0, 0);
    };

    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), original).wasOk());
    Project restored;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), restored).wasOk());
    REQUIRE(restored.channels.front().sample != nullptr);
    CHECK(firstFrame(restored) == firstFrame(original));
    CHECK(firstFrame(restored) > 0.0f);

    REQUIRE(media.getFile().moveFileTo(moved.getFile()));
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), restored).wasOk());
    CHECK(restored.channels.front().sample == nullptr);
    CHECK(firstFrame(restored) == 0.0f);

    restored.channels.front().file = moved.getFile();
    restored.channels.front().sample = ProjectSerializer::decodeSample(moved.getFile());
    REQUIRE(restored.channels.front().sample != nullptr);
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), restored).wasOk());
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), restored).wasOk());
    CHECK(firstFrame(restored) == firstFrame(original));
}

TEST_CASE("Schema v1 projects migrate notes, clip positions, and default sends")
{
    const juce::TemporaryFile target(".musika");
    REQUIRE(target.getFile().replaceWithText(R"json({
        "schemaVersion":1, "bpm":120,
        "channels":[{"id":9,"name":"Old kick","file":"kick.wav","volume":0.5,"pan":0.25,"mixerTrack":2}],
        "patterns":[{"id":17,"name":"Beat","sequences":[{
            "channelId":9,
            "steps":[true,false,false,false,false,false,false,false,false,false,false,false,false,false,false,false],
            "notes":[{"noteNumber":65,"startBeat":0.125,"lengthBeats":0.25,"velocity":0.7}]
        }]}],
        "clips":[{"lane":2,"bar":7,"patternId":17}],
        "buses":[{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false},
                 {"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false}]
    })json"));

    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), loaded).wasOk());
    REQUIRE(loaded.channels.size() == 1);
    CHECK(loaded.channels.front().id == 9);
    CHECK(loaded.channels.front().destination == 2);
    CHECK(loaded.channels.front().mix.gain == 0.5f);
    REQUIRE(loaded.clips.size() == 1);
    CHECK(loaded.clips.front().start == 7 * ticksPerBar);
    CHECK(loaded.clips.front().patternId == 17);
    const auto& notes = loaded.patterns.front().data.getChannels().front().notes;
    REQUIRE(notes.size() == 1);
    CHECK(notes.front().start == ticksPerBeat / 8);
    CHECK(notes.front().duration == ticksPerStep);
    CHECK(loaded.buses[2].sends.front().destination == 0);

    REQUIRE(ProjectSerializer::saveProject(target.getFile(), loaded).wasOk());
    CHECK(static_cast<int>(juce::JSON::parse(target.getFile()).getProperty("schemaVersion", {})) == 2);
}

TEST_CASE("Schema v2 preserves overlapping clips, audio edits, and missing source paths")
{
    const juce::TemporaryFile manifest(".musika");
    const juce::TemporaryFile source(".wav");
    const juce::TemporaryFile moved(".wav");
    const unsigned char wav[] = {
        'R', 'I', 'F', 'F', 44, 0, 0, 0, 'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 64, 31, 0, 0,
        128, 62, 0, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 8, 0, 0, 0,
        0, 32, 0, 48, 0, 64, 0, 80
    };
    REQUIRE(source.getFile().replaceWithData(wav, sizeof(wav)));

    Project original;
    REQUIRE(original.patterns.front().data.setBars(3));
    original.lanes.add("Stems");
    original.assets.push_back({ 10, source.getFile(), 8000, 4, {} });
    original.buses.emplace_back();
    original.buses[1].sends = { { 5, 0.75f } };
    original.clips = { { 4, 6, 400, 1 }, { 7, 6, 400, 0, 10, 1, 3, 1, 2, 5 } };
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), original).wasOk());

    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded == [&]
    {
        auto expected = original;
        expected.assets.front().stream = loaded.assets.front().stream;
        return expected;
    }());
    REQUIRE(loaded.assets.front().stream != nullptr);
    REQUIRE(source.getFile().moveFileTo(moved.getFile()));
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded == original);

    loaded.assets.front().file = moved.getFile();
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), loaded).wasOk());
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded.assets.front().file == moved.getFile());
    CHECK(loaded.assets.front().stream != nullptr);
}

TEST_CASE("Schema v12 preserves channel colour/icon, mixer bus names, and C5 rootNote")
{
    const juce::TemporaryFile manifest(".musika");
    Project original;
    const int chIdx = original.addChannel("808 Bass", {}, {});
    original.channels[static_cast<std::size_t>(chIdx)].colourArgb = 0xffe06c75;
    original.channels[static_cast<std::size_t>(chIdx)].iconId = 7;
    original.setChannelDestination(chIdx, 1);
    original.buses[2].name = "Drum Bus";
    original.buses[2].customName = true;

    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), original).wasOk());
    const auto parsed = juce::JSON::parse(manifest.getFile());
    CHECK(static_cast<int>(parsed.getProperty("schemaVersion", 0)) == 12);

    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    REQUIRE(loaded.channels.size() == 1);
    CHECK(loaded.channels[0].colourArgb == 0xffe06c75);
    CHECK(loaded.channels[0].iconId == 7);
    CHECK(loaded.channels[0].sampler.misc.rootNote == 72);
    CHECK(loaded.busDisplayName(1) == "808 Bass");
    CHECK_FALSE(loaded.buses[1].customName);
    CHECK(loaded.busDisplayName(2) == "Drum Bus");
    CHECK(loaded.buses[2].customName);
    CHECK(loaded == original);
}

TEST_CASE("ProjectSerializer round-trips extended Piano Roll note properties and flags")
{
    const juce::TemporaryFile manifest(".musika");
    Project original;
    original.addChannel("Lead", {}, {});

    MidiNoteEvent slideNote;
    slideNote.noteNumber = 72;
    slideNote.start = 480;
    slideNote.duration = 480;
    slideNote.velocity = 0.92f;
    slideNote.pan = -0.35f;
    slideNote.colorGroup = 3;
    slideNote.release = 0.8f;
    slideNote.modX = 0.9f;
    slideNote.modY = 0.25f;
    slideNote.finePitchSemi = 0.45f;
    slideNote.flags = static_cast<std::uint16_t>(NoteFlags::slide)
                    | static_cast<std::uint16_t>(NoteFlags::portamento);

    MidiNoteEvent mutedNote;
    mutedNote.noteNumber = 60;
    mutedNote.start = 0;
    mutedNote.duration = 240;
    mutedNote.flags = static_cast<std::uint16_t>(NoteFlags::muted);

    original.patterns.front().data.addNote(0, mutedNote);
    original.patterns.front().data.addNote(0, slideNote);

    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), original).wasOk());

    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    const auto& notes = loaded.patterns.front().data.getChannels().front().notes;
    REQUIRE(notes.size() == 2);
    CHECK(notes[0] == mutedNote);
    CHECK(notes[1] == slideNote);
    CHECK(notes[1].isSlide());
    CHECK(notes[1].isPortamento());
    CHECK_FALSE(notes[1].isMuted());
    CHECK(notes[0].isMuted());
}

TEST_CASE("Project removePattern removes referencing clips, guards the last pattern, and round-trips")
{
    const juce::TemporaryFile manifest(".musika");
    Project project;
    project.addChannel("Synth", {}, {});
    NamedPattern p2 { 2, Pattern("Pattern 2") };
    p2.data.addChannel("Synth");
    NamedPattern p3 { 3, Pattern("Pattern 3") };
    p3.data.addChannel("Synth");
    p3.data.addNote(0, { 60, 0, ticksPerStep });
    project.patterns.push_back(std::move(p2));
    project.patterns.push_back(std::move(p3));
    project.clips = {
        { 1, 0, 0, 1 },
        { 2, 0, ticksPerBar, 2 },
        { 3, 1, 0, 3 }
    };

    CHECK(project.countPatternClips(2) == 1);
    REQUIRE(project.removePattern(2));
    CHECK(project.patterns.size() == 2);
    CHECK(project.countPatternClips(2) == 0);
    CHECK(project.clips.size() == 2);
    REQUIRE(project.removePattern(3));
    CHECK(project.patterns.size() == 1);
    CHECK_FALSE(project.removePattern(1));

    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), project).wasOk());
    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded.patterns.size() == 1);
    CHECK(loaded.clips.size() == 1);
}

TEST_CASE("ProjectSerializer round-trips patterns longer than 16 bars")
{
    const juce::TemporaryFile manifest(".musika");
    Project original;
    original.addChannel("Lead", {}, {});
    REQUIRE(original.patterns.front().data.setBars(32));
    original.patterns.front().data.getChannels().front().steps[500] = true;
    original.patterns.front().data.addNote(0, { 67, 24 * ticksPerBar, ticksPerBeat });

    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), original).wasOk());
    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded.patterns.front().data.getBars() == 32);
    CHECK(loaded.patterns.front().data.getChannels().front().steps[500]);
    REQUIRE(loaded.patterns.front().data.getChannels().front().notes.size() == 1);
    CHECK(loaded.patterns.front().data.getChannels().front().notes.front().start == 24 * ticksPerBar);
}

TEST_CASE("Project laneColour helpers enforce default 0 and bounds safety")
{
    Project project;
    REQUIRE(project.lanes.size() == 6);
    for (int i = 0; i < project.lanes.size(); ++i)
        CHECK(project.laneColour(i) == 0u);

    CHECK(project.laneColour(-1) == 0u);
    CHECK(project.laneColour(project.lanes.size()) == 0u);
    CHECK(project.laneColour(999) == 0u);

    project.setLaneColour(2, 0xff55aaeeu);
    CHECK(project.laneColour(2) == 0xff55aaeeu);
    CHECK(project.laneColours.size() >= 3u);
    CHECK(project.laneColour(0) == 0u);
    CHECK(project.laneColour(1) == 0u);

    const auto beforeOutOfBounds = project.laneColours;
    project.setLaneColour(-1, 0xffffffffu);
    project.setLaneColour(project.lanes.size(), 0xffffffffu);
    project.setLaneColour(999, 0xffffffffu);
    CHECK(project.laneColours == beforeOutOfBounds);

    project.setLaneColour(2, 0u);
    CHECK(project.laneColour(2) == 0u);
}

TEST_CASE("Schema v15 bumps only when custom laneColours are set, validates malformed values, and supports undo/redo")
{
    const juce::TemporaryFile manifest(".musika");
    Project project;

    // Default project keeps minimal schema version and omits laneColours
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), project).wasOk());
    auto defaultJson = juce::JSON::parse(manifest.getFile());
    CHECK(static_cast<int>(defaultJson.getProperty("schemaVersion", 0)) == 2);
    CHECK_FALSE(defaultJson.getDynamicObject()->hasProperty("laneColours"));

    // Setting a non-zero lane colour bumps schemaVersion to 15 and round-trips
    project.setLaneColour(2, 0xffe06c75u);
    project.setLaneColour(5, 0xff61afefu);
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), project).wasOk());
    auto colouredJson = juce::JSON::parse(manifest.getFile());
    CHECK(static_cast<int>(colouredJson.getProperty("schemaVersion", 0)) == 15);
    REQUIRE(colouredJson.getDynamicObject()->hasProperty("laneColours"));
    const auto savedColours = colouredJson.getProperty("laneColours", {});
    REQUIRE(savedColours.isArray());
    REQUIRE(savedColours.size() == project.lanes.size());
    CHECK(static_cast<juce::int64>((*savedColours.getArray())[0]) == 0);
    CHECK(static_cast<juce::int64>((*savedColours.getArray())[2]) == 0xffe06c75LL);
    CHECK(static_cast<juce::int64>((*savedColours.getArray())[5]) == 0xff61afefLL);

    Project loaded;
    REQUIRE(ProjectSerializer::loadProject(manifest.getFile(), loaded).wasOk());
    CHECK(loaded.laneColour(0) == 0u);
    CHECK(loaded.laneColour(2) == 0xffe06c75u);
    CHECK(loaded.laneColour(5) == 0xff61afefu);

    // Clearing all lane colours back to 0 drops schemaVersion back to minimal version
    loaded.setLaneColour(2, 0u);
    loaded.setLaneColour(5, 0u);
    REQUIRE(ProjectSerializer::saveProject(manifest.getFile(), loaded).wasOk());
    auto clearedJson = juce::JSON::parse(manifest.getFile());
    CHECK(static_cast<int>(clearedJson.getProperty("schemaVersion", 0)) == 2);
    CHECK_FALSE(clearedJson.getDynamicObject()->hasProperty("laneColours"));

    // Malformed laneColours entries are rejected cleanly without mutating target project
    Project intact;
    intact.bpm = 117.0;
    intact.setLaneColour(1, 0xff112233u);

    auto rejectVariant = [&](const juce::var& badValue)
    {
        auto badJson = juce::JSON::parse(manifest.getFile());
        badJson.getDynamicObject()->setProperty("schemaVersion", 15);
        badJson.getDynamicObject()->setProperty("laneColours", badValue);
        REQUIRE(manifest.getFile().replaceWithText(juce::JSON::toString(badJson)));
        CHECK(ProjectSerializer::loadProject(manifest.getFile(), intact).failed());
        CHECK(intact.bpm == 117.0);
        CHECK(intact.laneColour(1) == 0xff112233u);
    };

    rejectVariant("not-an-array");
    rejectVariant(juce::var(new juce::DynamicObject()));

    juce::Array<juce::var> tooLong;
    for (int i = 0; i < project.lanes.size() + 1; ++i)
        tooLong.add(0);
    rejectVariant(tooLong);

    rejectVariant(juce::Array<juce::var> { -1 });
    rejectVariant(juce::Array<juce::var> { static_cast<juce::int64>(0x100000000LL) });
    rejectVariant(juce::Array<juce::var> { "red" });
    rejectVariant(juce::Array<juce::var> { 1.5 });

    // ProjectHistory undo/redo preserves laneColours
    ProjectHistory history;
    Project state;
    history.reset(state);

    state.setLaneColour(1, 0xff98c379u);
    REQUIRE(history.commit(state));
    state.setLaneColour(1, 0xffc678ddu);
    REQUIRE(history.commit(state));
    state.setLaneColour(1, 0u);
    REQUIRE(history.commit(state));

    REQUIRE(history.restore(state, false));
    CHECK(state.laneColour(1) == 0xffc678ddu);
    REQUIRE(history.restore(state, false));
    CHECK(state.laneColour(1) == 0xff98c379u);
    REQUIRE(history.restore(state, false));
    CHECK(state.laneColour(1) == 0u);

    REQUIRE(history.restore(state, true));
    CHECK(state.laneColour(1) == 0xff98c379u);
    REQUIRE(history.restore(state, true));
    CHECK(state.laneColour(1) == 0xffc678ddu);
    REQUIRE(history.restore(state, true));
    CHECK(state.laneColour(1) == 0u);
}
