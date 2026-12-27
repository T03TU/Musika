// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <array>
#include <complex>
#include <optional>
#include <span>

namespace musika::engine
{
// Existing numeric values are stored in project files.
enum class ProcessorKind { none, tone, filter, compressor, delay, reverb, vst3, equalizer, hexion, automation = 9, octaform = 10, kinetik = 11 };

constexpr bool isHostedInstrument(ProcessorKind kind) noexcept
{
    return kind == ProcessorKind::vst3 || kind == ProcessorKind::hexion
        || kind == ProcessorKind::octaform || kind == ProcessorKind::kinetik;
}

struct EffectParameter
{
    const char* id;
    const char* name;
    const char* unit;
    float minimum, maximum, initial, step;
    bool logarithmic {};
};

using EffectParameters = std::array<float, 9>;

namespace eq { constexpr int frequency(int band) { return band * 3; } }
namespace lowpass { enum { cutoff, q, slope, drive }; }
namespace compressor { enum { threshold, ratio, attack, release, knee, makeup }; }
namespace delay { enum { time, sync, division, feedback, tone, spread }; }
namespace reverb { enum { room, decay, preDelay, damping }; }
inline constexpr double maxSyncDelaySeconds = 6.0;
inline constexpr double maxDelaySpread = 0.2;

std::span<const EffectParameter> effectParameters(ProcessorKind) noexcept;
EffectParameters defaultEffectParameters(ProcessorKind, std::optional<float> legacyAmount = {}) noexcept;
const char* slopeName(int slope) noexcept;
const char* delayDivisionName(int division) noexcept;
double delaySeconds(const EffectParameters&, double bpm) noexcept;
float compressorGainDb(float inputDb, const EffectParameters&) noexcept;
float legacyCompressorGain(float input, float amount) noexcept;

struct Biquad
{
    double b0 { 1.0 }, b1 {}, b2 {}, a1 {}, a2 {};
    std::complex<double> response(double frequency, double sampleRate) const noexcept;
    double magnitude(double frequency, double sampleRate) const noexcept;
};

Biquad equalizerBand(const EffectParameters&, int band, double sampleRate) noexcept;
Biquad trackEqualizerBand(const EffectParameters&, int band, double sampleRate) noexcept;
Biquad lowpassSection(const EffectParameters&, double sampleRate) noexcept;
int lowpassSections(const EffectParameters&) noexcept;
}
