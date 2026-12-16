// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioRecorder.h"
#include "engine/Sequencer.h"
#include "engine/StreamSource.h"
#include "plugins/HostedProcessor.h"
#include "storage/ProjectSerializer.h"
#include "ui/MixerComponent.h"

#include <cmath>
#include <memory>
#include <vector>

using namespace musika::engine;
using musika::plugins::HostedProcessor;
using musika::storage::ProjectSerializer;
using musika::ui::MixerComponent;
using Catch::Approx;

namespace
{
constexpr double testRate = 48000.0;

struct TempDir
{
    juce::File dir;
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getNonexistentChildFile("musika_audio_rec_test", ""))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
};

std::shared_ptr<Sample> makeDcSample(float value, int frames, double sampleRate = testRate)
{
    auto sample = std::make_shared<Sample>();
    sample->sampleRate = sampleRate;
    sample->audio.setSize(1, frames);
    std::fill_n(sample->audio.getWritePointer(0), frames, value);
    return sample;
}

ProcessorSlot makeMakeupCompressor(float makeupDb)
{
    ProcessorSlot slot;
    slot.kind = ProcessorKind::compressor;
    slot.name = "Test Comp";
    slot.parameters = defaultEffectParameters(ProcessorKind::compressor);
    (*slot.parameters)[compressor::threshold] = 0.0f;
    (*slot.parameters)[compressor::makeup] = makeupDb;
    juce::String error;
    slot.runtime = HostedProcessor::create(slot, nullptr, testRate, true, error);
    REQUIRE(slot.runtime != nullptr);
    return slot;
}

juce::AudioBuffer<float> readWavFile(const juce::File& file, juce::AudioFormatReader** outReaderMeta = nullptr)
{
    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatReader> reader(wavFormat.createReaderFor(file.createInputStream().release(), true));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
    REQUIRE(reader->read(&buffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true));
    if (outReaderMeta != nullptr)
        *outReaderMeta = reader.release();
    return buffer;
}

juce::File findSingleWav(const juce::File& dir)
{
    const auto files = dir.findChildFiles(juce::File::findFiles, false, "*.wav");
    REQUIRE(files.size() == 1);
    return files.getFirst();
}

std::vector<RecordedTrackResult> stopAndCollectOnce(AudioRecorder& recorder)
{
    std::vector<RecordedTrackResult> results;
    bool done = false;
    recorder.stopSession([&](std::vector<RecordedTrackResult> res)
    {
        results = std::move(res);
        done = true;
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            mm->stopDispatchLoop();
    });

    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && !done)
        mm->runDispatchLoop();

    REQUIRE(done);
    return results;
}

juce::File recordSingleWav(
    const juce::File& outputDir,
    const Project& project,
    Sequencer& sequencer,
    int blocks,
    int blockFrames,
    const float* const* inputPtrs,
    int inputChannels,
    int rtlSamples = 0,
    bool startPlaying = true)
{
    AudioRecorder recorder;
    auto* session = recorder.startSession(project, testRate, outputDir, rtlSamples);
    REQUIRE(session != nullptr);

    sequencer.beginAudioRecording(session);
    if (startPlaying && !sequencer.isPlaying())
        sequencer.togglePlay();

    juce::AudioBuffer<float> out(2, blockFrames);
    for (int b = 0; b < blocks; ++b)
    {
        out.clear();
        sequencer.render(out.getArrayOfWritePointers(), 2, blockFrames, testRate, nullptr, inputPtrs, inputChannels);
    }

    sequencer.endAudioRecording();
    recorder.stopSession({});
    return findSingleWav(outputDir);
}

template <typename Control, typename Match>
Control* findControl(juce::Component& component, const Match& match)
{
    if (auto* control = dynamic_cast<Control*>(&component); control && match(*control))
        return control;
    for (auto* child : component.getChildren())
        if (auto* control = findControl<Control>(*child, match))
            return control;
    return nullptr;
}
} // namespace

TEST_CASE("Schema v9 round-trip, validation, and legacy v1..v8 backward compatibility")
{
    const juce::TemporaryFile target(".musika");

    SECTION("Default inputBinding keeps schemaVersion <= 8; non-default bumps to 9 and round-trips")
    {
        Project plain;
        REQUIRE(ProjectSerializer::saveProject(target.getFile(), plain).wasOk());
        auto plainJson = juce::JSON::parse(target.getFile());
        CHECK(static_cast<int>(plainJson.getProperty("schemaVersion", {})) <= 8);

        Project withInput;
        withInput.buses[1].inputBinding = {
            2, 3, true, RecordingPickup::eq, MonitorMode::on, true, -256
        };
        withInput.buses[2].inputBinding = {
            0, -1, false, RecordingPickup::ext, MonitorMode::off, false, 128
        };
        REQUIRE(ProjectSerializer::saveProject(target.getFile(), withInput).wasOk());
        auto v9Json = juce::JSON::parse(target.getFile());
        CHECK(static_cast<int>(v9Json.getProperty("schemaVersion", {})) == 9);

        Project loaded;
        REQUIRE(ProjectSerializer::loadProject(target.getFile(), loaded).wasOk());
        CHECK(loaded == withInput);
    }

    SECTION("Validation rejects invalid inputBinding fields and Master input binding")
    {
        Project baseline;
        baseline.bpm = 111.0;
        baseline.buses[1].inputBinding = { 0, 1, true, RecordingPickup::fx, MonitorMode::whenArmed, false, 64 };
        REQUIRE(ProjectSerializer::saveProject(target.getFile(), baseline).wasOk());
        const auto validManifest = juce::JSON::parse(target.getFile());

        const auto expectRejected = [&](auto mutator)
        {
            auto copy = juce::JSON::parse(juce::JSON::toString(validManifest));
            auto* buses = copy.getProperty("buses", {}).getArray();
            REQUIRE(buses != nullptr);
            mutator(*buses);
            REQUIRE(target.getFile().replaceWithText(juce::JSON::toString(copy)));

            Project attempt;
            attempt.bpm = 95.0;
            CHECK(ProjectSerializer::loadProject(target.getFile(), attempt).failed());
            CHECK(attempt.bpm == 95.0);
        };

        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("leftChannel", -2);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("leftChannel", maxInputChannels);
        });
        expectRejected([](auto& buses) {
            auto* obj = buses[1].getProperty("inputBinding", {}).getDynamicObject();
            obj->setProperty("leftChannel", -1);
            obj->setProperty("rightChannel", 0);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("rightChannel", maxInputChannels);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("pickup", 5);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("monitorMode", 3);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("manualIdcSamples", maxManualIdcSamples + 1);
        });
        expectRejected([](auto& buses) {
            buses[1].getProperty("inputBinding", {}).getDynamicObject()->setProperty("manualIdcSamples", -maxManualIdcSamples - 1);
        });
        expectRejected([](auto& buses) {
            auto* obj = new juce::DynamicObject();
            obj->setProperty("leftChannel", 0);
            obj->setProperty("rightChannel", -1);
            buses[0].getDynamicObject()->setProperty("inputBinding", juce::var(obj));
        });
    }

    SECTION("Legacy v1..v8 manifests deserialize with default MixerInputBinding")
    {
        // v1 manifest
        REQUIRE(target.getFile().replaceWithText(R"json({
            "schemaVersion":1, "bpm":120,
            "channels":[{"id":1,"name":"Kick","file":"kick.wav","volume":0.8,"pan":0.0,"mixerTrack":1}],
            "patterns":[{"id":1,"name":"P1","sequences":[{"channelId":1,"steps":[true,false,false,false,false,false,false,false,false,false,false,false,false,false,false,false],"notes":[]}]}],
            "clips":[],
            "buses":[{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false},{"gain":1,"pan":0,"muted":false}]
        })json"));
        Project loadedV1;
        REQUIRE(ProjectSerializer::loadProject(target.getFile(), loadedV1).wasOk());
        for (const auto& bus : loadedV1.buses)
            CHECK(bus.inputBinding == MixerInputBinding {});

        // v7 manifest (MIDI routes without inputBinding)
        Project v7Project;
        v7Project.addChannel("Keys", {}, {});
        v7Project.midiRoutes.push_back({ "dev", 1, 1 });
        REQUIRE(ProjectSerializer::saveProject(target.getFile(), v7Project).wasOk());
        CHECK(static_cast<int>(juce::JSON::parse(target.getFile()).getProperty("schemaVersion", {})) == 7);
        Project loadedV7;
        REQUIRE(ProjectSerializer::loadProject(target.getFile(), loadedV7).wasOk());
        for (const auto& bus : loadedV7.buses)
            CHECK(bus.inputBinding == MixerInputBinding {});

        // v8 manifest (schemaVersion 8 without inputBinding)
        auto v8Json = juce::JSON::parse(target.getFile());
        v8Json.getDynamicObject()->setProperty("schemaVersion", 8);
        REQUIRE(target.getFile().replaceWithText(juce::JSON::toString(v8Json)));
        Project loadedV8;
        REQUIRE(ProjectSerializer::loadProject(target.getFile(), loadedV8).wasOk());
        for (const auto& bus : loadedV8.buses)
            CHECK(bus.inputBinding == MixerInputBinding {});
    }
}

TEST_CASE("Input extraction handles mono dual-copy, stereo pairs, and sparse activeInputMask")
{
    constexpr int frames = 64;
    juce::AudioBuffer<float> in(2, frames);
    std::fill_n(in.getWritePointer(0), frames, 0.3f);   // packed index 0
    std::fill_n(in.getWritePointer(1), frames, -0.45f); // packed index 1

    SECTION("Mono and stereo pair extraction via MonitorMode::on")
    {
        Project project;
        project.buses[1].inputBinding = { 0, -1, false, RecordingPickup::ext, MonitorMode::on, false, 0 };
        project.buses[2].inputBinding = { 0, 1, false, RecordingPickup::ext, MonitorMode::on, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b11);

        // First check mono on Bus 1 only
        project.buses[2].muted = true;
        seq.publish(project, 1);
        juce::AudioBuffer<float> out(2, frames);
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(0.3f));
        CHECK(out.getSample(1, 10) == Approx(0.3f));

        // Now mute Bus 1 and unmute stereo Bus 2
        project.buses[1].muted = true;
        project.buses[2].muted = false;
        seq.publish(project, 1);
        out.clear();
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(0.3f));
        CHECK(out.getSample(1, 10) == Approx(-0.45f));
    }

    SECTION("Sparse activeInputMask 0b1010 maps physical channel 3 to callback index 1 and channel 0 to silence")
    {
        Project project;
        // Mask 0b1010 => active physical channels are 1 (packed 0) and 3 (packed 1).
        project.buses[1].inputBinding = { 3, -1, false, RecordingPickup::ext, MonitorMode::on, false, 0 };
        project.buses[2].inputBinding = { 0, -1, false, RecordingPickup::ext, MonitorMode::on, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b1010);
        seq.publish(project, 1);

        juce::AudioBuffer<float> out(2, frames);
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(-0.45f));
        CHECK(out.getSample(1, 10) == Approx(-0.45f));

        // Mute Bus 1 so only Bus 2 (bound to inactive physical ch 0) contributes
        project.buses[1].muted = true;
        seq.publish(project, 1);
        out.clear();
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getMagnitude(0, 0, frames) == 0.0f);
        CHECK(out.getMagnitude(1, 0, frames) == 0.0f);
    }
}

TEST_CASE("All 5 recording DSP taps (EXT, MIX, FX, EQ, LVL) capture exact stage math")
{
    juce::ScopedJuceInitialiser_GUI gui;

    constexpr int frames = 4096;
    juce::AudioBuffer<float> in(2, frames);
    std::fill_n(in.getWritePointer(0), frames, 0.2f);
    std::fill_n(in.getWritePointer(1), frames, 0.2f);

    const auto runTap = [&](RecordingPickup pickup)
    {
        Project project;
        project.bpm = 120.0;
        project.addChannel("Internal", {}, makeDcSample(0.1f, frames));
        project.channels.front().mix = { 1.0f, 0.0f, false };
        project.channels.front().destination = 1;
        project.patterns.front().data.getChannels().front().steps[0] = true;

        auto& bus = project.buses[1];
        bus.effects = { makeMakeupCompressor(6.0f) };
        bus.trackEQ = defaultEffectParameters(ProcessorKind::equalizer);
        (*bus.trackEQ)[1] = 6.0f;
        bus.gain = 0.5f;
        bus.pan = -0.5f; // linear pan: L = 0.5, R = 0.25
        bus.inputBinding = { 0, -1, true, pickup, MonitorMode::on, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1);

        TempDir temp;
        const auto wavFile = recordSingleWav(temp.dir, project, seq, 1, frames, in.getArrayOfReadPointers(), 2);
        return readWavFile(wavFile);
    };

    const float eqFactor = std::pow(10.0f, 6.0f / 20.0f);
    const int tail = frames - 1;

    // EXT: mono 1-ch raw external input (0.2f)
    {
        const auto wav = runTap(RecordingPickup::ext);
        CHECK(wav.getNumChannels() == 1);
        CHECK(wav.getSample(0, tail) == Approx(0.2f).margin(1e-5f));
    }
    // MIX: internal (0.1f) + external (0.2f) = 0.3f
    {
        const auto wav = runTap(RecordingPickup::mix);
        CHECK(wav.getNumChannels() == 2);
        CHECK(wav.getSample(0, tail) == Approx(0.3f).margin(1e-5f));
        CHECK(wav.getSample(1, tail) == Approx(0.3f).margin(1e-5f));
    }
    // FX: 0.3f * +6 dB insert EQ
    {
        const auto wav = runTap(RecordingPickup::fx);
        CHECK(wav.getSample(0, tail) == Approx(0.3f * eqFactor).margin(5e-4f));
        CHECK(wav.getSample(1, tail) == Approx(0.3f * eqFactor).margin(5e-4f));
    }
    // EQ: FX * +6 dB track EQ
    {
        const auto wav = runTap(RecordingPickup::eq);
        CHECK(wav.getSample(0, tail) == Approx(0.3f * eqFactor * eqFactor).margin(1e-3f));
        CHECK(wav.getSample(1, tail) == Approx(0.3f * eqFactor * eqFactor).margin(1e-3f));
    }
    // LVL: EQ * gain(0.5) * pan(-0.5 -> L=1.0, R=0.5)
    {
        const auto wav = runTap(RecordingPickup::lvl);
        const float expectedEq = 0.3f * eqFactor * eqFactor;
        CHECK(wav.getSample(0, tail) == Approx(expectedEq * 0.5f).margin(1e-3f));
        CHECK(wav.getSample(1, tail) == Approx(expectedEq * 0.25f).margin(1e-3f));
    }
}

TEST_CASE("Software monitoring gate and routing isolation")
{
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr int frames = 256;
    juce::AudioBuffer<float> in(2, frames);
    std::fill_n(in.getWritePointer(0), frames, 0.4f);
    std::fill_n(in.getWritePointer(1), frames, 0.4f);

    SECTION("Monitor Off records EXT while Master outputs only internal source (zero external bleed)")
    {
        Project project;
        project.addChannel("Internal", {}, makeDcSample(0.15f, frames));
        project.channels.front().mix = { 1.0f, 0.0f, false };
        project.channels.front().destination = 1;
        project.patterns.front().data.getChannels().front().steps[0] = true;
        project.buses[1].inputBinding = { 0, -1, true, RecordingPickup::ext, MonitorMode::off, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1);

        TempDir temp;
        AudioRecorder recorder;
        auto* session = recorder.startSession(project, testRate, temp.dir, 0);
        REQUIRE(session != nullptr);
        seq.beginAudioRecording(session);
        seq.togglePlay();

        juce::AudioBuffer<float> out(2, frames);
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(0.15f));
        CHECK(out.getSample(1, 10) == Approx(0.15f));

        seq.endAudioRecording();
        recorder.stopSession({});
        const auto wav = readWavFile(findSingleWav(temp.dir));
        CHECK(wav.getSample(0, 10) == Approx(0.4f).margin(1e-5f));
    }

    SECTION("Monitor Off with FX/EQ on dedicated track records wet signal while Master outputs 0.0f")
    {
        Project project;
        project.addChannel("Internal", {}, makeDcSample(0.4f, 4096));
        project.channels.front().mix = { 1.0f, 0.0f, false };
        project.channels.front().destination = 1;
        project.patterns.front().data.getChannels().front().steps[0] = true;
        project.buses[1].gain = 0.0f;
        project.buses[1].effects = { makeMakeupCompressor(6.0f) };
        project.buses[1].inputBinding = { 0, -1, true, RecordingPickup::fx, MonitorMode::off, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1);

        TempDir temp;
        AudioRecorder recorder;
        auto* session = recorder.startSession(project, testRate, temp.dir, 0);
        REQUIRE(session != nullptr);
        seq.beginAudioRecording(session);
        seq.togglePlay();

        juce::AudioBuffer<float> inLong(2, 4096);
        std::fill_n(inLong.getWritePointer(0), 4096, 0.4f);
        std::fill_n(inLong.getWritePointer(1), 4096, 0.4f);
        juce::AudioBuffer<float> out(2, 4096);
        seq.render(out.getArrayOfWritePointers(), 2, 4096, testRate, nullptr, inLong.getArrayOfReadPointers(), 2);
        CHECK(out.getMagnitude(0, 0, 4096) == 0.0f);
        CHECK(out.getMagnitude(1, 0, 4096) == 0.0f);

        seq.endAudioRecording();
        recorder.stopSession({});
        const auto wav = readWavFile(findSingleWav(temp.dir));
        CHECK(wav.getSample(0, 4095) == Approx(0.4f * std::pow(10.0f, 6.0f / 20.0f)).margin(5e-4f));
    }

    SECTION("Monitor WhenArmed outputs external audio iff recordArmed is true; Monitor On outputs while stopped")
    {
        Project project;
        project.buses[1].inputBinding = { 0, -1, false, RecordingPickup::ext, MonitorMode::whenArmed, false, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1);

        juce::AudioBuffer<float> out(2, frames);
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getMagnitude(0, 0, frames) == 0.0f);

        project.buses[1].inputBinding.recordArmed = true;
        seq.publish(project, 1);
        out.clear();
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(0.4f));

        project.buses[1].inputBinding.recordArmed = false;
        project.buses[1].inputBinding.monitorMode = MonitorMode::on;
        seq.publish(project, 1);
        out.clear();
        REQUIRE_FALSE(seq.isPlaying());
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(out.getSample(0, 10) == Approx(0.4f));
    }
}

TEST_CASE("alwaysMeterExt meters stopped muted/zero-gain bus, and Solo does not drop armed recording")
{
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr int frames = 128;
    juce::AudioBuffer<float> in(2, frames);
    std::fill_n(in.getWritePointer(0), frames, 0.55f);
    std::fill_n(in.getWritePointer(1), frames, 0.25f);

    SECTION("alwaysMeterExt reports input peak when Monitor=Off, gain=0.0f, and transport stopped")
    {
        Project project;
        project.buses[1].gain = 0.0f;
        project.buses[1].inputBinding = { 0, 1, false, RecordingPickup::ext, MonitorMode::off, true, 0 };

        Sequencer seq;
        seq.setInputChannelMap(true, 0b11);
        seq.publish(project, 1);
        REQUIRE_FALSE(seq.isPlaying());

        juce::AudioBuffer<float> out(2, frames);
        seq.render(out.getArrayOfWritePointers(), 2, frames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        CHECK(seq.meter(1) == 0.0f);
        CHECK(seq.extStereoMeter(1).left == Approx(0.55f));
        CHECK(seq.extStereoMeter(1).right == Approx(0.25f));
    }

    SECTION("Soloing Bus 2 does not drop armed recording on Bus 1")
    {
        Project project;
        project.buses[1].inputBinding = { 0, -1, true, RecordingPickup::ext, MonitorMode::on, false, 0 };

        SoloTracks solo;
        solo.set(2);
        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1, solo);

        TempDir temp;
        const auto wavFile = recordSingleWav(temp.dir, project, seq, 2, frames, in.getArrayOfReadPointers(), 2);
        const auto wav = readWavFile(wavFile);
        CHECK(wav.getNumSamples() == 2 * frames);
        CHECK(wav.getSample(0, 10) == Approx(0.55f).margin(1e-5f));
    }
}

TEST_CASE("DiskRecorderStream writes 32-bit float WAVs, handles positive/negative IDC, and streams multi-block")
{
    juce::ScopedJuceInitialiser_GUI gui;

    SECTION("1-ch and 2-ch 32-bit float WAVs readable by StreamSource::open()")
    {
        TempDir temp;
        const juce::File monoFile = temp.dir.getChildFile("mono.wav");
        const juce::File stereoFile = temp.dir.getChildFile("stereo.wav");

        std::vector<float> left { 0.1f, 0.2f, 0.3f, 0.4f };
        std::vector<float> right { -0.1f, -0.2f, -0.3f, -0.4f };
        juce::AudioBuffer<float> scratch(2, 64);
        scratch.clear();

        DiskRecorderStream monoStream(1, 1, monoFile, testRate, false, 0);
        REQUIRE(monoStream.open());
        monoStream.pushBlock(left.data(), left.data(), 4);
        const auto monoRes = monoStream.finalize(scratch, 0);
        CHECK(monoRes.frames == 4);
        CHECK(monoRes.droppedFrames == 0);

        DiskRecorderStream stereoStream(2, 2, stereoFile, testRate, true, 0);
        REQUIRE(stereoStream.open());
        stereoStream.pushBlock(left.data(), right.data(), 4);
        const auto stereoRes = stereoStream.finalize(scratch, 0);
        CHECK(stereoRes.frames == 4);
        CHECK(stereoRes.droppedFrames == 0);

        juce::AudioFormatReader* rawReader = nullptr;
        const auto monoBuf = readWavFile(monoFile, &rawReader);
        std::unique_ptr<juce::AudioFormatReader> meta(rawReader);
        CHECK(meta->numChannels == 1);
        CHECK(meta->bitsPerSample == 32);
        CHECK(meta->usesFloatingPointData);
        CHECK(monoBuf.getSample(0, 2) == Approx(0.3f));

        auto monoSource = StreamSource::open(monoFile, false);
        REQUIRE(monoSource != nullptr);
        CHECK(monoSource->sampleRate() == testRate);
        CHECK(monoSource->length() == 4);

        auto stereoSource = StreamSource::open(stereoFile, false);
        REQUIRE(stereoSource != nullptr);
        CHECK(stereoSource->length() == 4);
    }

    SECTION("Positive net IDC discards exact initial samples; negative net IDC prepends exact silent frames")
    {
        TempDir temp;
        juce::AudioBuffer<float> scratch(2, 64);
        scratch.clear();

        std::vector<float> ramp(32);
        for (int i = 0; i < 32; ++i)
            ramp[static_cast<std::size_t>(i)] = static_cast<float>(i + 1) * 0.01f;

        // Positive net IDC: rtl(10) + manual(5) = 15 discarded
        const juce::File posFile = temp.dir.getChildFile("pos_idc.wav");
        DiskRecorderStream posStream(1, 1, posFile, testRate, false, 15);
        REQUIRE(posStream.open());
        posStream.pushBlock(ramp.data(), ramp.data(), 32);
        const auto posRes = posStream.finalize(scratch, 0);
        REQUIRE(posRes.frames == 17);
        const auto posWav = readWavFile(posFile);
        CHECK(posWav.getSample(0, 0) == Approx(0.16f).margin(1e-5f));
        CHECK(posWav.getSample(0, 16) == Approx(0.32f).margin(1e-5f));

        // Negative net IDC: rtl(10) + manual(-25) = -15 => 15 silent frames prepended
        const juce::File negFile = temp.dir.getChildFile("neg_idc.wav");
        DiskRecorderStream negStream(1, 1, negFile, testRate, false, -15);
        REQUIRE(negStream.open());
        negStream.pushBlock(ramp.data(), ramp.data(), 32);
        const auto negRes = negStream.finalize(scratch, 0);
        REQUIRE(negRes.frames == 47);
        const auto negWav = readWavFile(negFile);
        for (int i = 0; i < 15; ++i)
            CHECK(negWav.getSample(0, i) == 0.0f);
        CHECK(negWav.getSample(0, 15) == Approx(0.01f).margin(1e-5f));
        CHECK(negWav.getSample(0, 46) == Approx(0.32f).margin(1e-5f));
    }

    SECTION("Multi-block Sequencer::render + AudioRecorder writer thread achieves zero droppedFrames")
    {
        constexpr int blockFrames = 256;
        constexpr int blocks = 12;
        juce::AudioBuffer<float> in(2, blockFrames);
        for (int i = 0; i < blockFrames; ++i)
            in.setSample(0, i, static_cast<float>(i + 1) * 0.001f);

        Project project;
        project.buses[1].inputBinding = { 0, -1, true, RecordingPickup::ext, MonitorMode::off, false, 4 };
        Sequencer seq;
        seq.setInputChannelMap(true, 0b01);
        seq.publish(project, 1);

        TempDir temp;
        AudioRecorder recorder;
        auto* session = recorder.startSession(project, testRate, temp.dir, 6); // netIdc = 10
        REQUIRE(session != nullptr);
        seq.beginAudioRecording(session);
        seq.togglePlay();
        juce::AudioBuffer<float> out(2, blockFrames);
        for (int b = 0; b < blocks; ++b)
        {
            out.clear();
            seq.render(out.getArrayOfWritePointers(), 2, blockFrames, testRate, nullptr, in.getArrayOfReadPointers(), 2);
        }
        seq.endAudioRecording();
        const auto results = stopAndCollectOnce(recorder);
        REQUIRE(results.size() == 1);
        CHECK(results.front().droppedFrames == 0);
        CHECK(results.front().frames == blocks * blockFrames - 10);
        const auto wav = readWavFile(results.front().file);
        CHECK(wav.getSample(0, 0) == Approx(0.011f).margin(1e-5f));
    }
}

TEST_CASE("Headless MixerComponent exposes Arm button and Track tab input/recording controls")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Project project;
    Sequencer sequencer;
    MixerComponent mixer(project, sequencer);
    mixer.setSize(900, 500);
    mixer.setAvailableInputs({ { 0, "In 1" }, { 1, "In 2" } });

    auto* armBus1 = findControl<juce::Button>(mixer, [](const auto& c) { return c.getTitle() == "Record arm Insert 1"; });
    REQUIRE(armBus1 != nullptr);
    int armChanges = 0;
    mixer.onArmChange = [&] { ++armChanges; };
    armBus1->setToggleState(true, juce::dontSendNotification);
    armBus1->onClick();
    CHECK(project.buses[1].inputBinding.recordArmed);
    CHECK(armChanges == 1);
    armBus1->setToggleState(false, juce::dontSendNotification);
    armBus1->onClick();
    CHECK_FALSE(project.buses[1].inputBinding.recordArmed);
    CHECK(armChanges == 2);

    auto* trackTab = findControl<juce::Button>(mixer, [](const auto& c) { return c.getButtonText() == "Track"; });
    REQUIRE(trackTab != nullptr);
    trackTab->onClick();

    auto* inputBox = findControl<juce::ComboBox>(mixer, [](const auto& c) { return c.getTitle() == "Audio input"; });
    auto* pickupBox = findControl<juce::ComboBox>(mixer, [](const auto& c) { return c.getTitle() == "Recording pickup"; });
    auto* monitorBox = findControl<juce::ComboBox>(mixer, [](const auto& c) { return c.getTitle() == "Software monitor"; });
    auto* alwaysMeter = findControl<juce::ToggleButton>(mixer, [](const auto& c) { return c.getTitle() == "Always meter external input"; });
    auto* idcSlider = findControl<juce::Slider>(mixer, [](const auto& c) { return c.getTitle() == "Manual IDC"; });

    REQUIRE(inputBox != nullptr);
    REQUIRE(pickupBox != nullptr);
    REQUIRE(monitorBox != nullptr);
    REQUIRE(alwaysMeter != nullptr);
    REQUIRE(idcSlider != nullptr);

    // Master (bus 0) is selected initially -> Audio input must be disabled
    CHECK(mixer.selectedBus() == 0);
    CHECK_FALSE(inputBox->isEnabled());

    // Select Insert 1 via its strip name button
    auto* strip1Name = findControl<juce::Button>(mixer, [](const auto& c) { return c.getButtonText() == "Insert 1"; });
    REQUIRE(strip1Name != nullptr);
    strip1Name->onClick();
    CHECK(mixer.selectedBus() == 1);
    CHECK(inputBox->isEnabled());
}
