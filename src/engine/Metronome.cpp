// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Metronome.h"
#include <cstdint>
#include <numbers>

namespace musika::engine
{
namespace
{
constexpr double bankSampleRate = 44100.0;
constexpr double twoPi = 2.0 * std::numbers::pi_v<double>;

struct BiquadState
{
    double b0 {}, b1 {}, b2 {}, a1 {}, a2 {};
    double z1 {}, z2 {};

    static BiquadState bandpass(double sampleRate, double freq, double q) noexcept
    {
        const double w0 = twoPi * freq / sampleRate;
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        return {
            alpha / a0,
            0.0,
            -alpha / a0,
            (-2.0 * std::cos(w0)) / a0,
            (1.0 - alpha) / a0
        };
    }

    static BiquadState highpass(double sampleRate, double freq, double q) noexcept
    {
        const double w0 = twoPi * freq / sampleRate;
        const double cosW0 = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        return {
            ((1.0 + cosW0) * 0.5) / a0,
            -(1.0 + cosW0) / a0,
            ((1.0 + cosW0) * 0.5) / a0,
            (-2.0 * cosW0) / a0,
            (1.0 - alpha) / a0
        };
    }

    double process(double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

void normalizeToPeak(juce::AudioBuffer<float>& audio, float targetPeak) noexcept
{
    float peak = 0.0f;
    const int n = audio.getNumSamples();
    const auto* data = audio.getReadPointer(0);
    for (int i = 0; i < n; ++i)
        peak = std::max(peak, std::abs(data[i]));
    if (peak > 1.0e-6f)
        audio.applyGain(targetPeak / peak);
}

Sample makeHihat()
{
    Sample s;
    s.sampleRate = bankSampleRate;
    const int n = static_cast<int>(0.045 * bankSampleRate);
    s.audio.setSize(1, n);
    auto* out = s.audio.getWritePointer(0);

    auto bp = BiquadState::bandpass(bankSampleRate, 7800.0, 2.2);
    auto hp = BiquadState::highpass(bankSampleRate, 4200.0, 0.707);
    std::uint32_t rng = 0x9E3779B9u;

    const double attackSamples = 0.0015 * bankSampleRate;
    for (int i = 0; i < n; ++i)
    {
        rng = rng * 1664525u + 1013904223u;
        const double white = (static_cast<double>(rng >> 8) / static_cast<double>(1 << 24)) * 2.0 - 1.0;
        const double filtered = hp.process(bp.process(white));
        const double env = (i < attackSamples ? i / attackSamples : 1.0)
                         * std::exp(-static_cast<double>(i) / (0.0085 * bankSampleRate));
        out[i] = static_cast<float>(filtered * env);
    }
    out[n - 1] = 0.0f;
    normalizeToPeak(s.audio, 0.85f);
    return s;
}

Sample makeTick()
{
    Sample s;
    s.sampleRate = bankSampleRate;
    const int n = static_cast<int>(0.028 * bankSampleRate);
    s.audio.setSize(1, n);
    auto* out = s.audio.getWritePointer(0);

    auto bp = BiquadState::bandpass(bankSampleRate, 1900.0, 3.2);
    double phase = 0.0;
    const double attackSamples = 0.001 * bankSampleRate;

    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / bankSampleRate;
        const double freq = 1650.0 * (0.75 + 0.60 * std::exp(-t / 0.006));
        phase += freq / bankSampleRate;
        phase -= std::floor(phase);
        const double tri = 4.0 * std::abs(phase - 0.5) - 1.0;
        const double env = (i < attackSamples ? i / attackSamples : 1.0)
                         * std::exp(-t / 0.0055);
        out[i] = static_cast<float>(bp.process(tri) * env);
    }
    out[n - 1] = 0.0f;
    normalizeToPeak(s.audio, 0.92f);
    return s;
}

Sample makeBeep()
{
    Sample s;
    s.sampleRate = bankSampleRate;
    const int n = static_cast<int>(0.052 * bankSampleRate);
    s.audio.setSize(1, n);
    auto* out = s.audio.getWritePointer(0);

    const double attackSamples = 0.003 * bankSampleRate;
    const double sustainEnd = 0.034 * bankSampleRate;
    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / bankSampleRate;
        double env = 1.0;
        if (i < attackSamples)
            env = static_cast<double>(i) / attackSamples;
        else if (i > sustainEnd)
            env = std::exp(-static_cast<double>(i - sustainEnd) / (0.0045 * bankSampleRate));
        out[i] = static_cast<float>(0.65 * env * std::sin(twoPi * 1000.0 * t));
    }
    out[n - 1] = 0.0f;
    return s;
}

Sample makeCowbell()
{
    Sample s;
    s.sampleRate = bankSampleRate;
    const int n = static_cast<int>(0.072 * bankSampleRate);
    s.audio.setSize(1, n);
    auto* out = s.audio.getWritePointer(0);

    auto bp = BiquadState::bandpass(bankSampleRate, 920.0, 2.8);
    const double attackSamples = 0.0015 * bankSampleRate;

    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / bankSampleRate;
        const double sq1 = std::sin(twoPi * 540.0 * t) >= 0.0 ? 1.0 : -1.0;
        const double sq2 = std::sin(twoPi * 800.0 * t) >= 0.0 ? 1.0 : -1.0;
        const double env = (i < attackSamples ? i / attackSamples : 1.0)
                         * std::exp(-t / 0.018);
        out[i] = static_cast<float>(bp.process(0.5 * (sq1 + sq2)) * env);
    }
    out[n - 1] = 0.0f;
    normalizeToPeak(s.audio, 0.70f);
    return s;
}

Sample makePulse()
{
    Sample s;
    s.sampleRate = bankSampleRate;
    const int n = static_cast<int>(0.038 * bankSampleRate);
    s.audio.setSize(1, n);
    auto* out = s.audio.getWritePointer(0);

    double phase = 0.0;
    const double attackSamples = 0.001 * bankSampleRate;
    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double>(i) / bankSampleRate;
        const double freq = 95.0 + 325.0 * std::exp(-t / 0.0075);
        phase += twoPi * freq / bankSampleRate;
        const double env = (i < attackSamples ? i / attackSamples : 1.0)
                         * std::exp(-t / 0.0085);
        out[i] = static_cast<float>(env * std::sin(phase));
    }
    out[n - 1] = 0.0f;
    normalizeToPeak(s.audio, 0.92f);
    return s;
}
} // namespace

MetronomeBank::MetronomeBank()
    : presets { makeHihat(), makeTick(), makeBeep(), makeCowbell(), makePulse() }
{
}

const Sample& MetronomeBank::sampleFor(MetronomePreset preset) const noexcept
{
    const auto index = static_cast<std::size_t>(preset);
    return presets[index < presets.size() ? index : static_cast<std::size_t>(MetronomePreset::tick)];
}

} // namespace musika::engine
