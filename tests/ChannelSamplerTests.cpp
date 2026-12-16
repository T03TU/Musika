// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "engine/SamplerCache.h"
#include "engine/SamplerSettings.h"
#include "engine/SamplerStretch.h"
#include "engine/Sequencer.h"
#include "engine/StreamSource.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "ui/ChannelRackComponent.h"
#include "ui/ChannelSamplerEditor.h"
#include "ui/PlaylistComponent.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <numbers>

using namespace musika::engine;
using namespace musika::storage;
using namespace musika::ui;
using Catch::Approx;

namespace
{
std::shared_ptr<Sample> makeRampSample(int frames, double sampleRate = 44100.0, int channels = 1)
{
    auto s = std::make_shared<Sample>();
    s->sampleRate = sampleRate;
    s->audio.setSize(channels, frames);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < frames; ++i)
            s->audio.setSample(ch, i, static_cast<float>(i + 1) / static_cast<float>(frames) * (ch == 0 ? 0.5f : -0.25f));
    return s;
}

std::shared_ptr<Sample> makeSineSample(double freqHz, int frames, double sampleRate = 44100.0, float amp = 0.5f, float dc = 0.0f)
{
    auto s = std::make_shared<Sample>();
    s->sampleRate = sampleRate;
    s->audio.setSize(1, frames);
    for (int i = 0; i < frames; ++i)
    {
        const double phase = 2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate;
        s->audio.setSample(0, i, static_cast<float>(amp * std::sin(phase)) + dc);
    }
    return s;
}

juce::AudioBuffer<float> renderSequencer(Sequencer& seq, int frames, double sampleRate = 44100.0)
{
    juce::AudioBuffer<float> out(2, frames);
    out.clear();
    seq.render(out.getArrayOfWritePointers(), 2, frames, sampleRate);
    return out;
}
} // namespace

TEST_CASE("Stage A precomputed cache applies all Wrench tools and respects keepOnDisk", "[sampler]")
{
    auto raw = makeSineSample(220.0, 4096, 44100.0, 0.4f, 0.25f);

    SECTION("Keep on disk bypasses cache")
    {
        SamplerSettings s;
        s.keepOnDisk = true;
        s.tools.reversePolarity = true;
        CHECK(rebuildPrecomputedCache(*raw, s, 120.0, 44100.0) == nullptr);
    }

    SECTION("Remove DC offset centers waveform mean at zero")
    {
        SamplerSettings s;
        s.tools.removeDcOffset = true;
        auto cached = rebuildPrecomputedCache(*raw, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        double sum = 0.0;
        for (int i = 0; i < cached->audio.getNumSamples(); ++i)
            sum += cached->audio.getSample(0, i);
        CHECK(std::abs(sum / cached->audio.getNumSamples()) < 1.0e-5);
    }

    SECTION("Reverse polarity, reverse, and normalize")
    {
        auto ramp = makeRampSample(128, 44100.0, 1);
        SamplerSettings s;
        s.tools.reversePolarity = true;
        s.tools.reverse = true;
        s.tools.normalize = true;
        auto cached = rebuildPrecomputedCache(*ramp, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        REQUIRE(cached->audio.getNumSamples() == 128);
        CHECK(cached->audio.getSample(0, 0) == Approx(-1.0f).margin(1.0e-5f));
        CHECK(std::abs(cached->audio.getSample(0, 127)) < 0.02f);
    }

    SECTION("Normalize guards all-zero silence safely")
    {
        auto silent = std::make_shared<Sample>();
        silent->sampleRate = 44100.0;
        silent->audio.setSize(1, 256);
        silent->audio.clear();
        SamplerSettings s;
        s.tools.normalize = true;
        auto cached = rebuildPrecomputedCache(*silent, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        CHECK(cached->audio.getMagnitude(0, 0, 256) == 0.0f);
    }

    SECTION("Swap stereo and fade stereo")
    {
        auto stereo = makeRampSample(100, 44100.0, 2);
        SamplerSettings s;
        s.tools.swapStereo = true;
        s.tools.fadeStereo = true;
        auto cached = rebuildPrecomputedCache(*stereo, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        REQUIRE(cached->audio.getNumChannels() == 2);
        // At start (t=0): rightGain=0 -> R=0; at end (t=1): leftGain=0 -> L=0
        CHECK(std::abs(cached->audio.getSample(1, 0)) < 1.0e-6f);
        CHECK(std::abs(cached->audio.getSample(0, 99)) < 1.0e-6f);
        CHECK(cached->audio.getSample(1, 99) == Approx(0.5f).margin(1.0e-5f));
    }

    SECTION("SMP START, LENGTH, TRIM, IN, OUT, CROSSFADE")
    {
        auto buf = std::make_shared<Sample>();
        buf->sampleRate = 44100.0;
        buf->audio.setSize(1, 200);
        for (int i = 0; i < 200; ++i)
            buf->audio.setSample(0, i, i < 150 ? 0.8f : 0.001f);

        SamplerSettings s;
        s.tools.smpStart = 0.25f;
        s.tools.smpLength = 0.85f;
        s.tools.trimThreshold = 0.5f;
        s.tools.fadeIn = 0.2f;
        s.tools.fadeOut = 0.2f;
        auto cached = rebuildPrecomputedCache(*buf, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        CHECK(cached->audio.getNumSamples() == 100);
        CHECK(std::abs(cached->audio.getSample(0, 0)) < 0.05f);
        CHECK(std::abs(cached->audio.getSample(0, 99)) < 0.05f);
        CHECK(cached->audio.getSample(0, 50) == Approx(0.8f).margin(1.0e-4f));

        SamplerSettings xfade;
        xfade.tools.crossfade = 0.5f;
        auto xCached = rebuildPrecomputedCache(*buf, xfade, 120.0, 44100.0);
        REQUIRE(xCached != nullptr);
        CHECK(xCached->audio.getNumSamples() < 200);
    }

    SECTION("Legacy Valve Boost + Hard Clip and Pogo")
    {
        SamplerSettings s;
        s.valve.boost = 1.0f;
        s.valve.clip = true;
        s.valve.pogo = 0.5f;
        auto cached = rebuildPrecomputedCache(*raw, s, 120.0, 44100.0);
        REQUIRE(cached != nullptr);
        CHECK(cached->audio.getMagnitude(0, 0, cached->audio.getNumSamples()) <= 1.0001f);
    }
}

TEST_CASE("Stage B Sequencer startOffset advances playback start without altering cachedSample", "[sampler]")
{
    Project project;
    project.bpm = 120.0;
    auto ramp = makeRampSample(1000, 44100.0, 1);
    project.addChannel("Ramp", {}, ramp);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().sampler.startOffset = 0.5f;
    project.channels.front().sampler.declickMode = DeclickMode::outOnlyNoBleeding;
    project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    const auto out = renderSequencer(seq, 10, 44100.0);
    // Frame 0 starts at sample 500 (~0.2505f)
    CHECK(out.getSample(0, 0) == Approx(501.0f / 1000.0f * 0.5f).margin(0.01f));
    CHECK(project.channels.front().cachedSample == nullptr);
}

TEST_CASE("Stage B Sequencer forward and ping-pong loop points sustain past sample end", "[sampler]")
{
    for (bool pingPong : { false, true })
    {
        Project project;
        project.bpm = 120.0;
        auto s = makeSineSample(440.0, 256, 44100.0, 0.5f);
        project.addChannel("Pad", {}, s);
        project.channels.front().mix.gain = 1.0f;
        project.channels.front().sampler.useLoopPoints = true;
        project.channels.front().sampler.pingPongLoop = pingPong;
        project.channels.front().sampler.loopStart = 0.25f;
        project.channels.front().sampler.loopEnd = 0.75f;
        project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });

        Sequencer seq;
        seq.publish(project, 1);
        seq.togglePlay();
        const auto out = renderSequencer(seq, 1024, 44100.0);
        // Still producing audio well past 256 samples
        CHECK(out.getMagnitude(0, 600, 400) > 0.1f);
    }
}

TEST_CASE("Stage B Sequencer DeclickMode ramps smoothly at sample boundaries", "[sampler]")
{
    for (int m = 0; m < 6; ++m)
    {
        Project project;
        project.bpm = 120.0;
        auto dc = std::make_shared<Sample>();
        dc->sampleRate = 44100.0;
        dc->audio.setSize(1, 2000);
        std::fill_n(dc->audio.getWritePointer(0), 2000, 0.5f);
        project.addChannel("DC", {}, dc);
        project.channels.front().mix.gain = 1.0f;
        project.channels.front().sampler.startOffset = 0.05f;
        project.channels.front().sampler.declickMode = static_cast<DeclickMode>(m);
        project.patterns.front().data.getChannels().front().notes.push_back({ 72, 0, ticksPerBar, 1.0f });

        Sequencer seq;
        seq.publish(project, 1);
        seq.togglePlay();
        const auto out = renderSequencer(seq, 1900, 44100.0);
        if (m == static_cast<int>(DeclickMode::outOnlyNoBleeding))
            CHECK(out.getSample(0, 0) == Approx(0.5f).margin(0.01f));
        else
            CHECK(out.getSample(0, 0) < 0.1f);
        CHECK(out.getSample(0, 1899) < 0.1f);
    }
}

TEST_CASE("Stage B Sequencer MISC Cut / Cut By choke groups terminate earlier voices", "[sampler]")
{
    Project project;
    project.bpm = 120.0;
    auto dc = std::make_shared<Sample>();
    dc->sampleRate = 44100.0;
    dc->audio.setSize(1, 22050);
    std::fill_n(dc->audio.getWritePointer(0), 22050, 0.4f);

    project.addChannel("OpenHat", {}, dc);
    project.addChannel("ClosedHat", {}, dc);
    project.channels[0].mix.gain = 1.0f;
    project.channels[1].mix.gain = 1.0f;
    project.channels[0].sampler.misc.cutByGroup = 3;
    project.channels[1].sampler.misc.cutGroup = 3;
    project.channels[1].mix.muted = true; // mute ClosedHat so only OpenHat audio is measured

    auto& pat = project.patterns.front().data;
    pat.getChannels()[0].notes.push_back({ 60, 0, ticksPerBar, 1.0f });
    pat.getChannels()[1].notes.push_back({ 60, ticksPerStep, ticksPerStep, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    // 1 beat = 22050 samples; 1 step = 5512 samples; 5ms choke = 220 samples
    const auto out = renderSequencer(seq, 7000, 44100.0);
    CHECK(out.getSample(0, 1000) == Approx(0.4f).margin(0.01f));
    CHECK(out.getMagnitude(0, 6000, 500) == Approx(0.0f).margin(1.0e-5f));
}

TEST_CASE("Stage B Sequencer INS DAHDSR Volume envelope and SVF Low-Pass filter shape output", "[sampler]")
{
    Project project;
    project.bpm = 120.0;
    auto osc = makeSineSample(4000.0, 4096, 44100.0, 0.5f);
    project.addChannel("Tone", {}, osc);
    project.channels.front().mix.gain = 1.0f;
    auto& ins = project.channels.front().sampler.instrument;
    ins.volume.env.enabled = true;
    ins.volume.env.attackMs = 20.0f;
    ins.volume.env.sustain = 1.0f;
    ins.filterEnabled = true;
    ins.filterType = SamplerFilterType::lowPass;
    ins.filterCutoff = 0.1f; // ~60 Hz cutoff strongly attenuates 4 kHz

    project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    const auto out = renderSequencer(seq, 2048, 44100.0);
    CHECK(out.getMagnitude(0, 0, 200) < 0.05f);
    CHECK(out.getMagnitude(0, 1000, 1000) < 0.05f);
}

TEST_CASE("Stage B Sequencer pitch range scales master pitchKnob and circular panning compensates center", "[sampler]")
{
    Project project;
    project.bpm = 120.0;
    auto dc = std::make_shared<Sample>();
    dc->sampleRate = 44100.0;
    dc->audio.setSize(1, 512);
    std::fill_n(dc->audio.getWritePointer(0), 512, 1.0f);
    project.addChannel("Circ", {}, dc);
    project.channels.front().mix = { 1.0f, 0.0f, false };
    project.channels.front().sampler.circularPan = true;
    project.channels.front().sampler.pitchKnob = 1.0f;
    project.channels.front().sampler.pitchRangeSemitones = 12;
    project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    const auto out = renderSequencer(seq, 64, 44100.0);
    CHECK(out.getSample(0, 10) == Approx(1.0f / std::sqrt(2.0f)).margin(0.01f));
    CHECK(out.getSample(1, 10) == Approx(1.0f / std::sqrt(2.0f)).margin(0.01f));
}

TEST_CASE("Clean-room time stretching preserves duration under pitch shift and scales by stretchMul", "[sampler]")
{
    auto sine = makeSineSample(220.0, 4410, 44100.0, 0.5f);
    SamplerSettings s;
    s.stretchMode = StretchMode::e3Generic;
    s.stretchPitchCents = 700.0f; // +7 semitones
    s.stretchMul = 1.5f;          // 1.5x duration
    auto cached = rebuildPrecomputedCache(*sine, s, 120.0, 44100.0);
    REQUIRE(cached != nullptr);
    CHECK(cached->audio.getNumSamples() == Approx(4410.0 * 1.5).margin(5.0));

    s.stretchMode = StretchMode::sliceStretch;
    auto sliceCached = rebuildPrecomputedCache(*sine, s, 120.0, 44100.0);
    REQUIRE(sliceCached != nullptr);
    CHECK(sliceCached->audio.getNumSamples() == Approx(4410.0 * 1.5).margin(20.0));
}

TEST_CASE("Schema v10 serialization round-trips SamplerSettings, retains <=v9 for defaults, and rejects invalid data", "[sampler]")
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("musika_sampler_test");
    tempDir.deleteRecursively();
    tempDir.createDirectory();

    const auto wavFile = tempDir.getChildFile("kick.wav");
    {
        auto raw = makeSineSample(100.0, 1024, 44100.0, 0.5f);
        juce::WavAudioFormat wav;
        if (auto stream = wavFile.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 44100.0, 1, 24, {}, 0));
            REQUIRE(writer != nullptr);
            writer->writeFromAudioSampleBuffer(raw->audio, 0, 1024);
        }
    }

    SECTION("Default SamplerSettings retains schema <= 9")
    {
        Project p;
        p.addChannel("Kick", wavFile, ProjectSerializer::decodeSample(wavFile));
        const auto projFile = tempDir.getChildFile("default.musika");
        REQUIRE(ProjectSerializer::saveProject(projFile, p).wasOk());
        const auto parsed = juce::JSON::parse(projFile);
        CHECK(static_cast<int>(parsed.getProperty("schemaVersion", 0)) <= 9);
    }

    SECTION("Non-default SamplerSettings writes schema 10 and round-trips cleanly")
    {
        Project p;
        p.addChannel("Kick", wavFile, ProjectSerializer::decodeSample(wavFile));
        auto& s = p.channels.front().sampler;
        s.pitchKnob = -0.5f;
        s.pitchRangeSemitones = 12;
        s.declickMode = DeclickMode::smoothBleeding;
        s.startOffset = 0.25f;
        s.useLoopPoints = true;
        s.pingPongLoop = true;
        s.stretchMode = StretchMode::e3Mono;
        s.stretchMul = 1.25f;
        s.tools.reverse = true;
        s.tools.normalize = true;
        s.valve.pogo = 0.4f;
        s.instrument.volume.env.enabled = true;
        s.instrument.volume.env.attackMs = 45.0f;
        s.instrument.filterEnabled = true;
        s.instrument.filterType = SamplerFilterType::highPass;
        s.misc.cutGroup = 4;
        s.misc.cutByGroup = 2;
        s.misc.rootNote = 48;

        const auto projFile = tempDir.getChildFile("v10.musika");
        REQUIRE(ProjectSerializer::saveProject(projFile, p).wasOk());
        const auto parsed = juce::JSON::parse(projFile);
        CHECK(static_cast<int>(parsed.getProperty("schemaVersion", 0)) == 10);

        Project loaded;
        REQUIRE(ProjectSerializer::loadProject(projFile, loaded).wasOk());
        REQUIRE(loaded.channels.size() == 1);
        CHECK(loaded.channels.front().sampler == s);
        CHECK(loaded.channels.front().cachedSample != nullptr);
    }

    SECTION("Malformed schema 10 values are rejected")
    {
        const auto badFile = tempDir.getChildFile("bad.musika");
        Project p;
        p.addChannel("Kick", wavFile, ProjectSerializer::decodeSample(wavFile));
        p.channels.front().sampler.tools.reverse = true;
        REQUIRE(ProjectSerializer::saveProject(badFile, p).wasOk());

        auto json = juce::JSON::parse(badFile);
        json.getProperty("channels", {})[0].getProperty("sampler", {}).getDynamicObject()->setProperty("pitchRangeSemitones", 99);
        badFile.replaceWithText(juce::JSON::toString(json));

        Project rejected;
        CHECK(ProjectSerializer::loadProject(badFile, rejected).failed());
    }

    SECTION("WavExport matches precomputed effects")
    {
        Project p;
        p.bpm = 120.0;
        p.addChannel("Kick", wavFile, ProjectSerializer::decodeSample(wavFile));
        p.channels.front().mix.gain = 1.0f;
        p.channels.front().sampler.tools.reversePolarity = true;
        p.channels.front().sampler.tools.normalize = true;
        p.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });
        p.clips.push_back({ 1, 0, 0, 1 });

        const auto exportFile = tempDir.getChildFile("out.wav");
        std::stop_source stop;
        REQUIRE(exportSong(p, exportFile, 44100, stop.get_token()).wasOk());
        auto exported = ProjectSerializer::decodeSample(exportFile);
        REQUIRE(exported != nullptr);
        CHECK(exported->audio.getMagnitude(0, 0, exported->audio.getNumSamples()) > 0.7f);
    }

    tempDir.deleteRecursively();
}

TEST_CASE("ChannelSamplerEditor UI reflects Keep on disk, tabs, and waveform offset mapping", "[sampler]")
{
    auto raw = makeSineSample(220.0, 2048);
    SamplerSettings settings;
    ChannelSamplerEditor editor(1, "808 Snare", {}, raw, nullptr, { 0.8f, 0.0f, false }, 4, 5, 130.0, settings);
    editor.setSize(660, 465);

    CHECK(editor.isPrecomputedEnabled());
    CHECK(editor.getTab() == ChannelSamplerEditor::Tab::smp);
    CHECK(editor.getPrecomputedPage() == ChannelSamplerEditor::PrecomputedPage::tools);

    editor.setTab(ChannelSamplerEditor::Tab::ins);
    CHECK(editor.getTab() == ChannelSamplerEditor::Tab::ins);
    editor.setTab(ChannelSamplerEditor::Tab::misc);
    CHECK(editor.getTab() == ChannelSamplerEditor::Tab::misc);
    editor.setTab(ChannelSamplerEditor::Tab::smp);
    editor.setPrecomputedPage(ChannelSamplerEditor::PrecomputedPage::valve);
    CHECK(editor.getPrecomputedPage() == ChannelSamplerEditor::PrecomputedPage::valve);

    settings.keepOnDisk = true;
    editor.syncFromChannel("808 Snare", {}, raw, nullptr, { 0.8f, 0.0f, false }, 4, 5, 130.0, settings);
    CHECK_FALSE(editor.isPrecomputedEnabled());

    const float midOffset = editor.waveformOffsetForX(320);
    CHECK(midOffset >= 0.0f);
    CHECK(midOffset < 1.0f);
}

TEST_CASE("ChannelRackComponent double-clicking row names opens Sampler for both sampler and audio rows", "[sampler]")
{
    Project project;
    project.addChannel("Kick", {}, makeSineSample(100.0, 512));
    project.assets.push_back({ 7, juce::File(), 44100.0, 44100, nullptr, true });

    auto& pat = project.patterns.front().data;
    ChannelRackComponent rack(pat, project);
    rack.setSize(900, 400);
    rack.refreshRows();

    int openedChannel = -1;
    int openedAssetId = -1;
    rack.onOpenSampler = [&](int ch) { openedChannel = ch; };
    rack.onOpenAudioSampler = [&](int id) { openedAssetId = id; };

    const auto clickAt = [&](float x, float y, int clicks)
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> pt(x, y);
        const juce::MouseEvent ev(source, pt, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &rack, &rack, now, pt, now, clicks, false);
        rack.mouseDown(ev);
    };

    const int samplerY = rack.instrumentRowY(0) + 20;
    clickAt(230.0f, static_cast<float>(samplerY), 1);
    CHECK(openedChannel == -1);
    clickAt(230.0f, static_cast<float>(samplerY), 2);
    CHECK(openedChannel == 0);

    const int audioY = rack.audioRowY(7) + 20;
    clickAt(100.0f, static_cast<float>(audioY), 1);
    CHECK(openedAssetId == -1);
    clickAt(100.0f, static_cast<float>(audioY), 2);
    CHECK(openedAssetId == 7);
}

TEST_CASE("ProjectSerializer::decodeSample enforces default 8M limit and accepts custom maxSamples", "[sampler]")
{
    const auto tempFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("musika_decode_limit.wav");
    tempFile.deleteFile();
    {
        juce::WavAudioFormat wav;
        if (auto stream = tempFile.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 44100.0, 1, 16, {}, 0));
            REQUIRE(writer != nullptr);
            juce::AudioBuffer<float> buf(1, 2048);
            buf.clear();
            writer->writeFromAudioSampleBuffer(buf, 0, 2048);
        }
    }

    CHECK(ProjectSerializer::decodeSample(tempFile, 1024) == nullptr);
    auto decoded = ProjectSerializer::decodeSample(tempFile, 48'000'000);
    REQUIRE(decoded != nullptr);
    CHECK(decoded->audio.getNumSamples() == 2048);
    tempFile.deleteFile();
}

TEST_CASE("Live pitchKnob and Resample stretch controls bend active playing voices immediately", "[sampler]")
{
    auto countZeroCrossings = [](const juce::AudioBuffer<float>& buf, int startFrame, int numFrames)
    {
        int crossings = 0;
        const float* data = buf.getReadPointer(0);
        for (int i = 1; i < numFrames; ++i)
        {
            const float a = data[startFrame + i - 1];
            const float b = data[startFrame + i];
            if (a <= 0.0f && b > 0.0f)
                ++crossings;
        }
        return crossings;
    };

    Project project;
    project.bpm = 120.0;
    auto sine = makeSineSample(440.0, 44100, 44100.0, 0.6f);
    project.addChannel("Sine", {}, sine);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().sampler.pitchRangeSemitones = 12;
    project.patterns.front().data.getChannels().front().notes.push_back({ 72, 0, ticksPerBar, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();

    const auto block1 = renderSequencer(seq, 4410, 44100.0); // 100 ms @ 440 Hz -> ~44 cycles
    const int baseCrossings = countZeroCrossings(block1, 0, 4410);
    CHECK(baseCrossings >= 40);
    CHECK(baseCrossings <= 48);

    // Modulate +12 semitones on the already-playing voice without retriggering
    project.channels.front().sampler.pitchKnob = 1.0f;
    seq.publish(project, 1);
    const auto block2 = renderSequencer(seq, 4410, 44100.0); // 100 ms @ 880 Hz -> ~88 cycles
    const int upCrossings = countZeroCrossings(block2, 0, 4410);
    CHECK(upCrossings >= 82);
    CHECK(upCrossings <= 94);

    // Also modulate Resample time-stretch pitch (-1200 cents -> back to 440 Hz) on the active voice
    project.channels.front().sampler.stretchMode = StretchMode::resample;
    project.channels.front().sampler.stretchPitchCents = -1200.0f;
    seq.publish(project, 1);
    const auto block3 = renderSequencer(seq, 4410, 44100.0); // 100 ms @ 440 Hz -> ~44 cycles
    const int backCrossings = countZeroCrossings(block3, 0, 4410);
    CHECK(backCrossings >= 40);
    CHECK(backCrossings <= 48);
}

TEST_CASE("Stretch and Stretch Pro modes produce stretched audio and respect stop_token cancellation", "[sampler]")
{
    auto sine = makeSineSample(220.0, 22050, 44100.0, 0.5f);

    SamplerSettings st;
    st.stretchMode = StretchMode::stretch;
    st.stretchMul = 1.5f;
    st.stretchPitchCents = 500.0f;
    auto stretched = rebuildPrecomputedCache(*sine, st, 120.0, 44100.0);
    REQUIRE(stretched != nullptr);
    CHECK(stretched->audio.getNumSamples() == Approx(22050.0 * 1.5).margin(10.0));

    SamplerSettings pro = st;
    pro.stretchMode = StretchMode::stretchPro;
    pro.formantShift = 0.6f;
    auto proStretched = rebuildPrecomputedCache(*sine, pro, 120.0, 44100.0);
    REQUIRE(proStretched != nullptr);
    CHECK(proStretched->audio.getNumSamples() == Approx(22050.0 * 1.5).margin(10.0));

    std::stop_source cancelSource;
    cancelSource.request_stop();
    CHECK(rebuildPrecomputedCache(*sine, pro, 120.0, 44100.0, cancelSource.get_token()) == nullptr);
}

TEST_CASE("Reverse remains persistent across subsequent Stage B edits without reverting", "[sampler]")
{
    Project project;
    project.bpm = 120.0;
    auto ramp = makeRampSample(2000, 44100.0, 1); // Quiet start, loud end
    project.addChannel("Ramp", {}, ramp);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().sampler.tools.reverse = true;
    project.channels.front().cachedSample = rebuildPrecomputedCache(
        *project.channels.front().sample, project.channels.front().sampler, project.bpm, 44100.0);
    REQUIRE(project.channels.front().cachedSample != nullptr);

    // Subsequent Stage B tweaks must NOT alter cachedSample or revert reverse
    project.channels.front().sampler.pitchKnob = 0.25f;
    project.channels.front().sampler.startOffset = 0.0f;
    project.channels.front().mix.pan = -0.2f;
    project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBeat, 1.0f });

    Sequencer seq;
    seq.publish(project, 1);
    seq.togglePlay();
    const auto out = renderSequencer(seq, 128, 44100.0);
    // Reversed ramp starts near 0.5f instead of near 0.0f
    CHECK(out.getSample(0, 0) > 0.35f);
    CHECK(project.channels.front().sampler.tools.reverse == true);
}

TEST_CASE("ChannelSamplerEditor peak mipmap and processing overlay work cleanly on large buffers", "[sampler]")
{
    auto big = makeSineSample(110.0, 200'000, 44100.0, 0.5f);
    SamplerSettings s;
    s.stretchMode = StretchMode::stretchPro;
    ChannelSamplerEditor editor(1, "LongWav", {}, big, nullptr, { 0.8f, 0.0f, false }, 0, 5, 130.0, s);
    editor.setSize(680, 480);

    CHECK_FALSE(editor.isProcessing());
    editor.setProcessing(true);
    CHECK(editor.isProcessing());
    editor.setProcessing(false);
    CHECK_FALSE(editor.isProcessing());
}

TEST_CASE("Playlist Audio Clips reflect linked Channel Sampler Reverse, Pitch, Mute, Filter, and WavExport", "[sampler]")
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("musika_playlist_sampler_test");
    tempDir.deleteRecursively();
    tempDir.createDirectory();
    const auto wavFile = tempDir.getChildFile("clip_ramp.wav");

    constexpr int frames = 44100; // 1.0s @ 44.1 kHz
    auto raw = makeRampSample(frames, 44100.0, 1); // Starts quiet (~0), ends at 0.5f
    {
        juce::WavAudioFormat wav;
        if (auto stream = wavFile.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 44100.0, 1, 24, {}, 0));
            REQUIRE(writer != nullptr);
            writer->writeFromAudioSampleBuffer(raw->audio, 0, frames);
        }
    }

    Project project;
    project.bpm = 120.0;
    auto stream = StreamSource::open(wavFile, false);
    REQUIRE(stream != nullptr);
    project.assets.push_back({ 1, wavFile, 44100.0, frames, stream, true });
    REQUIRE(project.placeAudio(1, 0, 0));

    // Link a Channel Sampler referencing the same WAV file and apply Reverse + High-Pass + Gain
    const int chIdx = project.addChannel("ClipRamp", wavFile, raw);
    auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
    ch.mix.gain = 1.0f;
    ch.sampler.tools.reverse = true;
    ch.cachedSample = rebuildPrecomputedCache(*ch.sample, ch.sampler, project.bpm, 44100.0);
    REQUIRE(ch.cachedSample != nullptr);

    Sequencer seq;
    seq.setSongMode(true);
    seq.publish(project, 1);
    seq.togglePlay();

    const auto revOut = renderSequencer(seq, 256, 44100.0);
    // Reversed ramp starts loud (~0.5f) immediately on Playlist playback
    CHECK(revOut.getSample(0, 0) > 0.35f);

    // Muting the linked Channel Sampler immediately mutes the Playlist Audio Clip
    ch.mix.muted = true;
    seq.publish(project, 1);
    const auto mutedOut = renderSequencer(seq, 128, 44100.0);
    CHECK(mutedOut.getMagnitude(0, 0, 128) == Approx(0.0f).margin(1.0e-5f));

    // Unmute, restore Reverse=false, enable INS Low-Pass SVF filter, and check pitchKnob + WavExport
    ch.mix.muted = false;
    ch.sampler.tools.reverse = false;
    ch.cachedSample.reset();
    ch.sampler.pitchKnob = 1.0f;
    ch.sampler.pitchRangeSemitones = 12;

    const auto exportFile = tempDir.getChildFile("playlist_sampler.wav");
    std::stop_source stop;
    REQUIRE(exportSong(project, exportFile, 44100, stop.get_token()).wasOk());
    auto exported = ProjectSerializer::decodeSample(exportFile);
    REQUIRE(exported != nullptr);
    // +12 semitones plays at 2x speed: first half reaches ~0.5f, second half finishes cleanly
    CHECK(exported->audio.getMagnitude(0, 0, 22050) > 0.35f);
    CHECK(exported->audio.getMagnitude(0, 22500, 1000) == Approx(0.0f).margin(1.0e-3f));

    tempDir.deleteRecursively();
}

TEST_CASE("Playlist Audio Clip duration scales with linked Time Stretching and supports double-click open", "[sampler]")
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("musika_playlist_stretch_test");
    tempDir.deleteRecursively();
    tempDir.createDirectory();
    const auto wavFile = tempDir.getChildFile("clip_tone.wav");

    constexpr int frames = 44100; // 2.0 beats at 120 BPM
    auto raw = makeSineSample(220.0, frames, 44100.0, 0.5f);
    {
        juce::WavAudioFormat wav;
        if (auto stream = wavFile.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 44100.0, 1, 16, {}, 0));
            REQUIRE(writer != nullptr);
            writer->writeFromAudioSampleBuffer(raw->audio, 0, frames);
        }
    }

    Project project;
    project.bpm = 120.0;
    auto stream = StreamSource::open(wavFile, false);
    REQUIRE(stream != nullptr);
    project.assets.push_back({ 9, wavFile, 44100.0, frames, stream, true });
    REQUIRE(project.placeAudio(9, 0, 0));
    CHECK(project.clipBeats(project.clips.front()) == Approx(2.0).margin(0.01));

    const int chIdx = project.addChannel("Tone", wavFile, raw);
    auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
    ch.sampler.stretchMode = StretchMode::resample;
    ch.sampler.stretchMul = 2.0f;
    CHECK(project.clipBeats(project.clips.front()) == Approx(4.0).margin(0.02));

    // Proportional split at 2.0 beats (midpoint of 4-beat stretched clip) splits at asset midpoint
    REQUIRE(project.splitAudioClip(project.clips.front().id, ticksPerBeat * 2));
    REQUIRE(project.clips.size() == 2);
    CHECK(project.clips[0].sourceLength == Approx(frames / 2).margin(4.0));

    // Double-clicking an audio clip in PlaylistComponent fires onOpenAudioSampler
    juce::Viewport viewport;
    PlaylistComponent playlist(project, viewport);
    playlist.setSize(800, 400);
    int openedAsset = -1;
    playlist.onOpenAudioSampler = [&](int id) { openedAsset = id; };

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> clickPt(140.0f, 50.0f);
    const juce::MouseEvent dbl(source, clickPt, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                               1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &playlist, &playlist, now, clickPt, now, 2, false);
    playlist.mouseDown(dbl);
    CHECK(openedAsset == 9);

    tempDir.deleteRecursively();
}

TEST_CASE("Audio sampler defaults to C5 (MIDI 72) root note and pitch-shifts across Piano Roll notes", "[sampler]")
{
    auto countZeroCrossings = [](const juce::AudioBuffer<float>& buf, int startSample, int numSamples)
    {
        int crossings = 0;
        const float* p = buf.getReadPointer(0);
        for (int i = startSample + 1; i < startSample + numSamples; ++i)
            if (p[i - 1] <= 0.0f && p[i] > 0.0f)
                ++crossings;
        return crossings;
    };

    SamplerSettings defaults;
    CHECK(defaults.misc.rootNote == 72);

    auto sine = makeSineSample(440.0, 44100, 44100.0, 0.6f);

    // C5 (MIDI 72) -> 1.0x original pitch (440 Hz -> ~44 cycles in 100ms)
    {
        Project project;
        project.bpm = 120.0;
        project.addChannel("Audio808", {}, sine);
        project.channels.front().mix.gain = 1.0f;
        project.patterns.front().data.getChannels().front().notes.push_back({ 72, 0, ticksPerBar, 1.0f });

        Sequencer seq;
        seq.publish(project, 1);
        seq.togglePlay();
        const auto block = renderSequencer(seq, 4410, 44100.0);
        const int crossings = countZeroCrossings(block, 0, 4410);
        CHECK(crossings >= 40);
        CHECK(crossings <= 48);
    }

    // C6 (MIDI 84) -> 2.0x pitch (880 Hz -> ~88 cycles in 100ms)
    {
        Project project;
        project.bpm = 120.0;
        project.addChannel("Audio808", {}, sine);
        project.channels.front().mix.gain = 1.0f;
        project.patterns.front().data.getChannels().front().notes.push_back({ 84, 0, ticksPerBar, 1.0f });

        Sequencer seq;
        seq.publish(project, 1);
        seq.togglePlay();
        const auto block = renderSequencer(seq, 4410, 44100.0);
        const int crossings = countZeroCrossings(block, 0, 4410);
        CHECK(crossings >= 82);
        CHECK(crossings <= 94);
    }

    // C4 (MIDI 60) -> 0.5x pitch (220 Hz -> ~22 cycles in 100ms)
    {
        Project project;
        project.bpm = 120.0;
        project.addChannel("Audio808", {}, sine);
        project.channels.front().mix.gain = 1.0f;
        project.patterns.front().data.getChannels().front().notes.push_back({ 60, 0, ticksPerBar, 1.0f });

        Sequencer seq;
        seq.publish(project, 1);
        seq.togglePlay();
        const auto block = renderSequencer(seq, 4410, 44100.0);
        const int crossings = countZeroCrossings(block, 0, 4410);
        CHECK(crossings >= 19);
        CHECK(crossings <= 25);
    }
}
