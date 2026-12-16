// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "engine/ProjectHistory.h"
#include "engine/Sequencer.h"
#include "engine/StreamSource.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "plugins/HostedProcessor.h"
#include <chrono>
#include <thread>

using namespace musika::engine;
using Catch::Approx;

namespace
{
void writeStem(const juce::File& file, int frames, int rate, float amplitude = 0.25f)
{
    auto output = file.createOutputStream();
    REQUIRE(output != nullptr);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(output.get(), rate, 1, 16, {}, 0));
    REQUIRE(writer != nullptr);
    output.release();

    juce::AudioBuffer<float> audio(1, 4096);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        audio.setSample(0, i, amplitude);
    while (frames > 0)
    {
        const int count = std::min(frames, audio.getNumSamples());
        REQUIRE(writer->writeFromAudioSampleBuffer(audio, 0, count));
        frames -= count;
    }
}

juce::AudioBuffer<float> render(Sequencer& sequencer, int frames, int rate)
{
    juce::AudioBuffer<float> audio(2, frames);
    sequencer.render(audio.getArrayOfWritePointers(), 2, frames, rate);
    return audio;
}

void addMixerSignal(Project& project, int bus, float left, float right, int rate, int frames = 1024)
{
    auto sample = std::make_shared<Sample>();
    sample->audio.setSize(2, frames);
    std::fill_n(sample->audio.getWritePointer(0), frames, left);
    std::fill_n(sample->audio.getWritePointer(1), frames, right);
    sample->sampleRate = rate;
    const auto row = project.addChannel("Mixer test signal", {}, sample);
    project.channels.back().destination = bus;
    project.channels.back().mix.gain = 1.0f;
    project.patterns.front().data.getChannels()[static_cast<std::size_t>(row)].steps[0] = true;
}

void warmSource(StreamSource& stream, const Clip& clip, juce::int64 sourceStart)
{
    float left {}, right {};
    for (int i = 0; i < 200; ++i)
    {
        if (stream.mix(&left, &right, 1, static_cast<double>(sourceStart), 1, clip))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    FAIL("The disk cache did not fill");
}
}

TEST_CASE("Editing a multi-bar pattern and restoring the saved revision")
{
    Project project;
    project.addChannel("Drums", {}, {});
    ProjectHistory history;
    history.reset(project);
    CHECK_FALSE(history.dirty(project));

    auto& pattern = project.patterns.front().data;
    REQUIRE(pattern.setBars(3));
    pattern.toggleStep(0, 32);
    pattern.addNote(0, { 60, 2 * ticksPerBar + 1, ticksPerStep, 0.6f });
    CHECK_FALSE(pattern.setBars(2));
    CHECK(history.commit(project));
    CHECK_FALSE(history.commit(project));
    history.markSaved();

    project.clips.push_back({ 1, 0, ticksPerBeat, 1 });
    project.clips.push_back({ 2, 0, ticksPerBeat * 2, 1 });
    CHECK(history.commit(project));
    CHECK(history.dirty(project));
    REQUIRE(history.restore(project, false));
    CHECK(project.clips.empty());
    CHECK(project.patterns.front().data.getBars() == 3);
    CHECK_FALSE(history.dirty(project));
    REQUIRE(history.restore(project, true));
    CHECK(project.clips.size() == 2);
    REQUIRE(history.restore(project, false));
    project.bpm = 145.0;
    CHECK(history.commit(project));
    CHECK_FALSE(history.canUndo(true));
}

TEST_CASE("The mixer orders multiple sends and leaves headroom before Master")
{
    Project project;
    auto sample = std::make_shared<Sample>();
    sample->audio.setSize(1, 1);
    sample->audio.setSample(0, 0, 0.75f);
    sample->sampleRate = 100;
    project.addChannel("Pulse", {}, sample);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().destination = 2;
    project.patterns.front().data.getChannels().front().steps[0] = true;
    project.clips = { { 1, 0, ticksPerStep, 1 }, { 2, 0, ticksPerStep, 1 } };
    project.bpm = 120;
    project.buses[2].sends = { { 1, 1.0f }, { 3, 0.5f } };
    project.buses[3].sends = { { 1, 1.0f } };
    project.buses.front().gain = 0.25f;

    std::vector<int> order;
    REQUIRE(routingOrder(project.buses, order));
    auto invalid = project.buses;
    invalid[1].sends.push_back({ 2, 1.0f });
    CHECK_FALSE(routingOrder(invalid, order));

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    sequencer.togglePlay();
    const auto audio = render(sequencer, 64, 100);
    CHECK(sequencer.meter(1) == Approx(2.25f));
    CHECK(audio.getSample(0, 13) == Approx(0.5625f));
}

TEST_CASE("Route only preserves detector sends and mixed audio and detector edges reject feedback")
{
    Project project;
    REQUIRE(editRoute(project.buses, 1, 2, RouteEdit::sidechain) == RouteResult::changed);
    REQUIRE(editRoute(project.buses, 1, 3, RouteEdit::route) == RouteResult::changed);
    REQUIRE(editRoute(project.buses, 1, 4, RouteEdit::routeOnly) == RouteResult::changed);
    const std::vector<Send> expected { { 2, 0.0f, true }, { 4, 1.0f } };
    CHECK(project.buses[1].sends == expected);
    ProcessorSlot compressor;
    compressor.kind = ProcessorKind::compressor;
    compressor.sidechainSource = 1;
    project.buses[2].effects.push_back(compressor);
    const auto before = project.buses;
    CHECK(editRoute(project.buses, 2, 1, RouteEdit::route) == RouteResult::feedback);
    CHECK(editRoute(project.buses, 4, 1, RouteEdit::sidechain) == RouteResult::feedback);
    CHECK(project.buses == before);
    CHECK(editRoute(project.buses, 0, 2, RouteEdit::route) == RouteResult::invalid);
    REQUIRE(editRoute(project.buses, 1, 2, RouteEdit::route, 0.5f) == RouteResult::changed);
    CHECK(project.buses[2].effects.front().sidechainSource == -1);
}

TEST_CASE("Solo follows audible routes and preserves same-block Compressor sidechains without key bleed")
{
    constexpr int rate = 48000;
    Project project;
    addMixerSignal(project, 1, 0.8f, 0.8f, rate);
    addMixerSignal(project, 2, 0.2f, 0.2f, rate);
    addMixerSignal(project, 3, 0.04f, 0.04f, rate);
    addMixerSignal(project, 4, 0.07f, 0.07f, rate);
    REQUIRE(editRoute(project.buses, 1, 2, RouteEdit::sidechain) == RouteResult::changed);
    REQUIRE(editRoute(project.buses, 2, 3, RouteEdit::routeOnly) == RouteResult::changed);
    REQUIRE(editRoute(project.buses, 4, 3, RouteEdit::routeOnly) == RouteResult::changed);
    auto& compressor = project.buses[2].effects.emplace_back();
    compressor.kind = ProcessorKind::compressor;
    compressor.sidechainSource = 1;
    compressor.parameters = defaultEffectParameters(compressor.kind);
    (*compressor.parameters)[compressor::threshold] = -18.0f;
    (*compressor.parameters)[compressor::attack] = 0.1f;

    const auto listen = [&](SoloTracks solo)
    {
        juce::String error;
        compressor.runtime = musika::plugins::HostedProcessor::create(compressor, nullptr, rate, false, error);
        REQUIRE(compressor.runtime != nullptr);
        Sequencer sequencer;
        sequencer.publish(project, 1, solo);
        sequencer.togglePlay();
        return render(sequencer, 128, rate).getSample(0, 127);
    };
    SoloTracks solo;
    solo.set(2);
    const auto ducked = listen(solo);
    CHECK(ducked > 0.0f);
    CHECK(ducked < 0.08f);
    CHECK(listen({}) == Approx(0.91f + ducked));
    project.buses[1].muted = true;
    CHECK(listen(solo) == Approx(0.2f));
    solo.set(3);
    CHECK(listen(solo) == Approx(0.31f));
    solo.reset(3);
    project.buses[1].muted = false;
    project.buses[2].bypassEffects = true;
    CHECK(listen(solo) == Approx(0.2f));
    CHECK_FALSE(compressor.bypass);
}

TEST_CASE("Mixer stereo tools and post-fader meters operate independently of hardware volume")
{
    constexpr int rate = 48000;
    Project project;
    addMixerSignal(project, 1, 0.2f, 0.6f, rate);
    auto& bus = project.buses[1];
    bus.invertPolarity = true;
    bus.swapStereo = true;
    bus.stereoWidth = 1.5f;
    bus.circularPan = true;
    bus.gain = maxBusGain;
    Sequencer sequencer;
    sequencer.setOutputGain(0.5f);
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    const auto audio = render(sequencer, 1, rate);
    const auto scale = maxBusGain / std::sqrt(2.0f);
    const auto peaks = sequencer.stereoMeter(1);
    CHECK(peaks.left == Approx(0.7f * scale));
    CHECK(peaks.right == Approx(0.1f * scale));
    CHECK(audio.getSample(0, 0) == Approx(-peaks.left * 0.5f));
    CHECK(audio.getSample(1, 0) == Approx(-peaks.right * 0.5f));
}

TEST_CASE("WAV export uses the saved mix while the live mixer is soloed")
{
    constexpr int rate = 48000;
    const juce::TemporaryFile source(".wav"), target(".wav");
    writeStem(source.getFile(), 1024, rate);
    auto stream = StreamSource::open(source.getFile(), false);
    REQUIRE(stream != nullptr);
    Project project;
    project.assets.push_back({ 1, source.getFile(), rate, 1024, stream });
    project.clips = { { 1, 0, 0, 0, 1, 0, 1024, 0, 0, 1 }, { 2, 1, 0, 0, 1, 0, 1024, 0, 0, 2 } };
    project.buses[1].pan = -1.0f;
    project.buses[2].pan = 1.0f;
    SoloTracks solo;
    solo.set(1);
    Sequencer sequencer;
    sequencer.publish(project, 1, solo);
    sequencer.setSongMode(true);
    sequencer.togglePlay();
    const auto monitored = render(sequencer, 4, rate);
    CHECK(monitored.getSample(0, 0) == Approx(0.25f));
    CHECK(monitored.getSample(1, 0) == 0.0f);

    REQUIRE(musika::storage::exportSong(project, target.getFile(), rate).wasOk());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(target.getFile().createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> exported(2, 4);
    REQUIRE(reader->read(&exported, 0, 4, 0, true, true));
    CHECK(exported.getSample(0, 0) == Approx(0.25f));
    CHECK(exported.getSample(1, 0) == Approx(0.25f));
}

TEST_CASE("Playlist audio streams a multi-minute stem with bounded pages and a tempo-independent source rate")
{
    const juce::TemporaryFile source(".wav");
    constexpr int rate = 44100;
    constexpr int length = 185 * rate;
    writeStem(source.getFile(), length, rate);
    CHECK_FALSE(musika::storage::ProjectSerializer::decodeSample(source.getFile()));

    Project project;
    project.bpm = 120;
    auto stream = StreamSource::open(source.getFile());
    REQUIRE(stream != nullptr);
    REQUIRE(stream->length() == length);
    project.assets.push_back({ 1, source.getFile(), rate, length, stream });
    project.clips.push_back({ 1, 0, ticksPerBeat, 0, 1, 0, length, 0, 0, 2 });
    project.buses[2].pan = -1.0f;
    const auto& clip = project.clips.front();

    float left {}, right {};
    CHECK_FALSE(stream->mix(&left, &right, 1, 0.0, 1.0, clip));
    CHECK(left == 0.0f);
    warmSource(*stream, clip, 0);
    constexpr int seekSeconds = 150;
    warmSource(*stream, clip, seekSeconds * rate);
    warmSource(*stream, clip, seekSeconds * rate + 4096);

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.setSongMode(true);
    sequencer.seek(1.0 + seekSeconds * 2.0);
    sequencer.togglePlay();
    const auto small = render(sequencer, 64, rate);
    CHECK(small.getSample(0, 0) == Approx(0.25f));
    CHECK(small.getMagnitude(1, 0, 64) == 0.0f);
    project.bpm = 60;
    CHECK(project.clipBeats(clip) == Approx(185.0));
    sequencer.publish(project, 1);
    const auto newBeat = 1.0 + seekSeconds;
    sequencer.seek(newBeat);
    const auto large = render(sequencer, 2048, rate);
    CHECK(large.getSample(0, 2047) == Approx(0.25f));
    CHECK(sequencer.position() == Approx(newBeat + 2048.0 / rate));
    CHECK(sequencer.underrunCount() == 0);
}

TEST_CASE("WAV export matches warm Song playback and preserves the destination on failure or cancellation")
{
    const juce::TemporaryFile source(".wav");
    const juce::TemporaryFile target(".wav");
    constexpr int rate = 48000;
    constexpr int sourceFrames = 4096;
    writeStem(source.getFile(), sourceFrames, rate);
    auto stream = StreamSource::open(source.getFile());
    REQUIRE(stream != nullptr);

    Project project;
    project.bpm = 120;
    project.assets.push_back({ 16, source.getFile(), rate, sourceFrames, stream });
    project.clips.push_back({ 1, 0, ticksPerStep, 0, 16, 25, 2048, 20, 30, 1 });
    project.buses[1].sends = { { 2, 0.5f } };
    project.buses[2].pan = 1.0f;
    warmSource(*stream, project.clips.front(), 25);

    REQUIRE(musika::storage::exportSong(project, target.getFile(), rate).wasOk());
    juce::WavAudioFormat wav;
    constexpr int lead = 6000;
    constexpr int count = lead + 2048;
    {
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(target.getFile().createInputStream().release(), true));
        REQUIRE(reader != nullptr);
        CHECK(reader->sampleRate == rate);
        CHECK(reader->numChannels == 2);
        CHECK(reader->bitsPerSample == 24);
        CHECK(reader->lengthInSamples == count);

        juce::AudioBuffer<float> exported(2, count);
        REQUIRE(reader->read(&exported, 0, count, 0, true, true));
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(true);
        sequencer.togglePlay();
        const auto played = render(sequencer, count, rate);
        CHECK(sequencer.underrunCount() == 0);
        float maxDifference = 0.0f;
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < count; ++i)
                maxDifference = std::max(maxDifference, std::abs(played.getSample(channel, i) - exported.getSample(channel, i)));
        CHECK(maxDifference < 2.0e-7f);
        CHECK(exported.getSample(1, lead + 10) == Approx(0.0625f).margin(0.0001));
        CHECK(exported.getSample(0, lead + 50) == 0.0f);
    }

    juce::MemoryBlock original, final;
    REQUIRE(target.getFile().loadFileAsData(original));
    std::stop_source cancellation;
    cancellation.request_stop();
    CHECK(musika::storage::exportSong(project, target.getFile(), rate, cancellation.get_token()).failed());
    project.assets.front().file = source.getFile().getSiblingFile("missing-export-source.wav");
    CHECK(musika::storage::exportSong(project, target.getFile(), rate).failed());
    REQUIRE(target.getFile().loadFileAsData(final));
    CHECK(original == final);
}

TEST_CASE("Splitting a faded audio clip produces the same mix and can be undone in one edit")
{
    const juce::TemporaryFile source(".wav");
    constexpr int rate = 48000;
    writeStem(source.getFile(), 1000, rate);
    auto stream = StreamSource::open(source.getFile(), false);
    REQUIRE(stream != nullptr);

    Project project;
    project.bpm = 120;
    project.assets.push_back({ 1, source.getFile(), rate, 1000, stream });
    project.clips.push_back({ 1, 0, 0, 0, 1, 100, 800, 600, 600, 0 });
    ProjectHistory history;
    history.reset(project);
    auto play = [&]
    {
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(true);
        sequencer.togglePlay();
        return render(sequencer, 800, rate);
    };
    const auto before = play();
    REQUIRE(project.splitAudioClip(1, 16)); // 25 source frames per tick at 120 BPM and 48 kHz
    REQUIRE(history.commit(project));
    REQUIRE(project.clips.size() == 2);
    CHECK(project.clips[1].sourceStart == 500);
    CHECK(project.clips[1].fadeInOffset == 400);
    CHECK(project.clips[0].fadeOutOffset == 400);
    const auto after = play();
    for (int i = 0; i < 800; ++i)
        CHECK(after.getSample(0, i) == Approx(before.getSample(0, i)).margin(1.0e-6));
    REQUIRE(history.restore(project, false));
    CHECK(project.clips.size() == 1);
    CHECK_FALSE(history.dirty(project));
}

TEST_CASE("The built-in synth sustains Piano Roll notes and the filter is in the render and export path")
{
    using musika::plugins::HostedProcessor;
    constexpr int rate = 48000;
    Project project;
    project.bpm = 120;
    const auto index = project.addChannel("Basic Synth", {}, makeTone());
    auto& channel = project.channels[static_cast<std::size_t>(index)];
    channel.instrument.kind = ProcessorKind::tone;
    channel.instrument.name = "Basic Synth";
    channel.destination = 1;
    project.patterns.front().data.addNote(index, { 84, ticksPerStep, ticksPerStep, 0.9f });
    project.clips.push_back({ 1, 0, 0, 1 });

    auto& slot = project.buses[1].effects.emplace_back();
    slot.kind = ProcessorKind::filter;
    slot.name = "Low-pass filter";
    slot.amount = 0.0f;
    juce::String error;
    slot.runtime = HostedProcessor::create(slot, nullptr, rate, false, error);
    REQUIRE(slot.runtime != nullptr);
    const auto run = [&]()
    {
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.setSongMode(true);
        sequencer.togglePlay();
        return render(sequencer, 13000, rate);
    };
    const auto filtered = run();
    slot.bypass = true;
    const auto dry = run();
    CHECK(dry.getMagnitude(0, 0, 6000) == 0.0f);
    CHECK(dry.getMagnitude(0, 6500, 4000) > 0.1f);
    CHECK(dry.getMagnitude(0, 12000, 1000) == 0.0f);
    CHECK(filtered.getMagnitude(0, 6500, 4000) < dry.getMagnitude(0, 6500, 4000) * 0.2f);
    slot.bypass = false;

    const juce::TemporaryFile manifest(".musika"), target(".wav");
    REQUIRE(musika::storage::ProjectSerializer::saveProject(manifest.getFile(), project).wasOk());
    Project reopened;
    REQUIRE(musika::storage::ProjectSerializer::loadProject(manifest.getFile(), reopened).wasOk());
    CHECK(reopened == project);
    REQUIRE(musika::storage::exportSong(reopened, target.getFile(), rate).wasOk());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(target.getFile().createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> exported(2, 4000);
    REQUIRE(reader->read(&exported, 0, 4000, 6500, true, true));
    CHECK(exported.getMagnitude(0, 0, 4000) == Approx(filtered.getMagnitude(0, 6500, 4000)).margin(1.0e-6));
}

TEST_CASE("Channel rack operations support duplicate, replace, remove, sample dedup, and mixer auto-naming")
{
    Project project;
    const auto sampleFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("musika_rack_808.wav");
    auto sample = makeTone();

    const int idx0 = project.addChannel("808 Astronomic", sampleFile, sample);
    REQUIRE(idx0 == 0);
    CHECK(project.channels[0].isAudioSampler());
    CHECK_FALSE(project.channels[0].isInstrument());

    // Sample deduplication returns the same shared_ptr without extra allocation
    CHECK(project.findLoadedSampleForFile(sampleFile).get() == sample.get());

    // Mapping to Insert 1 auto-names Insert 1; Master (0) is never overwritten
    project.setChannelDestination(0, 1);
    CHECK(project.busDisplayName(1) == "808 Astronomic");
    CHECK_FALSE(project.buses[1].customName);
    project.setChannelDestination(0, 0);
    CHECK(project.busDisplayName(0) == "Master");
    CHECK(project.busDisplayName(1) == "Insert 1");

    // Re-map to Insert 2 and rename channel -> Insert 2 updates automatically
    project.setChannelDestination(0, 2);
    CHECK(project.busDisplayName(2) == "808 Astronomic");
    project.renameChannel(0, "Sub 808");
    CHECK(project.channels[0].name == "Sub 808");
    CHECK(project.patterns.front().data.getChannels()[0].name == "Sub 808");
    CHECK(project.busDisplayName(2) == "Sub 808");

    // Manual mixer track rename blocks subsequent auto-overwrites until reset
    project.buses[2].name = "Bass Bus";
    project.buses[2].customName = true;
    project.renameChannel(0, "Heavy 808");
    CHECK(project.busDisplayName(2) == "Bass Bus");
    project.buses[2].customName = false;
    project.buses[2].name.clear();
    project.syncAutoBusName(2);
    CHECK(project.busDisplayName(2) == "Heavy 808");

    // Duplicate channel shares Sample zero-copy and inserts aligned pattern rows
    project.channels[0].colourArgb = 0xffe06c75;
    project.channels[0].iconId = 7;
    SamplerChannel clone = project.channels[0];
    clone.id = nextId(project.channels);
    clone.name = "Heavy 808 (2)";
    const int cloneIdx = project.insertChannelAt(1, std::move(clone));
    REQUIRE(cloneIdx == 1);
    CHECK(project.channels.size() == 2);
    CHECK(project.patterns.front().data.getChannels().size() == 2);
    CHECK(project.channels[1].sample.get() == sample.get());
    CHECK(project.channels[1].colourArgb == 0xffe06c75);
    CHECK(project.channels[1].iconId == 7);

    // Removing the channels clears auto-named mixer inserts back to default
    const int id0 = project.channels[0].id;
    const int id1 = project.channels[1].id;
    REQUIRE(project.removeChannel(id0));
    CHECK(project.busDisplayName(2) == "Heavy 808 (2)");
    REQUIRE(project.removeChannel(id1));
    CHECK(project.busDisplayName(2) == "Insert 2");
}

