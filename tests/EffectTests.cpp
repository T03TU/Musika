// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "plugins/HostedProcessor.h"
#include "engine/Sequencer.h"
#include "storage/ProjectSerializer.h"
#include <numbers>

using namespace musika::engine;
using musika::plugins::HostedProcessor;
using Catch::Approx;

namespace
{
constexpr int rate = 48000;

ProcessorSlot effect(ProcessorKind kind)
{
    ProcessorSlot slot;
    slot.kind = kind;
    slot.name = "Test effect";
    slot.parameters = defaultEffectParameters(kind);
    juce::String error;
    slot.runtime = HostedProcessor::create(slot, nullptr, rate, true, error);
    REQUIRE(slot.runtime != nullptr);
    return slot;
}

TEST_CASE("Track EQ shelves surround the bell and come after insert compression")
{
    auto settings = defaultEffectParameters(ProcessorKind::equalizer);
    settings[1] = settings[7] = 6.0f;
    const auto low = trackEqualizerBand(settings, 0, rate);
    const auto high = trackEqualizerBand(settings, 2, rate);
    CHECK(low.magnitude(5.0, rate) == Approx(std::pow(10.0, 6.0 / 20.0)).margin(0.01));
    CHECK(low.magnitude(10000.0, rate) == Approx(1.0).margin(0.01));
    CHECK(high.magnitude(5.0, rate) == Approx(1.0).margin(0.01));
    CHECK(high.magnitude(22000.0, rate) == Approx(std::pow(10.0, 6.0 / 20.0)).margin(0.01));
    settings[4] = -3.0f;
    CHECK(trackEqualizerBand(settings, 1, rate).magnitude(1000.0, rate) == Approx(std::pow(10.0, -3.0 / 20.0)));

    Project project;
    auto signal = std::make_shared<Sample>();
    signal->sampleRate = rate;
    signal->audio.setSize(1, 8192);
    std::fill_n(signal->audio.getWritePointer(0), 8192, 0.25f);
    project.addChannel("DC test signal", {}, signal);
    project.channels.front().mix.gain = 1.0f;
    project.channels.front().destination = 1;
    project.patterns.front().data.getChannels().front().steps[0] = true;
    auto& bus = project.buses[1];
    const auto play = [&]
    {
        bus.effects = { effect(ProcessorKind::compressor) };
        Sequencer sequencer;
        sequencer.publish(project, 1);
        sequencer.togglePlay();
        juce::AudioBuffer<float> audio(2, 8192);
        sequencer.render(audio.getArrayOfWritePointers(), 2, 8192, rate);
        return audio.getSample(0, 8191);
    };
    const auto original = play();
    bus.trackEQ = defaultEffectParameters(ProcessorKind::equalizer);
    CHECK(play() == original);
    (*bus.trackEQ)[1] = 6.0f;
    CHECK(play() == Approx(original * std::pow(10.0, 6.0 / 20.0)).margin(0.0005));
}

void render(ProcessorSlot& slot, juce::AudioBuffer<float>& audio, double bpm = 120.0)
{
    for (int offset = 0; offset < audio.getNumSamples(); offset += HostedProcessor::blockSize)
    {
        const int frames = std::min(HostedProcessor::blockSize, audio.getNumSamples() - offset);
        slot.runtime->process(audio.getWritePointer(0, offset), audio.getWritePointer(1, offset),
                              frames, rate, bpm, 0.0, true, slot);
    }
}

juce::AudioBuffer<float> impulse(ProcessorSlot& slot, int length, double bpm = 120.0)
{
    juce::AudioBuffer<float> audio(2, length);
    audio.clear();
    audio.setSample(0, 0, 1.0f);
    audio.setSample(1, 0, 1.0f);
    render(slot, audio, bpm);
    return audio;
}
}

TEST_CASE("EQ and low-pass displays use the same response as the rendered audio")
{
    const auto tone = [](ProcessorSlot& slot)
    {
        juce::AudioBuffer<float> audio(2, rate / 2);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto value = 0.1f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1000.0 * i / rate));
            audio.setSample(0, i, value);
            audio.setSample(1, i, value);
        }
        render(slot, audio);
        return audio.getRMSLevel(0, rate / 4, rate / 4) / (0.1 / std::sqrt(2.0));
    };

    auto equalizer = effect(ProcessorKind::equalizer);
    (*equalizer.parameters)[eq::frequency(1) + 1] = 12.0f;
    const auto eqResponse = equalizerBand(*equalizer.parameters, 1, rate).magnitude(1000.0, rate);
    CHECK(tone(equalizer) == Approx(eqResponse).epsilon(0.002));

    auto filter = effect(ProcessorKind::filter);
    (*filter.parameters)[lowpass::cutoff] = 560.0f;
    (*filter.parameters)[lowpass::slope] = 2.0f;
    const auto response = lowpassSection(*filter.parameters, rate).magnitude(1000.0, rate);
    CHECK(tone(filter) == Approx(response * response).epsilon(0.003));
}

TEST_CASE("Compressor transfer, makeup and gain reduction respond to effect controls")
{
    auto slot = effect(ProcessorKind::compressor);
    auto& p = *slot.parameters;
    p[compressor::threshold] = -24.0f;
    p[compressor::ratio] = 4.0f;
    p[compressor::attack] = 1.0f;
    p[compressor::knee] = 0.0f;
    p[compressor::makeup] = 6.0f;
    juce::AudioBuffer<float> audio(2, 4096);
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        std::fill_n(audio.getWritePointer(channel), audio.getNumSamples(), 0.5f);
    render(slot, audio);

    const auto reduction = 0.75f * (24.0f + 20.0f * std::log10(0.5f));
    const auto expected = 0.5f * std::pow(10.0f, (6.0f - reduction) / 20.0f);
    CHECK(slot.runtime->gainReduction() == Approx(reduction).epsilon(0.001));
    CHECK(audio.getSample(0, audio.getNumSamples() - 1) == Approx(expected).epsilon(0.001));
}

TEST_CASE("Tempo-synced delay places independent stereo taps and feeds them back")
{
    auto slot = effect(ProcessorKind::delay);
    auto& p = *slot.parameters;
    p[delay::sync] = 1.0f;
    p[delay::division] = 2.0f;
    p[delay::spread] = 50.0f;
    p[delay::feedback] = 50.0f;
    p[delay::tone] = 20000.0f;
    const auto audio = impulse(slot, 28000);

    CHECK(audio.getMagnitude(0, 0, 12000) == 0.0f);
    CHECK(audio.getSample(0, 12000) > 0.8f);
    CHECK(audio.getMagnitude(1, 0, 13200) == Approx(0.0f).margin(1.0e-6));
    CHECK(audio.getSample(1, 13200) > 0.8f);
    CHECK(audio.getSample(0, 24000) == Approx(0.5f * std::pow(audio.getSample(0, 12000), 2)).epsilon(0.001));
}

TEST_CASE("Reverb pre-delay offsets its first reflection and decay changes its tail")
{
    auto slot = effect(ProcessorKind::reverb);
    (*slot.parameters)[reverb::preDelay] = 60.0f;
    (*slot.parameters)[reverb::decay] = 0.3f;
    const auto shortTail = impulse(slot, rate);
    CHECK(shortTail.getMagnitude(0, 0, 2880) == 0.0f);
    CHECK(shortTail.getMagnitude(0, 2880, 4000) > 0.01f);

    auto longRoom = effect(ProcessorKind::reverb);
    (*longRoom.parameters)[reverb::preDelay] = 60.0f;
    (*longRoom.parameters)[reverb::decay] = 3.0f;
    const auto longTail = impulse(longRoom, rate);
    CHECK(longTail.getRMSLevel(0, rate / 2, rate / 4) > 10.0f * shortTail.getRMSLevel(0, rate / 2, rate / 4));
}

TEST_CASE("Updating an insert while playing changes only the signal routed through it")
{
    Project project;
    const auto addTone = [&](float pan, int bus)
    {
        const auto index = project.addChannel("Tone", {}, makeTone());
        auto& channel = project.channels[static_cast<std::size_t>(index)];
        channel.instrument.kind = ProcessorKind::tone;
        channel.mix = { 0.6f, pan, false };
        channel.destination = bus;
        project.patterns.front().data.addNote(index, { 60, 0, ticksPerBar, 0.8f });
    };
    addTone(-1.0f, 1);
    addTone(1.0f, 0);
    project.buses[1].effects.push_back(effect(ProcessorKind::equalizer));
    auto& p = *project.buses[1].effects.front().parameters;
    const auto mid = eq::frequency(1);
    p[mid] = 262.0f;
    p[mid + 2] = 0.4f;

    Sequencer sequencer;
    sequencer.publish(project, 1);
    sequencer.togglePlay();
    juce::AudioBuffer<float> before(2, 8192), after(2, 8192);
    sequencer.render(before.getArrayOfWritePointers(), 2, 8192, rate);
    p[mid + 1] = -15.0f;
    sequencer.publish(project, 1);
    sequencer.render(after.getArrayOfWritePointers(), 2, 8192, rate);

    CHECK(before.getRMSLevel(0, 4096, 4096) == Approx(before.getRMSLevel(1, 4096, 4096)).epsilon(0.001));
    CHECK(after.getRMSLevel(0, 4096, 4096) < 0.45f * after.getRMSLevel(1, 4096, 4096));
    CHECK(before.getRMSLevel(1, 4096, 4096) == Approx(after.getRMSLevel(1, 4096, 4096)).epsilon(0.02));
}

TEST_CASE("Mixer effect parameters round-trip while original insert state remains intact")
{
    using musika::storage::ProjectSerializer;
    const juce::TemporaryFile target(".musika");
    Project original;
    auto& filters = original.buses[0].effects;
    auto& legacy = filters.emplace_back();
    legacy.kind = ProcessorKind::filter;
    legacy.name = "Original filter";
    legacy.amount = 0.29f;

    const auto add = [&](ProcessorKind kind, std::size_t index, float value)
    {
        auto& slot = filters.emplace_back();
        slot.kind = kind;
        slot.name = "Configured effect";
        slot.mix = 0.47f;
        slot.parameters = defaultEffectParameters(kind);
        (*slot.parameters)[index] = value;
    };
    add(ProcessorKind::equalizer, 5, 2.45f);
    add(ProcessorKind::filter, lowpass::slope, 2.0f);
    add(ProcessorKind::compressor, compressor::ratio, 8.7f);
    add(ProcessorKind::reverb, reverb::decay, 6.25f);
    add(ProcessorKind::delay, delay::division, 3.0f);

    REQUIRE(ProjectSerializer::saveProject(target.getFile(), original).wasOk());
    Project restored;
    REQUIRE(ProjectSerializer::loadProject(target.getFile(), restored).wasOk());
    CHECK(restored.buses[0].effects == original.buses[0].effects);
    CHECK_FALSE(restored.buses[0].effects.front().parameters.has_value());
}
