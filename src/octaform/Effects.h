// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"
#include "../engine/EffectParameters.h"
#include <array>
#include <cstdint>
#include <memory>

namespace musika::octaform
{
struct Stereo
{
    float left {};
    float right {};

    Stereo& operator+=(Stereo other) noexcept
    {
        left += other.left;
        right += other.right;
        return *this;
    }

    Stereo operator*(float gain) const noexcept
    {
        return { left * gain, right * gain };
    }
};

// Real-time master & drum-bus FX processor for OCTAFORM.
// All delay lines, chorus buffers, reverb tanks, and scratch state are pre-allocated in prepare().
// Zero heap allocations and zero locks occur in process(), processBlock(), or processDrumBusBlock().
class Effects
{
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void configure(const Patch& patch, double bpm) noexcept;

    // Dedicated stereo drum room early-reflections/reverb + parallel analog tape glue bus.
    // Applied to drum voices prior to summing into the main GM 11 kHz Cutout chain.
    void processDrumBusBlock(float* left, float* right, int frames, const DrumBusParams& drum) noexcept;
    void clearDrumRoom() noexcept;
    float drumRoomEnergy() const noexcept;

    // Serial master chain:
    //   GM 11 kHz Cutout Notch -> Analog Saturation -> Stereo Chorus
    //   -> Tempo Echo Delay -> Concert Hall Reverb -> Master Gain -> Soft Limiter.
    Stereo process(Stereo input, const Patch& patch) noexcept;
    void processBlock(float* left, float* right, int frames, const Patch& patch) noexcept;

    bool sounding() const noexcept { return remaining > 0; }
    float gainReduction() const noexcept { return lastGainReductionDb; } // dBFS <= 0.0f

private:
    struct Line
    {
        void preparePow2(int minSize);
        void clear() noexcept { cursor = valid = 0; }
        void zeroAndClear() noexcept;
        float readPow2(float lag) const noexcept;
        void pushPow2(float sample) noexcept;
        float readFixedInt(int lag) const noexcept
        {
            return data[static_cast<std::size_t>((cursor - lag) & mask)];
        }
        void pushFast(float sample) noexcept
        {
            data[static_cast<std::size_t>(cursor)] = sample;
            cursor = (cursor + 1) & mask;
        }

        std::unique_ptr<float[]> data;
        int capacity {};
        int mask {};
        int cursor {};
        int valid {};
    };

    struct BiquadState
    {
        engine::Biquad coefficients;
        std::array<double, 2> z1 {};
        std::array<double, 2> z2 {};

        void reset() noexcept
        {
            z1 = {};
            z2 = {};
        }

        Stereo process(Stereo input) noexcept;
    };

    void updateCutout(const Cutout11kParams& cutout) noexcept;
    void updateSatTone(float toneHz) noexcept;
    void updateSatDrive(float satDrive) noexcept;
    void updateLimiterThreshold(float threshDb) noexcept;
    void updateDrumGlue(float tapeGlue) noexcept;
    Stereo processSaturation(Stereo input, const FxParams& fx) noexcept;
    Stereo processChorus(Stereo input, const FxParams& fx) noexcept;
    Stereo processDelay(Stereo input, const FxParams& fx) noexcept;
    Stereo processReverb(Stereo input, const FxParams& fx) noexcept;
    Stereo processLimiter(Stereo input, const FxParams& fx) noexcept;

    float rate { 48000.0f };

    // Master filter states
    BiquadState cutoutFilter;
    BiquadState satToneFilter;
    Cutout11kParams previousCutout {};
    float previousSatToneHz { 0.0f };
    float cachedSatDrive { -1.0f };
    float cachedSatPre { 1.0f };
    float cachedSatNorm { 1.0f };
    float cachedSatMix { 0.0f };
    bool satWasActive { false };

    // Stereo Chorus state
    std::array<Line, 2> chorusLines;
    float chorusPhase { 0.0f };
    float chorusInc { 0.0f };
    float chorusBaseLag { 0.0f };
    float chorusDepthSamples { 0.0f };

    // Tempo Echo Delay state
    std::array<Line, 2> delayLines;
    float delayLagSamples { 0.0f };
    float delaySmoothLag { 0.0f };
    float delayLpAlpha { 0.42f };
    Stereo delayToneState {};

    // Concert Hall Reverb FDN / tank state
    std::array<Line, 4> hallDiffusers;
    std::array<Line, 4> hallTank;
    std::array<int, 4> hallDiffLagInt { 1, 1, 1, 1 };
    std::array<int, 4> hallTankLagInt { 1, 1, 1, 1 };
    std::array<float, 4> hallLag {};
    std::array<float, 4> hallGain {};
    std::array<float, 4> hallDampState {};
    float hallDampCoeff { 0.35f };

    // Drum Room & Tape Glue state
    std::array<Line, 2> drumRoomLines;
    std::array<float, 2> drumRoomDamp {};
    float drumGlueEnv { 0.0f };
    float drumDampAlpha { 0.42f };
    float drumEnvAttack { 0.02f };
    float drumEnvRelease { 0.0015f };
    float drumRoomTap1 { 0.0f };
    float drumRoomTap2 { 0.0f };
    float drumRoomTail { 0.0f };
    int drumRoomTap1LInt { 1 };
    int drumRoomTap1RInt { 1 };
    int drumRoomTap2LInt { 1 };
    int drumRoomTap2RInt { 1 };
    int drumRoomTailLInt { 1 };
    int drumRoomTailRInt { 1 };
    float cachedDrumGlue { -1.0f };
    float cachedDrumDrive { 1.0f };
    float cachedDrumInvTanhMakeup { 1.0f };

    // Soft Limiter state
    float limiterEnv { 1.0f };
    float lastGainReductionDb { 0.0f };
    float limAttack { 0.05f };
    float limRelease { 0.002f };
    float cachedLimThreshDb { -1000.0f };
    float cachedLimThreshold { 0.630957f };

    std::uint64_t previousRevision { 0 };
    double previousBpm { 0.0 };
    int remaining { 0 };
    int tailFrames { 0 };
};

// Analytic magnitude response (linear gain) of the GM 11 kHz Cutout notch filter.
// Useful for automated tests and UI spectrum curve overlays.
float cutoutMagnitude(const Cutout11kParams& params, float frequencyHz, double sampleRate) noexcept;
} // namespace musika::octaform
