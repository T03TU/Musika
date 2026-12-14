// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <cmath>
#include <cstdint>

namespace musika::engine
{
enum class DeclickMode : std::uint8_t
{
    outOnlyNoBleeding = 0,
    transientNoBleeding = 1,
    transientBleeding = 2,
    genericBleeding = 3,
    smoothBleeding = 4,
    crossfadeBleeding = 5
};

enum class StretchMode : std::uint8_t
{
    resample = 0,
    stretch = 1,
    stretchPro = 2,
    e3Generic = 3,
    e3Mono = 4,
    sliceStretch = 5,
    sliceMap = 6
};

enum class SamplerFilterType : std::uint8_t
{
    lowPass = 0,
    bandPass = 1,
    highPass = 2
};

struct PrecomputedTools
{
    bool removeDcOffset { false };
    bool reversePolarity { false };
    bool normalize { false };
    bool fadeStereo { false };
    bool reverse { false };
    bool swapStereo { false };

    float smpStart { 0.0f };
    float smpLength { 1.0f };
    float fadeIn { 0.0f };
    float fadeOut { 0.0f };
    float crossfade { 0.0f };
    float trimThreshold { 0.0f };

    bool operator==(const PrecomputedTools&) const = default;

    bool isDefault() const noexcept
    {
        return *this == PrecomputedTools {};
    }
};

struct PrecomputedValve
{
    float boost { 0.0f };
    bool clip { false };
    float eqTilt { 0.0f };
    float rmMix { 0.0f };
    float rmFreq { 0.25f };
    float cut { 1.0f };
    float res { 0.0f };
    float reverbMix { 0.0f };
    bool reverbHall { false };
    float stereoDelay { 0.0f };
    float pogo { 0.0f };

    bool operator==(const PrecomputedValve&) const = default;

    bool isDefault() const noexcept
    {
        return *this == PrecomputedValve {};
    }
};

struct DahdsrEnvelope
{
    bool enabled { false };
    float delayMs { 0.0f };
    float attackMs { 0.0f };
    float holdMs { 0.0f };
    float decayMs { 200.0f };
    float sustain { 1.0f };
    float releaseMs { 20.0f };
    float amount { 0.0f };

    bool operator==(const DahdsrEnvelope&) const = default;
};

struct ArticulatorLfo
{
    bool enabled { false };
    float speedHz { 4.0f };
    float amount { 0.0f };
    float attackMs { 0.0f };
    bool tempoSync { false };

    bool operator==(const ArticulatorLfo&) const = default;
};

struct SamplerArticulator
{
    DahdsrEnvelope env;
    ArticulatorLfo lfo;

    bool operator==(const SamplerArticulator&) const = default;
};

struct SamplerInstrumentSettings
{
    SamplerArticulator pan;
    SamplerArticulator volume;
    SamplerArticulator modX;
    SamplerArticulator modY;
    SamplerArticulator pitch;

    bool filterEnabled { false };
    SamplerFilterType filterType { SamplerFilterType::lowPass };
    float filterCutoff { 1.0f };
    float filterResonance { 0.0f };

    bool operator==(const SamplerInstrumentSettings&) const = default;

    bool isActive() const noexcept
    {
        return filterEnabled
            || pan.env.enabled || pan.lfo.enabled
            || volume.env.enabled || volume.lfo.enabled
            || modX.env.enabled || modX.lfo.enabled
            || modY.env.enabled || modY.lfo.enabled
            || pitch.env.enabled || pitch.lfo.enabled;
    }
};

struct SamplerMiscSettings
{
    int cutGroup { 0 };
    int cutByGroup { 0 };
    int maxPolyphony { 0 };
    bool portamento { false };
    float slideTimeMs { 0.0f };
    int rootNote { 72 }; // C5 in Piano Roll

    bool operator==(const SamplerMiscSettings&) const = default;
};

struct SamplerSettings
{
    // Header wrapper pitch & pan law
    float pitchKnob { 0.0f };
    int pitchRangeSemitones { 2 };
    bool circularPan { false };

    // Content & Declicking
    bool keepOnDisk { false };
    bool loadRegions { true };
    bool autoResample { true };
    bool loadSliceMarkers { false };
    DeclickMode declickMode { DeclickMode::outOnlyNoBleeding };

    // Real-time Playback & Loops
    float startOffset { 0.0f };
    float loopStart { 0.0f };
    float loopEnd { 1.0f };
    bool useLoopPoints { false };
    bool pingPongLoop { false };

    // Time Stretching
    float stretchPitchCents { 0.0f };
    float stretchMul { 1.0f };
    double stretchTimeBeats { 0.0 };
    StretchMode stretchMode { StretchMode::resample };
    float formantShift { 0.0f };
    int stepLength { 16 };
    bool tempoSyncLoop { false };

    // Stage A Precomputed DSP
    PrecomputedTools tools;
    PrecomputedValve valve;

    // INS & MISC tabs
    SamplerInstrumentSettings instrument;
    SamplerMiscSettings misc;

    bool operator==(const SamplerSettings&) const = default;

    bool isDefault() const noexcept
    {
        return *this == SamplerSettings {};
    }

    bool hasPrecomputedFx() const noexcept
    {
        return !tools.isDefault() || !valve.isDefault();
    }

    bool hasOfflineStretch() const noexcept
    {
        const bool isOfflineMode = stretchMode == StretchMode::stretch
            || stretchMode == StretchMode::stretchPro
            || stretchMode == StretchMode::e3Generic
            || stretchMode == StretchMode::e3Mono
            || stretchMode == StretchMode::sliceStretch
            || stretchMode == StretchMode::sliceMap;
        if (!isOfflineMode)
            return false;
        return stretchTimeBeats > 0.0
            || std::abs(stretchMul - 1.0f) > 1.0e-4f
            || std::abs(stretchPitchCents) > 0.01f
            || (stretchMode == StretchMode::stretchPro && std::abs(formantShift) > 1.0e-4f);
    }

    bool usesRealtimeStretch() const noexcept
    {
        return keepOnDisk || stretchMode == StretchMode::resample;
    }

    bool hasInstrumentArticulation() const noexcept
    {
        return instrument.isActive();
    }
};
} // namespace musika::engine
