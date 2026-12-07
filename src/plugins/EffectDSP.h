#pragma once

#include "../engine/Project.h"
#include <atomic>

namespace musika::plugins
{
class EffectDSP
{
public:
    explicit EffectDSP(engine::ProcessorKind kind) : kind(kind) {}
    void prepare(double sampleRate, int maxBlockFrames);
    void process(float* left, float* right, int frames, double bpm, const engine::ProcessorSlot&) noexcept;
    float gainReduction() const noexcept { return reduction.load(std::memory_order_relaxed); }

private:
    struct Section
    {
        engine::Biquad coefficients;
        std::array<double, 2> z1 {}, z2 {};
        void approach(const engine::Biquad&, double) noexcept;
        float process(float sample, int channel) noexcept;
    };

    struct DelayLine
    {
        std::vector<float> data;
        int write {};
        void prepare(int size);
        float read(double lag) const noexcept;
        void push(float sample) noexcept;
    };

    void processLegacy(float*, float*, int, const engine::ProcessorSlot&) noexcept;
    void processFilter(float*, float*, int, const engine::EffectParameters&, float mix) noexcept;
    void processCompressor(float*, float*, int, const engine::EffectParameters&, float mix) noexcept;
    void processDelay(float*, float*, int, const engine::EffectParameters&, float mix, double bpm) noexcept;
    void processReverb(float*, float*, int, const engine::EffectParameters&, float mix) noexcept;

    engine::ProcessorKind kind;
    double rate {}, smoothing {};
    bool firstBlock { true };
    std::array<Section, 3> sections;
    std::array<DelayLine, 2> delayLines;
    std::array<DelayLine, 4> roomLines;
    std::array<double, 4> roomLengths {};
    std::array<double, 2> echoLengths {};
    std::array<float, 4> roomDamping {};
    std::array<float, 2> echoDamping {};
    double preDelay {};
    float envelope {}, gainDb {}, extraSection {}, driveGain { 1.0f }, driveBlend {}, makeupGain { 1.0f };
    juce::SmoothedValue<float> wetMix;
    std::atomic<float> reduction {};
    juce::Reverb legacyReverb;
    std::array<float, 2> legacyFilter {};
    juce::AudioBuffer<float> legacyWet;
};
}
