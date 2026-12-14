// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Project.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace musika::engine
{

enum class MetronomePreset
{
    hihat = 0,
    tick,
    beep,
    cowbell,
    pulse
};

inline constexpr double downbeatPitchRatio = 1.3348398541700344; // 2^(+500 / 1200)
inline constexpr float offbeatAccentGain = 0.72f;

struct MetronomeSettings
{
    bool enabled { false };
    int precountBars { 0 };     // 0 = Off, 1 = 1 Bar, 2 = 2 Bars
    bool precountOnPlay { false }; // false = recording-only; true = every Play
    MetronomePreset preset { MetronomePreset::tick };
    float gainDb { 0.0f };      // [-12.0f, +12.0f]
    int previewBus { 0 };       // 0 = Master, 1..125 = Insert
    int timeSigNum { 4 };       // 3, 4, 5, 6
    int timeSigDenom { 4 };     // 4 or 8

    bool operator==(const MetronomeSettings&) const = default;
};

class MetronomeBank
{
public:
    MetronomeBank();
    const Sample& sampleFor(MetronomePreset preset) const noexcept;

private:
    std::array<Sample, 5> presets;
};

/** 4-point cubic Hermite interpolation for Beat 1 (+500 cents) resampling. */
inline float hermiteSample(const float* data, int numSamples, double pos) noexcept
{
    if (data == nullptr || numSamples <= 0 || pos < 0.0 || pos >= static_cast<double>(numSamples))
        return 0.0f;

    const auto i1 = static_cast<int>(pos);
    const auto frac = static_cast<float>(pos - i1);
    const auto at = [data, numSamples](int idx) noexcept
    {
        return (idx >= 0 && idx < numSamples) ? data[idx] : 0.0f;
    };

    const float y0 = at(i1 - 1);
    const float y1 = at(i1);
    const float y2 = at(i1 + 1);
    const float y3 = at(i1 + 2);

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

/** Linear gain <= 0 dB; normalized soft-knee tanh() saturation > 0 dB up to +12 dB. */
inline float applyMetronomeGainAndClip(float sample, float gainDb) noexcept
{
    const float clampedDb = std::clamp(gainDb, -12.0f, 12.0f);
    const float linear = std::pow(10.0f, clampedDb / 20.0f);
    if (clampedDb <= 0.0f)
        return sample * linear;
    return std::tanh(sample * linear) / std::tanh(linear);
}

} // namespace musika::engine
