#include "WavExport.h"
#include "../engine/SamplerCache.h"
#include "../engine/Sequencer.h"
#include "../engine/StreamSource.h"
#include "../plugins/HostedProcessor.h"
#include <set>

namespace musika::storage
{
juce::Result exportSong(const engine::Project& project, const juce::File& target, int sampleRate,
                        std::stop_token cancel, std::atomic<float>* progress)
{
    using namespace engine;
    if (sampleRate != 44100 && sampleRate != 48000)
        return juce::Result::fail("Choose 44.1 or 48 kHz.");
    if (project.clips.empty())
        return juce::Result::fail("Place clips in the Playlist before exporting.");

    const auto cancelled = juce::Result::fail("Export cancelled.");
    Project offline = project;
    std::set<int> usedAssets, usedPatterns;
    double end = 0.0;
    for (const auto& clip : project.clips)
    {
        end = std::max(end, toBeats(clip.start) + project.clipBeats(clip));
        if (clip.isAudio())
            usedAssets.insert(clip.assetId);
        else
            usedPatterns.insert(clip.patternId);
    }
    for (const auto& channel : project.channels)
        if (target == channel.file)
            return juce::Result::fail("Choose an export file outside the source media.");
    for (auto& asset : offline.assets)
    {
        if (target == asset.file)
            return juce::Result::fail("Choose an export file outside the source media.");
        if (!usedAssets.contains(asset.id))
            continue;
        if (cancel.stop_requested())
            return cancelled;
        auto stream = StreamSource::open(asset.file, false);
        if (!stream || stream->sampleRate() != asset.sampleRate || stream->length() < asset.frames)
            return juce::Result::fail("Relink audio clip source " + asset.file.getFileName() + " before exporting.");
        asset.stream = std::move(stream);
    }
    std::array<bool, maxChannels> usedHexion {};
    for (const auto& pattern : project.patterns)
        if (usedPatterns.contains(pattern.id))
            for (std::size_t i = 0; i < project.channels.size(); ++i)
            {
                const auto& channel = project.channels[i];
                const auto& row = pattern.data.getChannels()[i];
                const bool used = !row.notes.empty() || std::any_of(row.steps.begin(), row.steps.end(),
                                                                    [](bool step) { return step; });
                if (used && channel.instrument.kind == ProcessorKind::vst3
                    && (!channel.instrument.runtime || !channel.instrument.runtime->isOffline()))
                    return juce::Result::fail("Load an offline instance of " + channel.name + " before exporting.");
                if (used && channel.instrument.kind == ProcessorKind::none && (!channel.sample || !channel.file.existsAsFile()))
                    return juce::Result::fail("Relink sampler channel " + channel.name + " before exporting.");
                usedHexion[i] |= used && channel.instrument.kind == ProcessorKind::hexion;
            }
    for (std::size_t i = 0; i < offline.channels.size(); ++i)
    {
        auto& channel = offline.channels[i];
        if (channel.instrument.kind == ProcessorKind::none && channel.sample)
            channel.cachedSample = rebuildPrecomputedCache(*channel.sample, channel.sampler,
                                                           offline.bpm, static_cast<double>(sampleRate));
        if (channel.instrument.kind != ProcessorKind::hexion)
            continue;
        channel.instrument.runtime.reset();
        if (!usedHexion[i])
            continue;
        if (cancel.stop_requested())
            return cancelled;
        juce::String error;
        auto& slot = channel.instrument;
        slot.runtime = plugins::HostedProcessor::create(slot, nullptr, sampleRate, true, error);
        if (!slot.runtime)
            return juce::Result::fail("Could not prepare " + channel.name + ". " + error);
    }

    end = 0.0;
    for (const auto& clip : offline.clips)
        end = std::max(end, toBeats(clip.start) + offline.clipBeats(clip));

    for (auto& bus : offline.buses)
        for (auto& slot : bus.effects)
        {
            if (bus.bypassEffects || slot.bypass)
            {
                slot.runtime.reset();
                continue;
            }
            if (slot.kind != ProcessorKind::vst3)
            {
                juce::String error;
                slot.runtime = plugins::HostedProcessor::create(slot, nullptr, sampleRate, true, error);
            }
            else if (!slot.runtime || !slot.runtime->isOffline())
                return juce::Result::fail("Load an offline instance of " + slot.name + " before exporting.");
        }

    const auto exactFrames = end * 60.0 / project.bpm * sampleRate;
    constexpr auto maxWavFrames = (0xffffffffu - 4096u) / 6u;
    if (!std::isfinite(exactFrames) || exactFrames <= 0.0 || exactFrames > maxWavFrames)
        return juce::Result::fail("The arrangement is too long for a 24-bit WAV.");
    const auto frames = static_cast<juce::int64>(std::ceil(exactFrames - 1.0e-7));

    juce::TemporaryFile temporary(target);
    auto output = temporary.getFile().createOutputStream();
    if (output == nullptr)
        return juce::Result::fail("Could not create the export file.");

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(output.get(), sampleRate, 2, 24, {}, 0));
    if (writer == nullptr)
        return juce::Result::fail("Could not write the WAV header.");
    output.release();

    Sequencer sequencer;
    sequencer.setRenderMode(true);
    sequencer.publish(offline, offline.patterns.front().id);
    sequencer.setSongMode(true);
    sequencer.togglePlay();
    juce::AudioBuffer<float> audio(2, 1024);
    for (juce::int64 offset = 0; offset < frames;)
    {
        if (cancel.stop_requested())
            return cancelled;
        const auto count = static_cast<int>(std::min<juce::int64>(audio.getNumSamples(), frames - offset));
        sequencer.render(audio.getArrayOfWritePointers(), audio.getNumChannels(), count, sampleRate);
        if (sequencer.underrunCount() != 0)
            return juce::Result::fail("Could not read an audio clip during export.");
        if (!writer->writeFromAudioSampleBuffer(audio, 0, count))
            return juce::Result::fail("Could not write the exported audio.");
        offset += count;
        if (progress != nullptr)
            progress->store(static_cast<float>(static_cast<double>(offset) / static_cast<double>(frames)));
    }
    if (!writer->flush())
        return juce::Result::fail("Could not finish writing the WAV.");
    writer.reset();

    if (cancel.stop_requested())
        return cancelled;
    if (!temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not replace " + target.getFileName() + ".");
    return juce::Result::ok();
}
}
