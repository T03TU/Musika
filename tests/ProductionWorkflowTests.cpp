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

