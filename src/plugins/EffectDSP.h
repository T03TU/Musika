// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Project.h"
#include <atomic>

namespace musika::plugins
{
struct DetectorInput
{
    const float* left {};
    const float* right {};

    float peak(int frame, float mainLeft, float mainRight) const noexcept
    {
        return left != nullptr ? std::max(std::abs(left[frame]), std::abs(right[frame]))
                               : std::max(std::abs(mainLeft), std::abs(mainRight));
    }
};

class EffectDSP
{
public:
    explicit EffectDSP(engine::ProcessorKind kind) : kind(kind) {}
    void prepare(double sampleRate, int maxBlockFrames);
    void reset() noexcept;
    void process(float* left, float* right, int frames, double bpm, const engine::ProcessorSlot&, DetectorInput = {}) noexcept;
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
        int mask {};
        int valid {};
        void prepare(int size);
        void clear() noexcept { write = 0; valid = 0; }
        float read(double lag) const noexcept;
        float readAt(int whole, float frac) const noexcept;
        void push(float sample) noexcept;
    };

    void processLegacy(float*, float*, int, const engine::ProcessorSlot&, DetectorInput) noexcept;
    void processFilter(float*, float*, int, const engine::EffectParameters&, float mix) noexcept;
    void processCompressor(float*, float*, int, const engine::EffectParameters&, float mix, DetectorInput) noexcept;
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

    // Cached block-level coefficients (invalidated when parameters or sample rate change)
    bool compCacheValid { false };
    engine::EffectParameters cachedCompParams {};
    float cachedCompAttack {}, cachedCompRelease {}, cachedCompMakeup { 1.0f }, cachedCompKneeStartLin {};

    bool reverbCacheValid { false };
    engine::EffectParameters cachedReverbParams {};
    float cachedReverbTone {};
    double cachedReverbPreDelay {};
    std::array<double, 4> cachedReverbTargets {};
    std::array<float, 4> cachedReverbFeedback {};

    bool delayCacheValid { false };
    engine::EffectParameters cachedDelayParams {};
    double cachedDelayBpm {};
    std::array<double, 2> cachedDelayTargets {};
    float cachedDelayTone {};

    bool filterCacheValid { false };
    engine::EffectParameters cachedFilterParams {};
    std::array<engine::Biquad, 3> cachedFilterTargets {};
    float cachedFilterExtra {}, cachedFilterBoost { 1.0f }, cachedFilterDriveMix {};
    bool filterConverged { false };
};
}
