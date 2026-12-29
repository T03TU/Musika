// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Pattern.h"
#include "EffectParameters.h"
#include "MidiMapping.h"
#include "SamplerSettings.h"
#include "AutomationClip.h"
#include "../hexion/Patch.h"
#include "../octaform/Patch.h"
#include "../kinetik/Patch.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace musika::plugins { class HostedProcessor; }

namespace musika::engine
{
inline constexpr int defaultBusCount = 5;
inline constexpr int maxBusCount = 126;
inline constexpr int maxLanes = 128;
inline constexpr int maxBars = 4096;
inline constexpr int maxClips = 8192;
inline constexpr int maxPatterns = 128;
inline constexpr int maxChannels = 128;
inline constexpr int maxAudioAssets = 256;
inline constexpr int maxInputChannels = 64;
inline constexpr int maxManualIdcSamples = 48000;
inline constexpr Tick timelineLimit = maxBars * ticksPerBar;
inline constexpr int maxId = 2'000'000'000;

class StreamSource;

struct Sample
{
    juce::AudioBuffer<float> audio;
    double sampleRate {};
    std::vector<int> cueMarkers;
    int embeddedLoopStart { -1 };
    int embeddedLoopEnd { -1 };
    int bitDepth { 24 };
};

struct MixSettings
{
    float gain { 1.0f };
    float pan {};
    bool muted {};
    bool operator==(const MixSettings&) const = default;
};

inline constexpr int maxEffects = 10;
inline constexpr float maxBusGain = 1.9054607f; // +5.6 dB

struct ProcessorSlot
{
    ProcessorKind kind {};
    juce::String name, description, state;
    float amount { 0.5f }, mix { 1.0f };
    bool bypass {};
    std::shared_ptr<plugins::HostedProcessor> runtime;
    std::optional<EffectParameters> parameters;
    int sidechainSource { -1 };
    std::shared_ptr<const hexion::Patch> hexionPatch;
    std::shared_ptr<const octaform::Patch> octaformPatch;
    std::shared_ptr<const kinetik::Patch> kinetikPatch;

    bool operator==(const ProcessorSlot& other) const
    {
        return kind == other.kind && name == other.name && description == other.description
            && state == other.state && amount == other.amount && mix == other.mix && bypass == other.bypass
            && parameters == other.parameters && sidechainSource == other.sidechainSource
            && (hexionPatch == other.hexionPatch || (hexionPatch && other.hexionPatch && *hexionPatch == *other.hexionPatch))
            && (octaformPatch == other.octaformPatch || (octaformPatch && other.octaformPatch && *octaformPatch == *other.octaformPatch))
            && (kinetikPatch == other.kinetikPatch || (kinetikPatch && other.kinetikPatch && *kinetikPatch == *other.kinetikPatch));
    }
};

std::shared_ptr<const Sample> makeTone();

struct SamplerChannel
{
    int id {};
    juce::File file;
    std::shared_ptr<const Sample> sample;
    juce::String name;
    MixSettings mix { 0.8f };
    int destination {};
    ProcessorSlot instrument;
    SamplerSettings sampler;
    std::shared_ptr<const Sample> cachedSample;
    std::shared_ptr<StreamSource> diskStream;
    std::optional<AutomationClipData> automation;
    std::uint32_t colourArgb { 0 };
    std::uint16_t iconId { 0 };

    bool isAutomation() const noexcept
    {
        return instrument.kind == ProcessorKind::automation && automation.has_value();
    }

    bool isAudioSampler() const noexcept
    {
        return instrument.kind == ProcessorKind::none && !isAutomation();
    }

    bool isInstrument() const noexcept
    {
        return instrument.kind != ProcessorKind::none && !isAutomation();
    }

    bool operator==(const SamplerChannel& other) const
    {
        return id == other.id && file == other.file && sample == other.sample
            && name == other.name && mix == other.mix && destination == other.destination
            && instrument == other.instrument && sampler == other.sampler
            && automation == other.automation
            && colourArgb == other.colourArgb && iconId == other.iconId;
    }
};

struct NamedPattern
{
    int id { 1 };
    Pattern data { "Pattern 1" };
    bool operator==(const NamedPattern&) const = default;
};

struct AudioAsset
{
    int id {};
    juce::File file;
    double sampleRate {};
    juce::int64 frames {};
    std::shared_ptr<StreamSource> stream;
    bool keepInRack {};
    bool operator==(const AudioAsset&) const = default;
};

struct Clip
{
    int id {};
    int lane {};
    Tick start {};
    int patternId {};
    int assetId {};
    juce::int64 sourceStart {};
    juce::int64 sourceLength {};
    juce::int64 fadeIn {};
    juce::int64 fadeOut {};
    int destination {};
    juce::int64 fadeInOffset {};
    juce::int64 fadeOutOffset {};
    int automationChannelId {};
    Tick automationStart {};
    Tick automationLength {};

    bool operator==(const Clip&) const = default;
    bool isAudio() const noexcept { return assetId != 0; }
    bool isAutomation() const noexcept { return automationChannelId != 0; }
    bool isPattern() const noexcept { return !isAudio() && !isAutomation() && patternId != 0; }
};

struct Send
{
    int destination {};
    float gain { 1.0f };
    bool sidechain {};
    bool operator==(const Send&) const = default;
};

enum class RecordingPickup : std::uint8_t
{
    ext = 0,
    mix = 1,
    fx = 2,
    eq = 3,
    lvl = 4
};

enum class MonitorMode : std::uint8_t
{
    off = 0,
    whenArmed = 1,
    on = 2
};

struct MixerInputBinding
{
    int leftChannel { -1 };
    int rightChannel { -1 };
    bool recordArmed { false };
    RecordingPickup pickup { RecordingPickup::ext };
    MonitorMode monitorMode { MonitorMode::whenArmed };
    bool alwaysMeterExt { false };
    int manualIdcSamples { 0 };

    bool hasExternalInput() const noexcept { return leftChannel >= 0; }
    bool isStereo() const noexcept { return leftChannel >= 0 && rightChannel >= 0; }
    bool isMono() const noexcept { return leftChannel >= 0 && rightChannel < 0; }
    bool operator==(const MixerInputBinding&) const = default;
};

struct Bus : MixSettings
{
    std::vector<Send> sends { { 0, 1.0f } };
    std::vector<ProcessorSlot> effects;
    bool invertPolarity {}, swapStereo {}, circularPan {}, bypassEffects {};
    float stereoWidth { 1.0f };
    std::optional<EffectParameters> trackEQ;
    MixerInputBinding inputBinding;
    juce::String name;
    bool customName { false };
    bool operator==(const Bus&) const = default;
};

template <typename Items>
int nextId(const Items& items)
{
    int id = 0;
    for (const auto& item : items)
        id = std::max(id, item.id);
    if (id < maxId)
        return id + 1;
    for (id = 1; id <= static_cast<int>(items.size()); ++id)
        if (std::none_of(items.begin(), items.end(), [id](const auto& item) { return item.id == id; }))
            return id;
    return static_cast<int>(items.size()) + 1;
}

struct Project
{
    Project() { buses.front().sends.clear(); }
    bool operator==(const Project&) const = default;

    double bpm { 130.0 };
    std::vector<SamplerChannel> channels;
    std::vector<NamedPattern> patterns { NamedPattern {} };
    std::vector<AudioAsset> assets;
    std::vector<Clip> clips;
    std::vector<Bus> buses = std::vector<Bus>(defaultBusCount);
    std::vector<MidiRoute> midiRoutes;
    std::vector<MidiLink> midiLinks;
    std::vector<InitializedControl> initializedControls;
    bool autoInitializeControls { true };
    juce::StringArray lanes { "Lane 1", "Lane 2", "Lane 3", "Lane 4", "Lane 5", "Lane 6" };
    std::vector<std::uint32_t> laneColours;

    std::uint32_t laneColour(int lane) const noexcept
    {
        if (lane >= 0 && static_cast<std::size_t>(lane) < laneColours.size())
            return laneColours[static_cast<std::size_t>(lane)];
        return 0;
    }

    void setLaneColour(int lane, std::uint32_t argb)
    {
        if (!juce::isPositiveAndBelow(lane, lanes.size()))
            return;
        const auto idx = static_cast<std::size_t>(lane);
        if (idx >= laneColours.size())
        {
            if (argb == 0)
                return;
            laneColours.resize(static_cast<std::size_t>(lanes.size()), 0);
        }
        laneColours[idx] = argb;
    }

    int addChannel(const juce::String& name, const juce::File& file, std::shared_ptr<const Sample> sample)
    {
        channels.push_back({ nextId(channels), file, std::move(sample), name, { 0.8f }, 0, {} });
        for (auto& pattern : patterns)
            pattern.data.addChannel(name);
        return static_cast<int>(channels.size()) - 1;
    }

    const SamplerChannel* findChannel(int id) const noexcept
    {
        const auto found = std::find_if(channels.begin(), channels.end(), [id](const auto& ch) { return ch.id == id; });
        return found == channels.end() ? nullptr : &*found;
    }

    SamplerChannel* findChannel(int id) noexcept
    {
        const auto found = std::find_if(channels.begin(), channels.end(), [id](const auto& ch) { return ch.id == id; });
        return found == channels.end() ? nullptr : &*found;
    }

    const SamplerChannel* findAutomationChannel(int id) const noexcept
    {
        const auto* ch = findChannel(id);
        return (ch != nullptr && ch->isAutomation()) ? ch : nullptr;
    }

    SamplerChannel* findAutomationChannel(int id) noexcept
    {
        auto* ch = findChannel(id);
        return (ch != nullptr && ch->isAutomation()) ? ch : nullptr;
    }

    int addAutomationChannel(const juce::String& name, AutomationClipData data = {})
    {
        if (channels.size() >= maxChannels)
            return -1;
        if (data.lengthTicks <= 0)
            data.lengthTicks = 4 * ticksPerBar;
        SamplerChannel channel;
        channel.id = nextId(channels);
        channel.name = name;
        channel.mix = { 0.8f };
        channel.destination = 0;
        channel.instrument.kind = ProcessorKind::automation;
        channel.instrument.name = name;
        channel.automation = std::move(data);
        channels.push_back(std::move(channel));
        for (auto& pattern : patterns)
            pattern.data.addChannel(name);
        return static_cast<int>(channels.size()) - 1;
    }

    bool placeAutomationClip(int channelId, int lane, Tick start, Tick length = 0, Tick sourceStart = 0)
    {
        const auto* ch = findAutomationChannel(channelId);
        if (ch == nullptr || !juce::isPositiveAndBelow(lane, lanes.size()) || start < 0 || sourceStart < 0
            || clips.size() >= maxClips)
            return false;
        const Tick resolvedLength = length > 0 ? length : ch->automation->lengthTicks;
        if (resolvedLength <= 0 || start > timelineLimit - resolvedLength)
            return false;
        Clip clip;
        clip.id = nextId(clips);
        clip.lane = lane;
        clip.start = start;
        clip.automationChannelId = channelId;
        clip.automationStart = sourceStart;
        clip.automationLength = resolvedLength;
        clips.push_back(clip);
        return true;
    }

    bool splitAutomationClip(int clipId, Tick at)
    {
        const auto target = std::find_if(clips.begin(), clips.end(), [clipId](const auto& clip) { return clip.id == clipId; });
        if (target == clips.end() || !target->isAutomation() || at <= target->start || target->automationLength <= 1
            || clips.size() >= maxClips)
            return false;
        const Tick leftLength = at - target->start;
        if (leftLength >= target->automationLength)
            return false;
        const Tick rightLength = target->automationLength - leftLength;
        auto right = *target;
        right.id = nextId(clips);
        right.start = at;
        right.automationStart += leftLength;
        right.automationLength = rightLength;
        target->automationLength = leftLength;
        clips.push_back(right);
        return true;
    }

    bool makeAutomationClipUnique(int clipId)
    {
        const auto clipIt = std::find_if(clips.begin(), clips.end(), [clipId](const auto& clip) { return clip.id == clipId; });
        if (clipIt == clips.end() || !clipIt->isAutomation())
            return false;
        const auto* srcChannel = findAutomationChannel(clipIt->automationChannelId);
        if (srcChannel == nullptr || channels.size() >= maxChannels)
            return false;
        const std::size_t clipIdx = static_cast<std::size_t>(clipIt - clips.begin());
        const auto srcName = srcChannel->name;
        const auto srcMix = srcChannel->mix;
        const int srcDestination = srcChannel->destination;
        auto clonedData = *srcChannel->automation;
        clonedData.targets.clear(); // Invariant #4: clear targets on unique clone
        const int newIndex = addAutomationChannel(srcName.substring(0, 75) + " copy", std::move(clonedData));
        if (newIndex < 0)
            return false;
        auto& newChannel = channels[static_cast<std::size_t>(newIndex)];
        newChannel.mix = srcMix;
        newChannel.destination = srcDestination;
        clips[clipIdx].automationChannelId = newChannel.id;
        return true;
    }

    juce::String busDisplayName(int busIndex) const
    {
        if (busIndex == 0 && !buses.empty())
            return buses[0].name.isNotEmpty() ? buses[0].name : juce::String("Master");
        if (juce::isPositiveAndBelow(busIndex, static_cast<int>(buses.size())))
            return buses[static_cast<std::size_t>(busIndex)].name.isNotEmpty()
                ? buses[static_cast<std::size_t>(busIndex)].name
                : ("Insert " + juce::String(busIndex));
        return "Master";
    }

    void syncAutoBusName(int busIndex, const juce::String& preferredName = {})
    {
        if (busIndex <= 0 || !juce::isPositiveAndBelow(busIndex, static_cast<int>(buses.size())))
            return;
        auto& bus = buses[static_cast<std::size_t>(busIndex)];
        if (bus.customName)
            return;
        if (preferredName.isNotEmpty())
        {
            bus.name = preferredName;
            return;
        }
        for (const auto& ch : channels)
        {
            if (!ch.isAutomation() && ch.destination == busIndex)
            {
                bus.name = ch.name;
                return;
            }
        }
        bus.name.clear();
    }

    void setChannelDestination(int channelIndex, int newBus)
    {
        if (!juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size())) || buses.empty())
            return;
        const int clamped = std::clamp(newBus, 0, static_cast<int>(buses.size()) - 1);
        auto& ch = channels[static_cast<std::size_t>(channelIndex)];
        const int oldBus = ch.destination;
        if (oldBus == clamped)
            return;
        ch.destination = clamped;
        if (!ch.isAutomation())
        {
            syncAutoBusName(oldBus);
            syncAutoBusName(clamped, ch.name);
        }
    }

    void renameChannel(int channelIndex, const juce::String& newName)
    {
        if (!juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size())))
            return;
        const auto trimmed = newName.trim().substring(0, 80);
        if (trimmed.isEmpty())
            return;
        auto& ch = channels[static_cast<std::size_t>(channelIndex)];
        ch.name = trimmed;
        for (auto& pattern : patterns)
        {
            auto& rows = pattern.data.getChannels();
            if (static_cast<std::size_t>(channelIndex) < rows.size())
                rows[static_cast<std::size_t>(channelIndex)].name = trimmed;
        }
        if (!ch.isAutomation())
            syncAutoBusName(ch.destination, trimmed);
    }

    int insertChannelAt(int insertIndex, SamplerChannel channel)
    {
        if (channels.size() >= maxChannels)
            return -1;
        const int clamped = std::clamp(insertIndex, 0, static_cast<int>(channels.size()));
        const auto chName = channel.name;
        channels.insert(channels.begin() + clamped, std::move(channel));
        for (auto& pattern : patterns)
        {
            auto& rows = pattern.data.getChannels();
            const auto pos = std::min<std::size_t>(static_cast<std::size_t>(clamped), rows.size());
            rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(pos), ChannelData { chName });
        }
        return clamped;
    }

    std::shared_ptr<const Sample> findLoadedSampleForFile(const juce::File& file) const noexcept
    {
        if (file == juce::File())
            return {};
        for (const auto& ch : channels)
            if (ch.file == file && ch.sample)
                return ch.sample;
        return {};
    }

    void pruneOrphanedInitializedControls(const std::vector<AutomationTarget>& candidateTargets)
    {
        for (const auto& target : candidateTargets)
        {
            bool stillLinked = false;
            for (const auto& ch : channels)
            {
                if (!ch.automation)
                    continue;
                for (const auto& link : ch.automation->targets)
                {
                    if (link.target.matchesTarget(target))
                    {
                        stillLinked = true;
                        break;
                    }
                }
                if (stillLinked)
                    break;
            }
            if (!stillLinked)
                removeInitializedControl(target);
        }
    }

    bool removeChannel(int channelId)
    {
        const auto found = std::find_if(channels.begin(), channels.end(), [channelId](const auto& ch) { return ch.id == channelId; });
        if (found == channels.end())
            return false;
        const auto index = static_cast<std::size_t>(found - channels.begin());
        const bool wasAutomation = found->isAutomation();
        const int oldDest = found->destination;
        std::vector<AutomationTarget> removedTargets;
        if (wasAutomation && found->automation)
        {
            removedTargets.reserve(found->automation->targets.size());
            for (const auto& link : found->automation->targets)
                removedTargets.push_back(link.target);
        }
        channels.erase(found);
        for (auto& pattern : patterns)
        {
            auto& rows = pattern.data.getChannels();
            if (index < rows.size())
                rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(index));
        }
        std::erase_if(clips, [channelId](const auto& clip) { return clip.automationChannelId == channelId; });
        std::erase_if(midiRoutes, [channelId](const auto& route) { return route.target == channelId; });
        std::erase_if(midiLinks, [channelId](const auto& link)
        {
            return link.parameter != MidiParameter::masterGain && link.target == channelId;
        });
        for (auto& ch : channels)
        {
            if (!ch.automation)
                continue;
            std::erase_if(ch.automation->targets, [channelId](const auto& link)
            {
                const auto d = link.target.domain;
                return (d == AutomationDomain::channel || d == AutomationDomain::sampler
                        || d == AutomationDomain::hexion || d == AutomationDomain::vst3Instrument)
                    && link.target.objectId == channelId;
            });
        }
        if (wasAutomation)
        {
            pruneOrphanedInitializedControls(removedTargets);
        }
        else
        {
            std::erase_if(initializedControls, [channelId](const auto& entry)
            {
                const auto d = entry.target.domain;
                return (d == AutomationDomain::channel || d == AutomationDomain::sampler
                        || d == AutomationDomain::hexion || d == AutomationDomain::vst3Instrument)
                    && entry.target.objectId == channelId;
            });
            syncAutoBusName(oldDest);
        }
        return true;
    }

    const InitializedControl* findInitializedControl(const AutomationTarget& target) const noexcept
    {
        const auto found = std::find_if(initializedControls.begin(), initializedControls.end(),
                                        [&target](const auto& entry) { return entry.target.matchesTarget(target); });
        return found == initializedControls.end() ? nullptr : &*found;
    }

    void setInitializedControl(const AutomationTarget& target, double normalizedValue)
    {
        const double clamped = std::isfinite(normalizedValue) ? std::clamp(normalizedValue, 0.0, 1.0) : 0.0;
        const auto found = std::find_if(initializedControls.begin(), initializedControls.end(),
                                        [&target](const auto& entry) { return entry.target.matchesTarget(target); });
        if (found != initializedControls.end())
        {
            found->normalizedValue = clamped;
            if (target.displayName.isNotEmpty())
                found->target.displayName = target.displayName;
        }
        else if (initializedControls.size() < maxInitializedControls)
            initializedControls.push_back({ target, clamped });
    }

    bool removeInitializedControl(const AutomationTarget& target)
    {
        return std::erase_if(initializedControls, [&target](const auto& entry)
        {
            return entry.target.matchesTarget(target);
        }) != 0;
    }

    const NamedPattern* findPattern(int id) const noexcept
    {
        const auto found = std::find_if(patterns.begin(), patterns.end(), [id](const auto& item) { return item.id == id; });
        return found == patterns.end() ? nullptr : &*found;
    }

    int countPatternClips(int patternId) const noexcept
    {
        int count = 0;
        for (const auto& clip : clips)
            if (clip.isPattern() && clip.patternId == patternId)
                ++count;
        return count;
    }

    bool removePattern(int patternId)
    {
        if (patterns.size() <= 1)
            return false;
        const auto found = std::find_if(patterns.begin(), patterns.end(),
                                        [patternId](const auto& item) { return item.id == patternId; });
        if (found == patterns.end())
            return false;
        std::erase_if(clips, [patternId](const auto& clip)
        {
            return clip.isPattern() && clip.patternId == patternId;
        });
        patterns.erase(found);
        return true;
    }

    bool hasActiveAutomation() const noexcept
    {
        for (const auto& ch : channels)
            if (ch.isAutomation() && ch.automation && !ch.automation->targets.empty())
                return true;
        return false;
    }

    const AudioAsset* findAsset(int id) const noexcept
    {
        const auto found = std::find_if(assets.begin(), assets.end(), [id](const auto& item) { return item.id == id; });
        return found == assets.end() ? nullptr : &*found;
    }

    const SamplerChannel* findSamplerForAsset(const AudioAsset& asset) const noexcept
    {
        if (asset.file == juce::File())
            return nullptr;
        for (const auto& ch : channels)
            if (ch.instrument.kind == ProcessorKind::none && ch.file == asset.file)
                return &ch;
        return nullptr;
    }

    SamplerChannel* findSamplerForAsset(const AudioAsset& asset) noexcept
    {
        if (asset.file == juce::File())
            return nullptr;
        for (auto& ch : channels)
            if (ch.instrument.kind == ProcessorKind::none && ch.file == asset.file)
                return &ch;
        return nullptr;
    }

    double samplerTimeScale(const AudioAsset& asset) const noexcept
    {
        const auto* linked = findSamplerForAsset(asset);
        if (linked == nullptr)
            return 1.0;

        const auto& s = linked->sampler;
        double scale = 1.0;
        const auto& raw = linked->sample;
        const auto& cached = linked->cachedSample;
        if (!s.keepOnDisk && cached && raw && cached->sampleRate > 0.0 && raw->sampleRate > 0.0
            && cached->audio.getNumSamples() > 0 && raw->audio.getNumSamples() > 0)
        {
            const double rawSec = static_cast<double>(raw->audio.getNumSamples()) / raw->sampleRate;
            const double cachedSec = static_cast<double>(cached->audio.getNumSamples()) / cached->sampleRate;
            if (rawSec > 1.0e-6)
                scale *= (cachedSec / rawSec);
        }

        if (s.usesRealtimeStretch())
        {
            const auto* active = (s.keepOnDisk || !cached) ? raw.get() : cached.get();
            const double activeSec = (active != nullptr && active->sampleRate > 0.0 && active->audio.getNumSamples() > 0)
                ? static_cast<double>(active->audio.getNumSamples()) / active->sampleRate
                : (asset.sampleRate > 0.0 && asset.frames > 0 ? static_cast<double>(asset.frames) / asset.sampleRate : 0.0);

            if (s.stretchTimeBeats > 0.0 && bpm > 0.0 && activeSec > 1.0e-6)
            {
                const double targetSec = s.stretchTimeBeats * 60.0 / bpm;
                scale *= (targetSec / activeSec);
            }
            scale *= std::max(0.05, static_cast<double>(s.stretchMul));
        }

        return std::clamp(scale, 0.0625, 16.0);
    }

    bool usesAudioSource(int id) const noexcept
    {
        return std::any_of(clips.begin(), clips.end(), [id](const auto& clip) { return clip.assetId == id; });
    }

    bool canPlaceAudio(const AudioAsset& asset, int lane, Tick start) const noexcept
    {
        return juce::isPositiveAndBelow(lane, lanes.size()) && start >= 0 && clips.size() < maxClips
            && asset.sampleRate > 0 && asset.frames > 0
            && toBeats(start) + static_cast<double>(asset.frames) / asset.sampleRate * bpm / 60.0 <= toBeats(timelineLimit);
    }

    bool placeAudio(int assetId, int lane, Tick start)
    {
        const auto* asset = findAsset(assetId);
        if (asset == nullptr || !canPlaceAudio(*asset, lane, start))
            return false;
        clips.push_back({ nextId(clips), lane, start, 0, assetId, 0, asset->frames });
        return true;
    }

    bool removeUnusedAudioSource(int id)
    {
        return !usesAudioSource(id) && std::erase_if(assets, [id](const auto& asset) { return asset.id == id; }) != 0;
    }

    bool splitAudioClip(int id, Tick at)
    {
        const auto target = std::find_if(clips.begin(), clips.end(), [id](const auto& clip) { return clip.id == id; });
        if (target == clips.end() || !target->isAudio() || at <= target->start || clips.size() >= maxClips)
            return false;
        const auto* asset = findAsset(target->assetId);
        const double totalBeats = asset != nullptr ? clipBeats(*target) : 0.0;
        if (asset == nullptr || totalBeats <= 0.0 || toBeats(at - target->start) >= totalBeats)
            return false;

        const double fraction = std::clamp(toBeats(at - target->start) / totalBeats, 0.0, 1.0);
        const auto cut = static_cast<juce::int64>(std::llround(fraction * static_cast<double>(target->sourceLength)));
        if (cut <= 0 || cut >= target->sourceLength)
            return false;

        auto right = *target;
        right.id = nextId(clips);
        right.start = at;
        right.sourceStart += cut;
        right.sourceLength -= cut;
        if (right.fadeIn > 0)
            right.fadeInOffset = std::min(asset->frames, right.fadeInOffset + cut);
        if (target->fadeOut > 0)
            target->fadeOutOffset = std::min(asset->frames, target->fadeOutOffset + right.sourceLength);
        target->sourceLength = cut;
        clips.push_back(right);
        return true;
    }

    double clipBeats(const Clip& clip) const noexcept
    {
        if (clip.isAudio())
        {
            if (const auto* asset = findAsset(clip.assetId); asset != nullptr && asset->sampleRate > 0.0)
                return static_cast<double>(clip.sourceLength) / asset->sampleRate * bpm / 60.0 * samplerTimeScale(*asset);
        }
        else if (clip.isAutomation())
            return toBeats(std::max<Tick>(0, clip.automationLength));
        else if (const auto* pattern = findPattern(clip.patternId))
            return toBeats(pattern->data.length());
        return 0.0;
    }
};

inline bool routingOrder(const std::vector<Bus>& buses, std::vector<int>& order)
{
    const auto count = static_cast<int>(buses.size());
    if (count < 1 || count > maxBusCount || !buses.front().sends.empty())
        return false;
    std::array<int, maxBusCount> incoming {};
    for (int source = 0; source < count; ++source)
    {
        std::array<bool, maxBusCount> seen {};
        for (const auto& send : buses[static_cast<std::size_t>(source)].sends)
        {
            const auto target = send.destination;
            if (!juce::isPositiveAndBelow(target, count) || target == source || seen[static_cast<std::size_t>(target)]
                || !std::isfinite(send.gain) || (send.sidechain ? send.gain != 0.0f : send.gain <= 0.0f || send.gain > 1.25f))
                return false;
            seen[static_cast<std::size_t>(target)] = true;
            ++incoming[static_cast<std::size_t>(target)];
        }
    }
    order.clear();
    for (int i = 0; i < count; ++i)
        if (incoming[static_cast<std::size_t>(i)] == 0)
            order.push_back(i);
    for (std::size_t i = 0; i < order.size(); ++i)
        for (const auto& send : buses[static_cast<std::size_t>(order[i])].sends)
            if (--incoming[static_cast<std::size_t>(send.destination)] == 0)
                order.push_back(send.destination);
    return order.size() == buses.size();
}

inline bool hasSidechain(const std::vector<Bus>& buses, int source, int destination)
{
    return juce::isPositiveAndBelow(source, static_cast<int>(buses.size()))
        && std::any_of(buses[static_cast<std::size_t>(source)].sends.begin(),
                       buses[static_cast<std::size_t>(source)].sends.end(), [destination](const auto& send)
        { return send.sidechain && send.destination == destination; });
}

enum class RouteEdit { route, routeOnly, sidechain, remove };
enum class RouteResult { changed, unchanged, invalid, feedback };

inline RouteResult editRoute(std::vector<Bus>& buses, int source, int destination, RouteEdit edit, float gain = 1.0f)
{
    const auto count = static_cast<int>(buses.size());
    const auto audible = edit == RouteEdit::route || edit == RouteEdit::routeOnly;
    if (source <= 0 || !juce::isPositiveAndBelow(source, count) || !juce::isPositiveAndBelow(destination, count)
        || source == destination || (audible && (!std::isfinite(gain) || gain <= 0.0f || gain > 1.25f)))
        return RouteResult::invalid;

    auto candidate = buses;
    auto& sends = candidate[static_cast<std::size_t>(source)].sends;
    auto existing = std::find_if(sends.begin(), sends.end(), [destination](const auto& send)
    { return send.destination == destination; });
    if (edit == RouteEdit::remove)
    {
        if (existing == sends.end())
            return RouteResult::unchanged;
        sends.erase(existing);
    }
    else
    {
        const Send next { destination, audible ? gain : 0.0f, !audible };
        if (existing == sends.end())
            sends.push_back(next);
        else
            *existing = next;
        if (edit == RouteEdit::routeOnly)
            std::erase_if(sends, [destination](const auto& send) { return !send.sidechain && send.destination != destination; });
    }
    if (sends == buses[static_cast<std::size_t>(source)].sends)
        return RouteResult::unchanged;

    std::vector<int> order;
    if (!routingOrder(candidate, order))
        return RouteResult::feedback;
    if (!hasSidechain(candidate, source, destination))
        for (auto& slot : candidate[static_cast<std::size_t>(destination)].effects)
            if (slot.sidechainSource == source)
                slot.sidechainSource = -1;
    buses = std::move(candidate);
    return RouteResult::changed;
}
}
