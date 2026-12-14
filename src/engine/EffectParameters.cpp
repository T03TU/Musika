// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "EffectParameters.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace musika::engine
{
namespace
{
constexpr EffectParameter equalizerSpecs[] {
    { "lowFrequency", "Frequency", " Hz", 20, 20000, 100, 1, true },
    { "lowGain", "Gain", " dB", -18, 18, 0, 0.1f },
    { "lowQ", "Q", "", 0.2f, 12, 0.8f, 0.01f, true },
    { "midFrequency", "Frequency", " Hz", 20, 20000, 1000, 1, true },
    { "midGain", "Gain", " dB", -18, 18, 0, 0.1f },
    { "midQ", "Q", "", 0.2f, 12, 1.0f, 0.01f, true },
    { "highFrequency", "Frequency", " Hz", 20, 20000, 8000, 1, true },
    { "highGain", "Gain", " dB", -18, 18, 0, 0.1f },
    { "highQ", "Q", "", 0.2f, 12, 0.8f, 0.01f, true }
};
constexpr EffectParameter filterSpecs[] {
    { "cutoff", "Cutoff", " Hz", 20, 20000, 1800, 1, true },
    { "q", "Resonance", "", 0.25f, 6.0f, 0.71f, 0.01f, true },
    { "slope", "Slope", "", 0, 2, 1, 1 },
    { "drive", "Drive", " dB", 0, 24, 0, 0.1f }
};
constexpr EffectParameter compressorSpecs[] {
    { "threshold", "Threshold", " dB", -60, 0, -18, 0.1f },
    { "ratio", "Ratio", ":1", 1, 20, 4, 0.1f, true },
    { "attack", "Attack", " ms", 0.1f, 100, 5, 0.1f, true },
    { "release", "Release", " ms", 10, 1000, 80, 1, true },
    { "knee", "Knee", " dB", 0, 24, 6, 0.1f },
    { "makeup", "Makeup", " dB", -12, 24, 0, 0.1f }
};
constexpr EffectParameter delaySpecs[] {
    { "time", "Time", " ms", 25, 1500, 375, 1, true },
    { "sync", "Time mode", "", 0, 1, 0, 1 },
    { "division", "Division", "", 0, 6, 4, 1 },
    { "feedback", "Feedback", "%", 0, 90, 35, 1 },
    { "tone", "Echo tone", " Hz", 200, 20000, 9500, 1, true },
    { "spread", "Spread", "%", 0, 100, 0, 1 }
};
constexpr EffectParameter reverbSpecs[] {
    { "room", "Room size", "%", 0, 100, 50, 1 },
    { "decay", "Decay", " s", 0.2f, 12, 2.4f, 0.01f, true },
    { "preDelay", "Pre-delay", " ms", 0, 120, 18, 1 },
    { "damping", "Damping", "%", 0, 100, 45, 1 }
};
constexpr const char* slopes[] { "6 dB/oct", "12 dB/oct", "24 dB/oct" };
constexpr const char* divisions[] { "1/32", "1/16", "1/8", "1/8 dotted", "1/4", "1/4 dotted", "1/2" };
constexpr double divisionBeats[] { 0.125, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 };
constexpr double twoPi = 2.0 * std::numbers::pi;

double frequencyForRate(double frequency, double rate) noexcept
{
    return std::clamp(frequency, 1.0, rate * 0.45);
}
}

std::span<const EffectParameter> effectParameters(ProcessorKind kind) noexcept
{
    switch (kind)
    {
        case ProcessorKind::equalizer: return equalizerSpecs;
        case ProcessorKind::filter: return filterSpecs;
        case ProcessorKind::compressor: return compressorSpecs;
        case ProcessorKind::delay: return delaySpecs;
        case ProcessorKind::reverb: return reverbSpecs;
        default: return {};
    }
}

EffectParameters defaultEffectParameters(ProcessorKind kind, std::optional<float> legacyAmount) noexcept
{
    EffectParameters values {};
    const auto specs = effectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
        values[i] = specs[i].initial;
    if (!legacyAmount)
        return values;

    const float amount = *legacyAmount;
    switch (kind)
    {
        case ProcessorKind::filter:
            values[lowpass::cutoff] = 80.0f * std::pow(180.0f, amount);
            values[lowpass::slope] = 0.0f;
            break;
        case ProcessorKind::compressor:
            values[compressor::threshold] = 20.0f * std::log10(0.85f - 0.75f * amount);
            values[compressor::knee] = 0.0f;
            break;
        case ProcessorKind::delay: values[delay::time] = 25.0f + amount * 725.0f; break;
        case ProcessorKind::reverb:
            values[reverb::room] = amount * 100.0f;
            values[reverb::preDelay] = 0.0f;
            break;
        default: break;
    }
    return values;
}

const char* slopeName(int slope) noexcept { return slopes[slope]; }
const char* delayDivisionName(int division) noexcept { return divisions[division]; }

double delaySeconds(const EffectParameters& p, double bpm) noexcept
{
    if (p[delay::sync] == 0.0f)
        return 0.001 * p[delay::time];
    return divisionBeats[static_cast<int>(p[delay::division])] * 60.0 / std::max(20.0, bpm);
}

float compressorGainDb(float inputDb, const EffectParameters& p) noexcept
{
    const auto over = inputDb - p[compressor::threshold];
    const auto scale = 1.0f / p[compressor::ratio] - 1.0f;
    const auto knee = p[compressor::knee];
    if (over <= -0.5f * knee)
        return 0.0f;
    if (over >= 0.5f * knee)
        return over * scale;
    const auto distance = over + 0.5f * knee;
    return scale * distance * distance / (2.0f * knee);
}

float legacyCompressorGain(float input, float amount) noexcept
{
    const auto threshold = 0.85f - 0.75f * amount;
    return input > threshold ? (threshold + (input - threshold) * 0.25f) / input : 1.0f;
}

std::complex<double> Biquad::response(double frequency, double sampleRate) const noexcept
{
    const auto z = std::polar(1.0, -twoPi * frequency / sampleRate);
    return (b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z);
}

double Biquad::magnitude(double frequency, double sampleRate) const noexcept { return std::abs(response(frequency, sampleRate)); }

Biquad equalizerBand(const EffectParameters& p, int band, double rate) noexcept
{
    const auto i = eq::frequency(band);
    const auto w = twoPi * frequencyForRate(p[i], rate) / rate;
    const auto a = std::pow(10.0, p[i + 1] / 40.0);
    const auto alpha = std::sin(w) / (2.0 * p[i + 2]);
    const auto middle = -2.0 * std::cos(w);
    const auto a0 = 1.0 + alpha / a;
    return { (1.0 + alpha * a) / a0, middle / a0, (1.0 - alpha * a) / a0, middle / a0, (1.0 - alpha / a) / a0 };
}

Biquad trackEqualizerBand(const EffectParameters& p, int band, double rate) noexcept
{
    const auto i = eq::frequency(band);
    if (p[i + 1] == 0.0f)
        return {};
    if (band == 1)
        return equalizerBand(p, band, rate);

    const auto w = twoPi * frequencyForRate(p[i], rate) / rate;
    const auto a = std::pow(10.0, p[i + 1] / 40.0);
    const auto plus = a + 1.0;
    const auto minus = a - 1.0;
    const auto cosine = std::cos(w);
    const auto beta = std::sqrt(a) * std::sin(w) / p[i + 2];
    if (band == 0)
    {
        const auto a0 = plus + minus * cosine + beta;
        return { a * (plus - minus * cosine + beta) / a0, 2.0 * a * (minus - plus * cosine) / a0,
                 a * (plus - minus * cosine - beta) / a0, -2.0 * (minus + plus * cosine) / a0,
                 (plus + minus * cosine - beta) / a0 };
    }
    const auto a0 = plus - minus * cosine + beta;
    return { a * (plus + minus * cosine + beta) / a0, -2.0 * a * (minus + plus * cosine) / a0,
             a * (plus + minus * cosine - beta) / a0, 2.0 * (minus - plus * cosine) / a0,
             (plus - minus * cosine - beta) / a0 };
}

Biquad lowpassSection(const EffectParameters& p, double rate) noexcept
{
    const auto w = twoPi * frequencyForRate(p[lowpass::cutoff], rate) / rate;
    if (p[lowpass::slope] == 0.0f)
    {
        const auto pole = std::exp(-w);
        return { 1.0 - pole, 0.0, 0.0, -pole, 0.0 };
    }
    const auto cosine = std::cos(w);
    const auto alpha = std::sin(w) / (2.0 * p[lowpass::q]);
    const auto a0 = 1.0 + alpha;
    const auto b = (1.0 - cosine) / (2.0 * a0);
    return { b, 2.0 * b, b, -2.0 * cosine / a0, (1.0 - alpha) / a0 };
}

int lowpassSections(const EffectParameters& p) noexcept { return p[lowpass::slope] == 2.0f ? 2 : 1; }
}
