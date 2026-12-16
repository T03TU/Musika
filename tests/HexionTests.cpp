// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "hexion/Engine.h"
#include "engine/ProjectHistory.h"
#include "engine/Sequencer.h"
#include "plugins/HostedProcessor.h"
#include "storage/ProjectSerializer.h"
#include "storage/WavExport.h"
#include "ui/HexionEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <numbers>

namespace
{
using namespace musika;
using namespace hexion;
using Catch::Approx;
constexpr int rate = 48000;

Patch sine()
{
    Patch patch;
    patch.global[main::draft] = patch.global[main::render] = 0;
    patch.global[main::level] = 0;
    for (auto& osc : patch.osc)
    {
        osc.articulation[target::volume].curves[art::env] = {};
        osc.values[op::declick] = 0;
    }
    return patch;
}

juce::AudioBuffer<float> run(Engine& engine, const Patch& patch, int length, std::initializer_list<NoteEvent> notes = {},
                             bool offline = false, bool panic = false)
{
    juce::AudioBuffer<float> audio(2, length);
    audio.clear();
    engine.render(audio.getWritePointer(0), audio.getWritePointer(1), length, 120,
                  patch, offline, { notes.begin(), notes.size() }, panic);
    return audio;
}

void addHexion(engine::Project& project, std::shared_ptr<const Patch> patch, bool live = false)
{
    auto& channel = project.channels[static_cast<std::size_t>(project.addChannel("Hexion", {}, nullptr))];
    channel.instrument.kind = engine::ProcessorKind::hexion;
    channel.instrument.name = "Hexion";
    channel.instrument.hexionPatch = std::move(patch);
    if (live)
    {
        juce::String error;
        channel.instrument.runtime = plugins::HostedProcessor::create(channel.instrument, nullptr, rate, false, error);
        REQUIRE(channel.instrument.runtime);
    }
}

double powerAt(const juce::AudioBuffer<float>& audio, int frequency)
{
    auto sinePart = 0.0, cosinePart = 0.0;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const auto angle = 2 * std::numbers::pi * frequency * i / rate;
        sinePart += audio.getSample(0, i) * std::sin(angle);
        cosinePart += audio.getSample(0, i) * std::cos(angle);
    }
    return std::hypot(sinePart, cosinePart) * 2 / audio.getNumSamples();
}
}

TEST_CASE("Hexion displays Unicode control names and suffixes through JUCE")
{
    juce::ScopedJuceInitialiser_GUI gui;
    musika::ui::HexionEditor editor(compile(factoryPatch(0)), rate);
    juce::StringArray labels;
    juce::String ratioSuffix;
    const auto visit = [&](auto&& self, const juce::Component& root) -> void
    {
        if (const auto* label = dynamic_cast<const juce::Label*>(&root))
            labels.add(label->getText());
        if (const auto* slider = dynamic_cast<const juce::Slider*>(&root); slider && slider->getTitle() == "Ratio")
            ratioSuffix = slider->getTextValueSuffix();
        for (const auto* child : root.getChildren())
            self(self, *child);
    };
    visit(visit, editor);
    CHECK(labels.contains(juce::String(L"SH \u00b7 Shape")));
    CHECK(labels.contains(juce::String(L"NS \u00b7 Noise")));
    CHECK(ratioSuffix == L"\u00d7");
}

TEST_CASE("Hexion FM feedback reads the previous slice and RM reads current pre-RM operators")
{
    auto patch = sine();
    patch.osc[0].values[op::phase] = .125f;
    patch.osc[1].values[op::phase] = .25f;
    patch.osc[1].values[op::ratio] = 2;
    patch.fm[0][0] = .35f;
    patch.rm[0][1] = .75f;
    patch.rm[1][0] = .5f;
    const auto ready = compile(patch);
    Engine engine;
    engine.prepare(rate);
    const auto actual = run(engine, *ready, 28, {{ 1, 69, 9, 1, -1 }});
    CHECK(actual.getMagnitude(1, 0, 28) == 0);
    CHECK(actual.getMagnitude(0, 0, 9) == 0);
    float previous = 0;
    for (int i = 0; i < 19; ++i)
    {
        const auto time = static_cast<float>(i) / rate;
        const auto carrier = ready->tables[0]->sample(.125f + 440 * time + .35f * previous, 256, false);
        const auto modulator = ready->tables[1]->sample(.25f + 880 * time, 256, false);
        previous = carrier * (1 + .75f * (modulator - 1));
        CHECK(actual.getSample(0, i + 9) == Approx(previous).margin(.00015));
    }
    CHECK(run(engine, *ready, 64, {}, false, true).getMagnitude(0, 0, 64) == 0);
}

TEST_CASE("Hexion additive phase is preserved and high partials are band limited")
{
    auto patch = sine();
    auto& op = patch.osc.front();
    op.values[op::mode] = 1;
    op.amplitudes.fill(0);
    op.amplitudes[31] = .9f;
    op.phases[31] = .25f;
    auto ready = compile(patch);
    const auto& wave = *ready->tables[0];
    CHECK(wave.sample(0, 256, false) == Approx(.9).margin(.035));
    CHECK(wave.sample(1.f / 64, 256, false) == Approx(-.9).margin(.035));
    CHECK(std::abs(wave.sample(0, 24, true)) < .0001f);
    CHECK(wave.sample(0, 128, true) > .85f);
    auto noWindow = patch;
    noWindow.global[main::gibbs] = 0;
    CHECK(compile(noWindow, ready.get())->tables[0]->sample(0, 256, false) > wave.sample(0, 256, false));
}

TEST_CASE("Hexion oversampling reduces aliased FM energy and factory sounds render at every quality")
{
    auto patch = sine();
    patch.global[main::render] = 4;
    patch.osc[0].values[op::offset] = 3360;
    patch.osc[1].values[op::offset] = 5860;
    patch.fm[0][1] = .7f;
    const auto ready = compile(patch);
    Engine engine;
    engine.prepare(rate);
    const auto draft = run(engine, *ready, rate / 20, {{ 1, 69, 0, 1, 0 }}, false, true);
    const auto render = run(engine, *ready, rate / 20, {{ 1, 69, 0, 1, 0 }}, true, true);
    // The sideband at 29 kHz folds to 19 kHz at 48 kHz.
    CHECK(powerAt(draft, 19000) > .025);
    CHECK(powerAt(render, 19000) < .3 * powerAt(draft, 19000));
    for (int i = 0; i < static_cast<int>(presetNames.size()); ++i)
        for (int quality = 0; quality < static_cast<int>(factors.size()); ++quality)
        {
            auto factory = factoryPatch(i);
            factory.global[main::draft] = static_cast<float>(quality);
            const auto sound = run(engine, *compile(std::move(factory)), 768, {{ 2, 57, 0, .8f, 0 }}, false, true);
            CHECK(sound.getMagnitude(0, 0, 768) > .001f);
            for (int sample = 0; sample < sound.getNumSamples(); ++sample)
                REQUIRE(std::isfinite(sound.getSample(0, sample)));
        }
}

TEST_CASE("Hexion envelope markers loop while held and progress through release")
{
    Curve curve { {{ 0, 0 }, { 1, 1 }, { 2, 0, 0, 1 }, { 3, .4f, 0, -1 }, { 4, 0 }},
                  1, false, 3, 1, 2 };
    CHECK(envelopeTime(curve, 6.5f, 0, false) == Approx(1.5));
    CHECK(curveValue(curve.points, envelopeTime(curve, 6.5f, 0, false)) == Approx(.5));
    CHECK(envelopeTime(curve, 7, .5f, true) == Approx(3.5));
    CHECK(arpStep(curve, 2.5f) == 1);
    CHECK(arpStep(curve, 3.5f) == 0);
    curve.sustain = -1;
    CHECK(envelopeTime(curve, 7, .5f, true) == Approx(2));
    CHECK(splineValue(std::array { Point { 0, -1 }, Point { 1, 1 } }, .75f) == Approx(.5));
}

TEST_CASE("Hexion preserves four notes at seven-voice unison and updates held notes when a modulator is removed")
{
    auto model = factoryPatch(2);
    model.chorus[chorus::wet] = model.room[room::wet] = 0;
    const auto patch = compile(model);
    constexpr int frames = 8192;
    const std::array notes { NoteEvent { 1, 48, 0, .6f, -.4f }, NoteEvent { 2, 55, 0, .6f, -.2f },
                             NoteEvent { 3, 60, 0, .6f, .2f }, NoteEvent { 4, 64, 0, .6f, .4f } };
    Engine poly;
    poly.prepare(rate);
    juce::AudioBuffer<float> chord(2, frames), sum(2, frames);
    chord.clear();
    sum.clear();
    poly.render(chord.getWritePointer(0), chord.getWritePointer(1), frames, 120, *patch, false, notes, false);
    for (const auto& note : notes)
    {
        Engine solo;
        solo.prepare(rate);
        const auto audio = run(solo, *patch, frames, { note });
        for (int channel = 0; channel < 2; ++channel)
            sum.addFrom(channel, 0, audio, channel, 0, frames);
    }
    CHECK(chord.getRMSLevel(0, frames / 2, frames / 2) > .01f);
    float error = 0;
    for (int channel = 0; channel < 2; ++channel)
        for (int sample = 0; sample < frames; ++sample)
            error = std::max(error, std::abs(chord.getSample(channel, sample) - sum.getSample(channel, sample)));
    CHECK(error < .0001f);

    model = sine();
    auto& mapping = model.osc[0].articulation[target::volume].curves[art::velocity];
    mapping.points = {{ 0, -1 }};
    mapping.depth = 1;
    const auto silent = compile(model);
    Engine edited;
    edited.prepare(rate);
    CHECK(run(edited, *silent, 256, {{ 5, 69, 0, 1, 0 }}).getMagnitude(0, 0, 256) == 0);
    mapping.depth = 0;
    CHECK(run(edited, *compile(model, silent.get()), 256).getMagnitude(0, 0, 256) > .9f);
}

TEST_CASE("Hexion mono legato returns to the last held pitch and the string tracks its note")
{
    auto patch = sine();
    patch.global[main::mono] = 1;
    const auto ready = compile(patch);
    Engine engine;
    engine.prepare(rate);
    const auto a = run(engine, *ready, 4800, {{ 1, 69, 0, 1, 0 }});
    const auto b = run(engine, *ready, 4800, {{ 2, 81, 0, 1, 0 }});
    const auto again = run(engine, *ready, 4800, {{ 2, 81, 0, 0, 0 }});
    CHECK(powerAt(a, 440) > .8);
    CHECK(powerAt(b, 880) > .8);
    CHECK(powerAt(again, 440) > .8);

    patch = sine();
    patch.osc[0].values[op::mode] = 2;
    patch.osc[0].values[op::damp] = .5f;
    const auto pluck = compile(patch);
    const auto sound = run(engine, *pluck, 9600, {{ 3, 69, 0, 1, 0 }}, false, true);
    auto error = [&](int lag)
    {
        float sum = 0;
        for (int i = 1000; i < 2700; ++i)
        {
            const auto delta = sound.getSample(0, i) - sound.getSample(0, i - lag);
            sum += delta * delta;
        }
        return sum;
    };
    CHECK(error(109) < .15f * error(90));
    CHECK(sound.getRMSLevel(0, 8000, 1000) < sound.getRMSLevel(0, 300, 1000));
}

TEST_CASE("Hexion exposes all filter responses and routes the FX return independently of direct output")
{
    auto patch = sine();
    auto& fc = patch.filter.front();
    for (int i = 0; i < 13; ++i)
        for (int slope = 0; slope < 5; ++slope)
        {
            fc.values[filt::type] = static_cast<float>(i);
            fc.values[filt::slope] = static_cast<float>(slope);
            CHECK(std::isfinite(filterMagnitude(fc, 3000, rate)));
        }
    fc.values[filt::type] = 3;
    CHECK(filterMagnitude(fc, 120, rate) > .8f);
    CHECK(filterMagnitude(fc, 16000, rate) < .04f);
    patch.route[0] = { 0, 1, 0 };
    patch.delay[0][delay::time] = 40;
    patch.delay[0][delay::wet] = 1;
    patch.delay[0][delay::mode] = 2;
    const auto ready = compile(patch);
    Engine engine;
    engine.prepare(rate);
    const auto audio = run(engine, *ready, 5100, {{ 1, 69, 0, 1, 0 }});
    CHECK(audio.getMagnitude(0, 0, 1919) == 0);
    CHECK(audio.getMagnitude(0, 1930, 1000) > .8f);
    CHECK(audio.getMagnitude(1, 1930, 1000) == 0);
    CHECK(audio.getMagnitude(1, 3900, 1000) > .1f);
}

TEST_CASE("Hexion project patches round-trip, undo independently, and reject invalid payloads")
{
    engine::Project project;
    addHexion(project, compile(factoryPatch(0)));
    addHexion(project, compile(factoryPatch(4)));
    engine::ProjectHistory history;
    history.reset(project);
    auto adjusted = *project.channels[0].instrument.hexionPatch;
    adjusted.fm[0][4] = -.84f;
    adjusted.osc[3].phases[255] = -.37f;
    adjusted.delay[1][delay::feedback] = .94f;
    adjusted.osc[0].articulation[target::pitch].curves[art::env] =
        { {{ 0, 0 }, { .5f, -.2f, .57f, 1 }, { 1.5f, .6f }}, .8f, true, 2, 0, 1 };
    project.channels[0].instrument.hexionPatch = compile(adjusted, project.channels[0].instrument.hexionPatch.get());
    REQUIRE(history.commit(project));
    REQUIRE(history.restore(project, false));
    CHECK(project.channels[0].instrument.hexionPatch->fm[0][4] == 0);
    REQUIRE(history.restore(project, true));
    CHECK(project.channels[0].instrument.hexionPatch->fm[0][4] == -.84f);
    CHECK(project.channels[1].instrument.hexionPatch->preset == 4);
    const juce::TemporaryFile file(".musika");
    REQUIRE(storage::ProjectSerializer::saveProject(file.getFile(), project).wasOk());
    engine::Project loaded;
    REQUIRE(storage::ProjectSerializer::loadProject(file.getFile(), loaded).wasOk());
    CHECK(loaded == project);
    auto json = juce::JSON::parse(file.getFile().loadFileAsString());
    REQUIRE(static_cast<int>(json.getProperty("schemaVersion", {})) == 8);
    const auto channels = json.getProperty("channels", {});
    REQUIRE(channels.isArray());
    REQUIRE(channels.size() == 2);
    const auto instrument = (*channels.getArray())[0].getProperty("instrument", {});
    auto* payload = instrument.getProperty("hexionPatch", {}).getDynamicObject();
    REQUIRE(payload != nullptr);
    payload->setProperty("version", 99);
    REQUIRE(file.getFile().replaceWithText(juce::JSON::toString(json)));
    CHECK(storage::ProjectSerializer::loadProject(file.getFile(), loaded).failed());
    CHECK(loaded == project);
}

TEST_CASE("Hexion keeps live notes and scheduled notes with the same pitch independent across a device-rate change")
{
    juce::ScopedJuceInitialiser_GUI juce;
    engine::Project project;
    auto patch = sine();
    patch.global[main::level] = -12;
    addHexion(project, compile(patch), true);
    project.addChannel("Other", {}, nullptr);
    project.patterns[0].data.addNote(0, { 69, 0, engine::ticksPerBeat, .8f, -1 });
    engine::Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    engine::LiveMidi live;
    const auto channelId = project.channels[0].id;
    live.setTarget(channelId);
    live.submit({ engine::LiveMidiEvent::Kind::note, engine::LiveMidiEvent::keyboard, 1, 69, 69, 100 });
    const auto play = [&](int frames, int renderRate)
    {
        juce::AudioBuffer<float> audio(2, frames);
        sequencer.render(audio.getArrayOfWritePointers(), 2, frames, renderRate, &live);
        return audio;
    };
    const auto both = play(512, rate);
    CHECK(both.getMagnitude(0, 0, 512) > both.getMagnitude(1, 0, 512));
    live.setTarget(project.channels[1].id);
    live.submit({ engine::LiveMidiEvent::Kind::note, engine::LiveMidiEvent::keyboard, 1, 69, 69, 0 });
    play(8704, rate);
    project.channels[0].instrument.runtime->prepare(44100);
    const auto scheduled = play(1024, 44100);
    CHECK(scheduled.getMagnitude(0, 0, 1024) > .1f);
    CHECK(scheduled.getMagnitude(1, 0, 1024) == 0);
    sequencer.stop();
    CHECK(play(256, 44100).getMagnitude(0, 0, 256) == 0);
    live.preview(channelId, 69, 95);
    CHECK(play(1024, 44100).getMagnitude(1, 0, 1024) > .1f);
}

TEST_CASE("Hexion WAV export uses Render quality and keeps the Playlist length")
{
    engine::Project project;
    project.bpm = 120;
    auto patch = sine();
    patch.osc[0].values[op::phase] = .25f;
    patch.global[main::render] = 3;
    patch.global[main::level] = -9;
    addHexion(project, compile(patch), true);
    project.patterns.front().data.addNote(0, { 69, 0, engine::ticksPerBeat, .8f, 0 });
    project.clips.push_back({ 1, 0, 0, 1 });
    const auto draftRuntime = project.channels[0].instrument.runtime;
    for (const int sampleRate : { 44100, 48000 })
    {
        const juce::TemporaryFile file(".wav");
        REQUIRE(storage::exportSong(project, file.getFile(), sampleRate).wasOk());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.getFile().createInputStream().release(), true));
        REQUIRE(reader);
        CHECK(reader->lengthInSamples == sampleRate * 2);
        CHECK(reader->numChannels == 2);
        CHECK(reader->bitsPerSample == 24);
        juce::AudioBuffer<float> audio(2, 512);
        REQUIRE(reader->read(&audio, 0, 512, 0, true, true));
        CHECK(std::abs(audio.getSample(0, 0)) < .02f);
        CHECK(audio.getMagnitude(0, 32, 480) > .15f);
        CHECK(project.channels[0].instrument.runtime == draftRuntime);
    }
}

TEST_CASE("Hexion handles heavy polyphony and rapid chord bursts across all factory presets")
{
    Engine engine;
    engine.prepare(rate);
    for (int preset = 0; preset < static_cast<int>(presetNames.size()); ++preset)
    {
        const auto patch = compile(factoryPatch(preset));
        std::vector<NoteEvent> events;
        for (int n = 0; n < 16; ++n)
            events.push_back({ static_cast<std::uint32_t>(n + 1), 40 + n * 2, (n % 4) * 32, .75f, 0.f });
        for (int n = 0; n < 12; ++n)
            events.push_back({ static_cast<std::uint32_t>(100 + n), 48 + n, 512 + n * 48, .8f, 0.f });

        juce::AudioBuffer<float> audio(2, 8192);
        audio.clear();
        engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 8192, 120,
                      *patch, false, events, true);

        CHECK(audio.getRMSLevel(0, 0, 8192) > .005f);
        for (int ch = 0; ch < 2; ++ch)
            for (int s = 0; s < 8192; ++s)
                REQUIRE(std::isfinite(audio.getSample(ch, s)));
    }
}

TEST_CASE("Hexion auto-culls silent releasing voices and ignores inactive operator release times")
{
    auto patch = sine();
    patch.osc[0].values[op::declick] = 0;
    patch.osc[0].articulation[target::volume].curves[art::env] =
        { {{ 0.f, 0.f }, { .01f, 0.f }, { .03f, -1.f }}, 1.f, false, 1 };
    // Inactive operators 1..5 have long release times (1.5 s) that must not keep voices alive.
    for (int i = 1; i < operators; ++i)
        patch.osc[i].articulation[target::volume].curves[art::env] =
            { {{ 0.f, 0.f }, { .01f, 0.f }, { 1.5f, -1.f }}, 1.f, false, 1 };

    const auto ready = compile(patch);
    Engine engine;
    engine.prepare(rate);
    run(engine, *ready, 1024, {{ 1, 69, 0, 1.f, 0.f }});
    REQUIRE(engine.sounding());
    run(engine, *ready, 2400, {{ 1, 69, 0, 0.f, 0.f }});
    CHECK_FALSE(engine.sounding());
}

TEST_CASE("Hexion modulated filters and pre-baked waveshaper stay finite and track spline accuracy")
{
    auto patch = sine();
    patch.osc[0].values[op::shape] = .5f;
    patch.filterInput[0][0] = 1.f;
    patch.route[0] = {};
    patch.route[operators] = { 0.f, 0.f, 1.f };

    auto& filt = patch.filter[0];
    filt.transfer = {{ 0.f, -1.f }, { .25f, -.3f, .4f }, { .6f, .5f, -.2f }, { 1.f, 1.f }};
    filt.values[filt::drive] = .65f;
    filt.values[filt::cut] = 1200.f;
    filt.values[filt::res] = .65f;
    filt.articulation[filterTarget::cut].curves[art::env] =
        { {{ 0.f, .8f }, { .08f, -.6f, .3f }}, 1.f, false, -1 };
    filt.articulation[filterTarget::res].curves[art::lfo].depth = .25f;
    filt.articulation[filterTarget::res].lfo[lfo::speed] = 6.f;

    const auto ready = compile(patch);
    REQUIRE(ready->transferLut[0] != nullptr);
    for (int i = 0; i <= 100; ++i)
    {
        const float u = static_cast<float>(i) / 100.f;
        CHECK(sampleTransfer(ready->transferLut[0]->data(), u) == Approx(splineValue(filt.transfer, u)).margin(.002));
    }

    Engine engine;
    engine.prepare(rate);
    for (int type : { 0, 1, 2, 3, 11, 12 })
    {
        auto p = patch;
        p.filter[0].values[filt::type] = static_cast<float>(type);
        const auto compiled = compile(p, ready.get());
        const auto audio = run(engine, *compiled, 4096, {{ 1, 57, 0, .9f, 0.f }}, false, true);
        CHECK(audio.getRMSLevel(0, 0, 4096) > .01f);
        for (int s = 0; s < 4096; ++s)
            REQUIRE(std::isfinite(audio.getSample(0, s)));
    }
}

TEST_CASE("Hexion FX wet automation does not reset active voices")
{
    auto model = sine();
    model.route[0] = { 0.f, .4f, 1.f };
    auto ready = compile(model);
    Engine engine;
    engine.prepare(rate);

    juce::AudioBuffer<float> audio(2, 2048);
    audio.clear();
    engine.render(audio.getWritePointer(0), audio.getWritePointer(1), 512, 120, *ready, false,
                  std::array<NoteEvent, 1> {{ 1, 69, 0, 1.f, 0.f }}, false);

    for (int block = 1; block < 4; ++block)
    {
        auto automated = *ready;
        automated.chorus[chorus::wet] = .05f * static_cast<float>(block);
        automated.room[room::wet] = .04f * static_cast<float>(block);
        automated.revision = ready->revision + static_cast<std::uint64_t>(block);
        engine.render(audio.getWritePointer(0) + block * 512, audio.getWritePointer(1) + block * 512,
                      512, 120, automated, false, {}, false);
    }

    // Check continuity across block boundaries (440 Hz step <= ~0.06/sample, no zero reset)
    for (int boundary : { 512, 1024, 1536 })
    {
        const float delta = std::abs(audio.getSample(0, boundary) - audio.getSample(0, boundary - 1));
        CHECK(delta < .15f);
        CHECK(std::abs(audio.getSample(0, boundary)) > .0f);
    }
}
