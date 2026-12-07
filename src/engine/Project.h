#pragma once

#include "Pattern.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace musika::engine
{
inline constexpr int busCount = 5;
inline constexpr int laneCount = 6;
inline constexpr int barCount = 16;

struct Sample
{
    juce::AudioBuffer<float> audio;
    double sampleRate {};
};

struct SamplerChannel
{
    int id {};
    juce::File file;
    std::shared_ptr<const Sample> sample;
};

struct MixSettings
{
    float gain { 1.0f };
    float pan {};
    bool muted {};
};

struct NamedPattern
{
    int id { 1 };
    Pattern data { "Pattern 1" };
};

struct Clip
{
    int lane {};
    int bar {};
    int patternId {};
};

struct Project
{
    Project() { patterns.front().data.getChannels().clear(); }

    double bpm { 130.0 };
    std::vector<SamplerChannel> channels;
    std::vector<NamedPattern> patterns { NamedPattern {} };
    std::vector<Clip> clips;
    std::array<MixSettings, busCount> buses {};

    int addChannel(const juce::String& name, const juce::File& file, std::shared_ptr<const Sample> sample)
    {
        const int id = channels.empty() ? 1 : channels.back().id + 1;
        channels.push_back({ id, file, std::move(sample) });
        for (auto& pattern : patterns)
            pattern.data.addChannel(name);
        return static_cast<int>(channels.size()) - 1;
    }
};
}
