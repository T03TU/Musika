// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"
#include "../engine/EffectParameters.h"

namespace musika::hexion
{
struct Stereo
{
    float left {}, right {};
    Stereo& operator+=(Stereo other) noexcept { left += other.left; right += other.right; return *this; }
    Stereo operator*(float gain) const noexcept { return { left * gain, right * gain }; }
};

class Effects
{
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void configure(const Patch&, double bpm) noexcept;
    Stereo process(Stereo direct, Stereo send, const Patch&) noexcept;
    void processBlock(float* outL, float* outR, const float* directL, const float* directR,
                      const float* fxL, const float* fxR, const float* master, int frames, const Patch&) noexcept;
    bool needsFxBus() const noexcept
    {
        return chorusOn || reverbOn || delayOn[0] || delayOn[1] || delayOn[2] || eqRoute == 1 || eqRoute == 3;
    }
    bool sounding() const noexcept { return remaining > 0; }

private:
    struct Line
    {
        void prepare(int size);
        void preparePow2(int minSize);
        void clear() noexcept { cursor = valid = 0; }
        float read(float lag) const noexcept;
        void push(float sample) noexcept;
        float readPow2(float lag) const noexcept;
        void pushPow2(float sample) noexcept;
        std::unique_ptr<float[]> data;
        int capacity {}, mask {}, cursor {}, valid {};
    };
    struct Delay
    {
        std::array<Line, 2> lines;
        Stereo tone {};
        float time {}, offset {}, alpha {};
    };
    struct Section
    {
        engine::Biquad coefficients;
        std::array<double, 2> a {}, b {};
        Stereo process(Stereo input) noexcept;
    };
    void clearReverb() noexcept;
    Stereo chorus(Stereo, const Patch&) noexcept;
    Stereo delays(Stereo, const Patch&) noexcept;
    Stereo reverb(Stereo, const Patch&) noexcept;
    static Stereo filterEq(Stereo, std::array<Section, 3>&) noexcept;

    float rate { 48000 }, chorusPhase {}, damping {}, highCut {}, lowCut {};
    float chorusLag {}, chorusDepth {}, chorusIncrement {}, preLag {};
    float chorusCos { 1.f }, chorusSin { 0.f }, chorusStepCos { 1.f }, chorusStepSin { 0.f };
    float chorusTapCos { 1.f }, chorusTapSin { 0.f }, chorusSpreadCos { 1.f }, chorusSpreadSin { 0.f };
    int chorusTaps { 4 };
    std::array<Line, 2> chorusLines, preDelay;
    std::array<Delay, 3> echo;
    std::array<Line, 4> diffusers, tank;
    std::array<float, 4> roomLag {}, roomGain {}, dampState {};
    Stereo roomLow {}, roomHigh {};
    std::array<Section, 3> directEq, returnEq;
    std::array<float, eq::count> previousEq {};
    uint64_t previousRevision {};
    double previousBpm {};
    int remaining {}, tailFrames {}, eqRoute {};
    bool chorusOn {}, reverbOn {};
    std::array<bool, 3> delayOn {};
};
}
