// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Engine.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace musika::octaform
{
namespace
{
constexpr float tau = 2.0f * std::numbers::pi_v<float>;
constexpr float pi = std::numbers::pi_v<float>;
constexpr int maxPartials = 32;
constexpr int cymbalPartials = 22;
constexpr int besselModes = 5;
constexpr int bodyBandCount = 7;
constexpr int defaultChunkCap = 1024;

constexpr std::array<float, besselModes> besselRatios { 1.00f, 1.59f, 2.14f, 2.30f, 2.65f };
constexpr std::array<float, 9> drawbarRatios { 0.5f, 1.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f };

// B20 bronze cymbal inharmonic modal ratios (22 partials)
constexpr std::array<float, cymbalPartials> b20Ratios {
    1.000f, 1.342f, 1.618f, 1.926f, 2.185f, 2.473f, 2.791f, 3.124f,
    3.488f, 3.861f, 4.247f, 4.692f, 5.118f, 5.584f, 6.071f, 6.593f,
    7.142f, 7.721f, 8.334f, 8.982f, 9.654f, 10.381f
};

// Fixed modal ratios for idiophones and tuned percussion
constexpr std::array<float, 6> marimbaRatios { 1.000f, 3.980f, 9.200f, 15.10f, 21.80f, 28.40f };
constexpr std::array<float, 6> xylophoneRatios { 1.000f, 3.000f, 6.020f, 9.850f, 14.30f, 19.60f };
constexpr std::array<float, 6> vibraRatios { 1.000f, 4.000f, 10.00f, 17.50f, 25.10f, 33.40f };
constexpr std::array<float, 6> bellRatios { 1.000f, 2.000f, 2.756f, 3.841f, 5.404f, 6.890f };
constexpr std::array<float, 6> timpaniRatios { 1.000f, 1.504f, 1.982f, 2.442f, 2.910f, 3.385f };
constexpr std::array<float, 6> steelDrumRatios { 1.000f, 2.000f, 3.000f, 4.040f, 5.180f, 6.320f };
constexpr std::array<float, 4> woodbarRatios { 1.000f, 2.756f, 5.404f, 8.933f };

// Precomputed ln(1) .. ln(32) for fast Fletcher Piano partial rolloff
constexpr std::array<float, maxPartials> logPartialIndex {
    0.0000000f, 0.6931472f, 1.0986123f, 1.3862944f, 1.6094379f, 1.7917595f, 1.9459101f, 2.0794415f,
    2.1972246f, 2.3025851f, 2.3978953f, 2.4849066f, 2.5649494f, 2.6390573f, 2.7080502f, 2.7725887f,
    2.8332133f, 2.8903718f, 2.9444390f, 2.9957323f, 3.0445224f, 3.0910425f, 3.1354942f, 3.1780538f,
    3.2188758f, 3.2580965f, 3.2958369f, 3.3322045f, 3.3672958f, 3.4011974f, 3.4339872f, 3.4657359f
};

inline float clampf(float x, float lo, float hi) noexcept
{
    return x < lo ? lo : (x > hi ? hi : x);
}

inline float sanitize(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

inline float softTanh(float x) noexcept
{
    if (x <= -4.97f) return -1.0f;
    if (x >= 4.97f) return 1.0f;
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return x * (945.0f + 105.0f * x2 + x4) / (945.0f + 420.0f * x2 + 15.0f * x4);
}

inline float nextNoise(std::uint32_t& rng) noexcept
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<float>(rng >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

inline float wrap01(float phase) noexcept
{
    phase -= std::floor(phase);
    return phase;
}

inline float advancePhase01(float phase, float inc) noexcept
{
    phase += inc;
    if (phase >= 1.0f)
    {
        phase -= 1.0f;
        if (phase >= 1.0f)
            phase -= std::floor(phase);
    }
    return phase;
}

// Fast smooth sine approximation for phase already in [0, 1) (max error < 0.001, zero CRT calls)
inline float fastSinUnit(float p) noexcept
{
    const float u = (p < 0.5f) ? (p * 2.0f) : (p * 2.0f - 1.0f);
    const float par = 4.0f * u * (1.0f - u);
    const float y = par * (0.775f + 0.225f * par);
    return p < 0.5f ? y : -y;
}

// Fast smooth sine approximation for arbitrary phase in cycles (max error < 0.001, zero CRT calls)
inline float fastSin01(float phase01) noexcept
{
    return fastSinUnit(wrap01(phase01));
}

// Pade [5/4] tangent approximation on [0, 0.43*pi] (max error ~0.001%, zero CRT calls)
inline float fastTan(float x) noexcept
{
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return x * (945.0f - 105.0f * x2 + x4) / (945.0f - 420.0f * x2 + 15.0f * x4);
}

// Fast 2^x for x in [0, 4] (max error < 0.07 cents, zero CRT calls)
inline float fastExp2Pos(float x) noexcept
{
    x = clampf(x, 0.0f, 4.0f);
    const int k = static_cast<int>(x);
    const float f = x - static_cast<float>(k);
    const float poly = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0111222f)));
    return static_cast<float>(1 << k) * poly;
}

inline float poleAlpha(float hz, float rate) noexcept
{
    const float fc = clampf(hz, 0.5f, 0.44f * rate);
    return 1.0f - std::exp(-tau * fc / rate);
}

inline float polyBlep(float t, float dt) noexcept
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

inline float panLeftGain(float pan) noexcept
{
    const float p = clampf(pan, -1.0f, 1.0f);
    return std::cos(0.25f * pi * (p + 1.0f));
}

inline float panRightGain(float pan) noexcept
{
    const float p = clampf(pan, -1.0f, 1.0f);
    return std::sin(0.25f * pi * (p + 1.0f));
}

inline float applySatMode(float x, float drive, SatMode mode) noexcept
{
    const float d = clampf(drive, 0.0f, 1.0f);
    if (mode == SatMode::clean || d <= 0.001f)
        return x;

    switch (mode)
    {
        case SatMode::clean:
            return x;
        case SatMode::tape:
        {
            const float g = 1.0f + 2.8f * d;
            return softTanh(x * g) / std::max(0.2f, softTanh(g));
        }
        case SatMode::tube:
        {
            const float g = 1.0f + 3.6f * d;
            const float shifted = x * g + 0.18f * d;
            const float bias = softTanh(0.18f * d);
            return (softTanh(shifted) - bias) / std::max(0.2f, softTanh(g));
        }
        case SatMode::clip:
        {
            const float g = 1.0f + 5.0f * d;
            return clampf(x * g, -1.0f, 1.0f);
        }
        case SatMode::fold:
        {
            const float g = 1.0f + 4.2f * d;
            return std::sin(x * g * 1.45f);
        }
    }
    return x;
}

// Compact 2-pole TPT SVF with cached filter coefficients
struct SvfFilter
{
    float lp { 0.0f };
    float bp { 0.0f };
    float ic1eq { 0.0f };
    float ic2eq { 0.0f };
    float lastCutoffHz { -1.0f };
    float lastQ { -1.0f };
    float cachedK { 1.414f };
    float cachedA1 { 0.0f };
    float cachedA2 { 0.0f };
    float cachedA3 { 0.0f };

    void reset() noexcept
    {
        lp = bp = ic1eq = ic2eq = 0.0f;
        lastCutoffHz = -1.0f;
        lastQ = -1.0f;
    }

    // TPT SVF low-pass / band-pass / high-pass
    void process(float x, float cutoffHz, float q, float sampleRate, float& outLp, float& outBp, float& outHp) noexcept
    {
        const float fc = clampf(cutoffHz, 20.0f, 0.43f * sampleRate);
        const float qq = clampf(q, 0.5f, 18.0f);
        const float fcDeadband = std::max(1.5f, lastCutoffHz * 0.008f);
        if (std::abs(fc - lastCutoffHz) > fcDeadband || std::abs(qq - lastQ) > 0.008f)
        {
            const float g = fastTan(pi * fc / sampleRate);
            cachedK = 1.0f / qq;
            cachedA1 = 1.0f / (1.0f + g * (g + cachedK));
            cachedA2 = g * cachedA1;
            cachedA3 = g * cachedA2;
            lastCutoffHz = fc;
            lastQ = qq;
        }

        const float v3 = x - ic2eq;
        const float v1 = cachedA1 * ic1eq + cachedA2 * v3;
        const float v2 = ic2eq + cachedA2 * ic1eq + cachedA3 * v3;
        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;

        outLp = sanitize(v2);
        outBp = sanitize(v1);
        outHp = sanitize(x - cachedK * v1 - v2);
        lp = outLp;
        bp = outBp;
    }
};

// Peaking biquad for violin/guitar 7-band wood body modal bank
struct PeakingFilter
{
    float b0 { 1.0f }, b1 { 0.0f }, b2 { 0.0f }, a1 { 0.0f }, a2 { 0.0f };
    float z1 { 0.0f }, z2 { 0.0f };

    void reset() noexcept { z1 = z2 = 0.0f; }

    void setPeaking(float freqHz, float q, float gainDb, float sampleRate) noexcept
    {
        const float fs = std::max(8000.0f, sampleRate);
        const float fc = clampf(freqHz, 30.0f, fs * 0.44f);
        const float qq = clampf(q, 0.5f, 16.0f);
        const float a = std::pow(10.0f, gainDb / 40.0f);
        const float w0 = tau * fc / fs;
        const float cosW = std::cos(w0);
        const float alpha = std::sin(w0) / (2.0f * qq);
        const float norm = 1.0f / (1.0f + alpha / a);

        b0 = (1.0f + alpha * a) * norm;
        b1 = (-2.0f * cosW) * norm;
        b2 = (1.0f - alpha * a) * norm;
        a1 = (-2.0f * cosW) * norm;
        a2 = (1.0f - alpha / a) * norm;
    }

    float process(float x) noexcept
    {
        const float out = b0 * x + z1;
        z1 = b1 * x - a1 * out + z2;
        z2 = b2 * x - a2 * out;
        return sanitize(out);
    }
};

// Dual-stage AHDSR envelope (Attack -> Hold before Decay -> Decay -> Sustain -> Release)
struct AhdsrState
{
    enum class Stage : std::uint8_t
    {
        idle = 0,
        attack,
        hold,
        decay,
        sustain,
        release
    };

    Stage stage { Stage::idle };
    float level { 0.0f };
    float stageTime { 0.0f };
    float releaseStartLevel { 0.0f };

    void trigger() noexcept
    {
        stage = Stage::attack;
        stageTime = 0.0f;
        level = 0.0f;
    }

    void noteOff() noexcept
    {
        if (stage != Stage::idle && stage != Stage::release)
        {
            stage = Stage::release;
            stageTime = 0.0f;
            releaseStartLevel = level;
        }
    }

    void reset() noexcept
    {
        stage = Stage::idle;
        level = 0.0f;
        stageTime = 0.0f;
        releaseStartLevel = 0.0f;
    }

    float next(const AhdsrParams& p, float dt, float decayCoeff, float releaseCoeff) noexcept
    {
        switch (stage)
        {
            case Stage::idle:
                level = 0.0f;
                return 0.0f;
            case Stage::attack:
            {
                const float a = std::max(0.002f, p.attackSec);
                stageTime += dt;
                if (stageTime >= a)
                {
                    level = 1.0f;
                    stage = (p.holdSec > 0.0005f) ? Stage::hold : Stage::decay;
                    stageTime = 0.0f;
                }
                else
                {
                    level = stageTime / a;
                }
                return level;
            }
            case Stage::hold:
            {
                level = 1.0f;
                stageTime += dt;
                if (stageTime >= p.holdSec)
                {
                    stage = Stage::decay;
                    stageTime = 0.0f;
                }
                return level;
            }
            case Stage::decay:
            {
                const float d = std::max(0.03f, p.decaySec);
                level += decayCoeff * (p.sustain - level);
                stageTime += dt;
                if (stageTime >= d * 1.4f || std::abs(level - p.sustain) < 0.0008f)
                {
                    level = p.sustain;
                    stage = Stage::sustain;
                }
                return level;
            }
            case Stage::sustain:
                level = p.sustain;
                return level;
            case Stage::release:
            {
                const float r = std::max(0.03f, p.releaseSec);
                level += releaseCoeff * (0.0f - level);
                stageTime += dt;
                if (level < 0.00015f || stageTime >= r * 1.8f)
                {
                    level = 0.0f;
                    stage = Stage::idle;
                }
                return level;
            }
        }
        return 0.0f;
    }

    bool active() const noexcept { return stage != Stage::idle; }
};

struct ModalBank
{
    int count { 0 };
    alignas(32) std::array<float, maxPartials> re {};
    alignas(32) std::array<float, maxPartials> im {};
    alignas(32) std::array<float, maxPartials> stepCos {};
    alignas(32) std::array<float, maxPartials> stepSin {};
    alignas(32) std::array<float, maxPartials> amp1 {};
    alignas(32) std::array<float, maxPartials> amp2 {};
    alignas(32) std::array<float, maxPartials> dec1 {};
    alignas(32) std::array<float, maxPartials> dec2 {};

    void clear() noexcept
    {
        count = 0;
        re.fill(0.0f);
        im.fill(0.0f);
        amp1.fill(0.0f);
        amp2.fill(0.0f);
    }

    void addModeRawPhase(int idx, float freqHz, float a1, float d1, float a2, float d2,
                         float re0, float im0, float sampleRate) noexcept
    {
        if (idx < 0 || idx >= maxPartials || freqHz <= 10.0f || freqHz >= 0.44f * sampleRate)
            return;
        const auto k = static_cast<std::size_t>(idx);
        const float w = tau * freqHz / sampleRate;
        stepCos[k] = std::cos(w);
        stepSin[k] = std::sin(w);
        re[k] = re0;
        im[k] = im0;
        amp1[k] = a1;
        amp2[k] = a2;
        dec1[k] = std::exp(-1.0f / std::max(1.0f, d1 * sampleRate));
        dec2[k] = std::exp(-1.0f / std::max(1.0f, d2 * sampleRate));
        count = std::max(count, idx + 1);
    }

    void addMode(int idx, float freqHz, float a1, float d1, float a2, float d2, float phaseRad, float sampleRate) noexcept
    {
        addModeRawPhase(idx, freqHz, a1, d1, a2, d2, std::cos(phaseRad), std::sin(phaseRad), sampleRate);
    }

    // Prune dead modes and renormalize complex phasors once per chunk so step() is branchless & SIMD-friendly.
    void prepareChunk() noexcept
    {
        int i = 0;
        while (i < count)
        {
            const auto k = static_cast<std::size_t>(i);
            if (amp1[k] + amp2[k] < 1e-5f)
            {
                --count;
                if (i < count)
                {
                    const auto last = static_cast<std::size_t>(count);
                    re[k] = re[last];
                    im[k] = im[last];
                    stepCos[k] = stepCos[last];
                    stepSin[k] = stepSin[last];
                    amp1[k] = amp1[last];
                    amp2[k] = amp2[last];
                    dec1[k] = dec1[last];
                    dec2[k] = dec2[last];
                }
                continue;
            }
            const float r = re[k];
            const float m = im[k];
            const float magSq = r * r + m * m;
            if (magSq > 1e-8f)
            {
                const float inv = 0.5f * (3.0f - magSq);
                re[k] = r * inv;
                im[k] = m * inv;
            }
            ++i;
        }
    }

    float step() noexcept
    {
        float sum = 0.0f;
        const int n = count;
        float* __restrict rArr = re.data();
        float* __restrict mArr = im.data();
        const float* __restrict cArr = stepCos.data();
        const float* __restrict sArr = stepSin.data();
        float* __restrict a1Arr = amp1.data();
        float* __restrict a2Arr = amp2.data();
        const float* __restrict d1Arr = dec1.data();
        const float* __restrict d2Arr = dec2.data();

        for (int i = 0; i < n; ++i)
        {
            const float r = rArr[i];
            const float m = mArr[i];
            const float nr = r * cArr[i] - m * sArr[i];
            const float nm = r * sArr[i] + m * cArr[i];
            rArr[i] = nr;
            mArr[i] = nm;
            const float a1 = a1Arr[i];
            const float a2 = a2Arr[i];
            sum += nm * (a1 + a2);
            a1Arr[i] = a1 * d1Arr[i];
            a2Arr[i] = a2 * d2Arr[i];
        }
        return sum;
    }
};

struct MelodicVoice
{
    bool active { false };
    std::uint32_t id { 0 };
    std::uint8_t colorGroup { 0 };
    std::uint64_t birthOrder { 0 };
    bool sustainHeld { false };
    int program { 1 };
    SynthModel model { SynthModel::fletcherPiano };
    float velocity { 0.8f };
    float pan { 0.0f };
    float panGainL { 0.70710678f };
    float panGainR { 0.70710678f };
    float basePitch { 60.0f };
    float currentPitch { 60.0f };
    float targetPitch { 60.0f };
    float cachedHz { 261.63f };
    float slideRate { 0.0f };
    bool sliding { false };
    float ageSec { 0.0f };
    float releaseAgeSec { 0.0f };
    int silentFrames { 0 };
    float modX { 0.5f };
    float modY { 0.5f };

    // 4 ms stereo de-click steal tail
    float stealFadeL { 0.0f };
    float stealFadeR { 0.0f };
    float stealStep { 0.0f };
    float lastSampleL { 0.0f };
    float lastSampleR { 0.0f };

    AhdsrState volEnv;
    AhdsrState fltEnv;
    SvfFilter svf;
    ModalBank partials;
    std::array<PeakingFilter, bodyBandCount> bodyBands {};
    std::array<float, 5> oscPhase {};
    std::array<float, 4> auxState {};
    float keybedThumpPhase { 0.0f };
    float keybedThumpLeft { 0.0f };
    float keybedLenInv { 0.0f };
    float keybedFreq { 95.0f };

    // Dual-polarization Thiran waveguide pointers into contiguous State::wgPool
    float* wgVData { nullptr };
    float* wgHData { nullptr };
    int wgLineSize { 0 };
    int wgMask { 0 };
    int wgCursor { 0 };
    int wgIntDelay { 4 };
    float wgEta { 0.0f };
    float wgLpV { 0.0f };
    float wgLpH { 0.0f };
    float apV_x1 { 0.0f }, apV_y1 { 0.0f };
    float apH_x1 { 0.0f }, apH_y1 { 0.0f };
    float wgDamp { 0.994f };

    std::uint32_t rng { 0x12345678u };

    void updateWaveguideTuning(float fs) noexcept
    {
        const float exactDelay = clampf(fs / cachedHz - 0.5f, 2.5f, static_cast<float>(wgMask - 4));
        int intDelay = static_cast<int>(std::floor(exactDelay));
        float frac = exactDelay - static_cast<float>(intDelay);
        if (frac < 0.5f)
        {
            --intDelay;
            frac += 1.0f;
        }
        wgIntDelay = intDelay;
        wgEta = (1.0f - frac) / (1.0f + frac);
    }

    void clearState() noexcept
    {
        active = false;
        sustainHeld = false;
        sliding = false;
        ageSec = 0.0f;
        releaseAgeSec = 0.0f;
        silentFrames = 0;
        stealFadeL = stealFadeR = 0.0f;
        lastSampleL = lastSampleR = 0.0f;
        volEnv.reset();
        fltEnv.reset();
        svf.reset();
        partials.clear();
        for (auto& b : bodyBands)
            b.reset();
        oscPhase.fill(0.0f);
        auxState.fill(0.0f);
        keybedThumpPhase = 0.0f;
        keybedThumpLeft = 0.0f;
        wgCursor = 0;
        wgLpV = wgLpH = 0.0f;
        apV_x1 = apV_y1 = apH_x1 = apH_y1 = 0.0f;
    }

    void bindWaveguide(float* vPtr, float* hPtr, int sizePow2) noexcept
    {
        wgVData = vPtr;
        wgHData = hPtr;
        wgLineSize = sizePow2;
        wgMask = sizePow2 - 1;
    }
};

struct DrumVoice
{
    bool active { false };
    std::uint32_t id { 0 };
    std::uint64_t birthOrder { 0 };
    int note { 36 };
    ChokeGroup chokeGroup { ChokeGroup::none };
    bool choking { false };
    float chokeGain { 1.0f };
    float velocity { 0.8f };
    float pan { 0.0f };
    float panGainL { 0.70710678f };
    float panGainR { 0.70710678f };
    float ageSec { 0.0f };
    float maxDurationSec { 1.0f };
    float tailFadeStartSec { 0.985f };
    float onsetRamp { 0.0f };
    float wireRamp { 0.0f };
    int silentFrames { 0 };
    DrumKitStyle style { DrumKitStyle::acoustic };

    // 4 ms stereo de-click steal tail
    float stealFadeL { 0.0f };
    float stealFadeR { 0.0f };
    float stealStep { 0.0f };
    float lastSampleL { 0.0f };
    float lastSampleR { 0.0f };

    // Bessel / modal / B20 bronze state
    int besselActiveModes { 0 };
    std::array<float, besselModes> bPhase {};
    std::array<float, besselModes> bAmp {};
    std::array<float, besselModes> bDec {};
    float baseFreq { 100.0f };
    float pitchDropSt { 0.0f };
    float pitchDropRate { 25.0f };
    float pitchDropEnv { 0.0f };
    float pitchDropDec { 1.0f };
    float wireDelaySec { 0.0f };
    float wireEnv { 0.0f };
    float noiseEnv { 0.0f };
    float bodyPhase { 0.0f };
    float bodyPhase2 { 0.0f };
    float env1 { 0.0f };
    float env2 { 0.0f };
    float dec1 { 0.99f };
    float dec2 { 0.99f };

    // 22-partial B20 bronze cymbal bank
    bool isMetal { false };
    int metalCount { 0 };
    alignas(32) std::array<float, cymbalPartials> mRe {};
    alignas(32) std::array<float, cymbalPartials> mIm {};
    alignas(32) std::array<float, cymbalPartials> mCos {};
    alignas(32) std::array<float, cymbalPartials> mSin {};
    alignas(32) std::array<float, cymbalPartials> mAmp {};
    alignas(32) std::array<float, cymbalPartials> mDec {};

    SvfFilter svf1;
    SvfFilter svf2;
    std::uint32_t rng { 0x9E3779B9u };

    void clearState() noexcept
    {
        active = false;
        choking = false;
        chokeGain = 1.0f;
        ageSec = 0.0f;
        maxDurationSec = 1.0f;
        tailFadeStartSec = 0.985f;
        onsetRamp = 0.0f;
        wireRamp = 0.0f;
        silentFrames = 0;
        stealFadeL = stealFadeR = 0.0f;
        lastSampleL = lastSampleR = 0.0f;
        besselActiveModes = 0;
        isMetal = false;
        metalCount = 0;
        baseFreq = 100.0f;
        pitchDropSt = 0.0f;
        pitchDropRate = 25.0f;
        pitchDropEnv = 0.0f;
        pitchDropDec = 1.0f;
        wireDelaySec = 0.0f;
        wireEnv = 0.0f;
        noiseEnv = 0.0f;
        bodyPhase = 0.0f;
        bodyPhase2 = 0.0f;
        env1 = 0.0f;
        env2 = 0.0f;
        dec1 = 0.99f;
        dec2 = 0.99f;
        bPhase.fill(0.0f);
        bAmp.fill(0.0f);
        bDec.fill(0.99f);
        mRe.fill(0.0f);
        mIm.fill(0.0f);
        mAmp.fill(0.0f);
        svf1.reset();
        svf2.reset();
    }
};

struct Sub808Voice
{
    bool active { false };
    std::uint32_t id { 0 };
    float velocity { 0.9f };
    float currentHz { 43.65f };
    float targetHz { 43.65f };
    float glideAlpha { 0.01f };
    float pitchEnv { 0.0f };
    float pitchEnvDec { 0.999f };
    float ampEnv { 0.0f };
    float ampEnvDec { 0.9999f };
    bool releasing { false };
    float releaseDec { 0.999f };
    float clickEnv { 0.0f };
    float clickDec { 0.98f };
    float attackRamp { 0.0f };
    float phase { 0.0f };
    float modPhase { 0.0f };
    float fmEnv { 1.0f };
    float fmEnvDec { 0.9999f };
    float ageSec { 0.0f };

    // 4 ms mono cut-itself de-click tail
    float cutTail { 0.0f };
    float cutDec { 0.99f };
    float lastSample { 0.0f };

    // 90 Hz parallel sub-safe crossover (1-pole/2-pole complementary)
    float xoverLp1 { 0.0f };
    float xoverLp2 { 0.0f };
    SvfFilter toneFilter;
    std::uint32_t rng { 0xA5A5A5A5u };

    void clearState() noexcept
    {
        active = false;
        releasing = false;
        pitchEnv = 0.0f;
        ampEnv = 0.0f;
        clickEnv = 0.0f;
        attackRamp = 0.0f;
        phase = modPhase = 0.0f;
        fmEnv = 1.0f;
        ageSec = 0.0f;
        cutTail = 0.0f;
        lastSample = 0.0f;
        xoverLp1 = xoverLp2 = 0.0f;
        toneFilter.reset();
    }
};

void configureBodyBands(std::array<PeakingFilter, bodyBandCount>& bands, int program, float fs) noexcept
{
    // Measured wood-body modal centers (A0, B1-, B1+, air/transition, bridge hill, upper body)
    float scale = 1.0f;
    if (program == 42) scale = 0.78f;      // Viola
    else if (program == 43) scale = 0.50f; // Cello
    else if (program == 44) scale = 0.30f; // Contrabass
    else if (program == 111) scale = 1.05f; // Fiddle

    const std::array<float, bodyBandCount> freqs {
        278.0f * scale, 430.0f * scale, 530.0f * scale, 820.0f * scale,
        1250.0f * scale, 2450.0f * std::min(1.1f, scale + 0.15f), 4200.0f * std::min(1.1f, scale + 0.20f)
    };
    const std::array<float, bodyBandCount> qs { 6.0f, 5.5f, 5.0f, 3.8f, 3.2f, 2.2f, 2.0f };
    const std::array<float, bodyBandCount> gains { 4.2f, 3.2f, 4.0f, -1.8f, 1.8f, 3.8f, -1.5f };

    for (std::size_t i = 0; i < bodyBandCount; ++i)
        bands[i].setPeaking(freqs[i], qs[i], gains[i], fs);
}
} // namespace

float Engine::midiToHz(float midiNote) noexcept
{
    return 440.0f * std::exp2((midiNote - 69.0f) / 12.0f);
}

struct Engine::State
{
    bool prepared { false };
    float fs { 48000.0f };
    float dt { 1.0f / 48000.0f };
    int chunkCap { defaultChunkCap };
    std::uint64_t birthCounter { 1 };
    float lastMelodicPitch { 60.0f };
    bool prevSustainPedal { false };
    float peakDecayL { 0.0f };
    float peakDecayR { 0.0f };
    float chokeDecayCoeff { 0.99f };
    float xover90Alpha { 0.01f };
    float stealDecayCoeff { 0.98f };
    float brassScoopDec { 0.999f };
    float drumOnsetStep { 0.04f };
    int drumBusTailFrames { 0 };

    Effects effects;
    ScopeRingBuffer scopeRing;
    EngineTelemetry telemetryData;

    std::array<MelodicVoice, maxMelodicVoices> melodic;
    std::array<DrumVoice, maxDrumVoices> drums;
    Sub808Voice sub808;
    std::array<std::uint16_t, maxNoteEventsPerBlock> noteOrder {};

    // Single contiguous waveguide arena (32 voices x 2 polarizations)
    std::vector<float> wgPool;
    std::vector<float> melodicL, melodicR;
    std::vector<float> drumL, drumR;
    std::vector<float> subL, subR;

    void prepare(double sampleRate, int maxBlockSize)
    {
        fs = static_cast<float>(std::clamp(sampleRate, 8000.0, 384000.0));
        dt = 1.0f / fs;
        chokeDecayCoeff = std::exp(-4.5f * dt / 0.014f);
        xover90Alpha = poleAlpha(90.0f, fs);
        stealDecayCoeff = std::exp(-5.0f / std::max(1.0f, 0.004f * fs));
        brassScoopDec = std::exp(-dt / 0.025f);
        drumOnsetStep = dt / 0.0005f;
        sub808.fmEnvDec = std::exp(-2.2f * dt);
        chunkCap = std::clamp(maxBlockSize, 64, 1024);

        // Single contiguous waveguide pool sized down to 24 Hz (G0, below A0=27.5 Hz):
        // 2048 floats/line @ 48 kHz = 512 KB total (half the prior 1.0 MB, 1 alloc vs 64).
        const int wgSize = static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::ceil(fs / 24.0f) + 16)));
        wgPool.assign(static_cast<std::size_t>(maxMelodicVoices) * 2u * static_cast<std::size_t>(wgSize), 0.0f);
        for (std::size_t i = 0; i < melodic.size(); ++i)
        {
            float* vPtr = wgPool.data() + (i * 2u) * static_cast<std::size_t>(wgSize);
            float* hPtr = vPtr + static_cast<std::size_t>(wgSize);
            melodic[i].bindWaveguide(vPtr, hPtr, wgSize);
            melodic[i].rng = 0x13579BDFu ^ static_cast<std::uint32_t>(i * 2654435761u + 17u);
        }
        for (std::size_t i = 0; i < drums.size(); ++i)
            drums[i].rng = 0x2468ACE1u ^ static_cast<std::uint32_t>(i * 2246822519u + 31u);

        melodicL.assign(static_cast<std::size_t>(chunkCap), 0.0f);
        melodicR.assign(static_cast<std::size_t>(chunkCap), 0.0f);
        drumL.assign(static_cast<std::size_t>(chunkCap), 0.0f);
        drumR.assign(static_cast<std::size_t>(chunkCap), 0.0f);
        subL.assign(static_cast<std::size_t>(chunkCap), 0.0f);
        subR.assign(static_cast<std::size_t>(chunkCap), 0.0f);

        effects.prepare(fs);
        reset();
        prepared = true;
    }

    void reset() noexcept
    {
        for (auto& v : melodic)
            v.clearState();
        for (auto& d : drums)
            d.clearState();
        sub808.clearState();
        effects.reset();
        scopeRing.clear();
        prevSustainPedal = false;
        peakDecayL = peakDecayR = 0.0f;
        drumBusTailFrames = 0;
        telemetryData.activeMelodicVoices.store(0, std::memory_order_relaxed);
        telemetryData.activeDrumVoices.store(0, std::memory_order_relaxed);
        telemetryData.active808.store(false, std::memory_order_relaxed);
        telemetryData.peakLeft.store(0.0f, std::memory_order_relaxed);
        telemetryData.peakRight.store(0.0f, std::memory_order_relaxed);
        telemetryData.lastChokeGroup.store(0, std::memory_order_relaxed);
        telemetryData.limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
    }

    bool anyActiveVoice() const noexcept
    {
        if (sub808.active || std::abs(sub808.cutTail) > 1e-5f)
            return true;
        for (const auto& v : melodic)
            if (v.active || std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f)
                return true;
        for (const auto& d : drums)
            if (d.active || std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                return true;
        return false;
    }

    void releaseSustainedVoices() noexcept
    {
        for (auto& v : melodic)
        {
            if (v.active && v.sustainHeld)
            {
                v.sustainHeld = false;
                v.volEnv.noteOff();
                v.fltEnv.noteOff();
                v.releaseAgeSec = 0.0f;
            }
        }
    }

    MelodicVoice& allocateMelodicVoice() noexcept
    {
        // 1. Free slot
        for (auto& v : melodic)
            if (!v.active && std::abs(v.stealFadeL) <= 1e-5f && std::abs(v.stealFadeR) <= 1e-5f)
                return v;

        // 2. Oldest releasing voice
        MelodicVoice* candidate = nullptr;
        for (auto& v : melodic)
        {
            if (v.volEnv.stage == AhdsrState::Stage::release)
            {
                if (!candidate || v.birthOrder < candidate->birthOrder)
                    candidate = &v;
            }
        }

        // 3. Oldest held voice
        if (!candidate)
        {
            candidate = &melodic[0];
            for (auto& v : melodic)
                if (v.birthOrder < candidate->birthOrder)
                    candidate = &v;
        }

        // 4 ms stereo de-click fade from previous output sample
        candidate->stealFadeL = candidate->lastSampleL;
        candidate->stealFadeR = candidate->lastSampleR;
        candidate->stealStep = stealDecayCoeff;
        return *candidate;
    }

    DrumVoice& allocateDrumVoice() noexcept
    {
        for (auto& d : drums)
            if (!d.active && std::abs(d.stealFadeL) <= 1e-5f && std::abs(d.stealFadeR) <= 1e-5f)
                return d;

        DrumVoice* candidate = &drums[0];
        for (auto& d : drums)
        {
            if (d.choking && (!candidate->choking || d.chokeGain < candidate->chokeGain))
                candidate = &d;
            else if (!candidate->choking && d.birthOrder < candidate->birthOrder)
                candidate = &d;
        }

        // 4 ms stereo de-click fade from previous output sample
        candidate->stealFadeL = candidate->lastSampleL;
        candidate->stealFadeR = candidate->lastSampleR;
        candidate->stealStep = stealDecayCoeff;
        return *candidate;
    }

    void triggerMelodicNote(const NoteEvent& ev, const Patch& patch) noexcept
    {
        const float notePitch = static_cast<float>(ev.pitch) + ev.finePitchSemi;

        // Handle per-color-group slide note: glide active voices in matching colorGroup
        if (ev.isSlide)
        {
            bool glided = false;
            const float durSec = std::max(0.005f, static_cast<float>(ev.slideDurationSec));
            for (auto& v : melodic)
            {
                if (v.active && v.colorGroup == ev.colorGroup && v.volEnv.stage != AhdsrState::Stage::release)
                {
                    v.targetPitch = notePitch;
                    v.slideRate = 1.0f - std::exp(-4.0f * dt / durSec);
                    v.sliding = true;
                    glided = true;
                }
            }
            if (glided)
            {
                lastMelodicPitch = notePitch;
                return;
            }
            if (ev.velocity <= 0.0f)
                return;
        }

        auto& v = allocateMelodicVoice();
        const float carriedStealL = v.stealFadeL;
        const float carriedStealR = v.stealFadeR;
        const float carriedStep = v.stealStep;
        const auto savedRng = v.rng;
        v.clearState();
        v.rng = savedRng;
        v.stealFadeL = carriedStealL;
        v.stealFadeR = carriedStealR;
        v.stealStep = carriedStep > 0.0f ? carriedStep : stealDecayCoeff;

        const auto& prog = gmProgram(patch.program);
        v.active = true;
        v.id = ev.id;
        v.colorGroup = ev.colorGroup;
        v.birthOrder = ++birthCounter;
        v.program = prog.program;
        v.model = prog.model;
        v.velocity = clampf(ev.velocity, 0.01f, 1.0f);
        v.pan = clampf(ev.pan, -1.0f, 1.0f);
        v.panGainL = panLeftGain(v.pan);
        v.panGainR = panRightGain(v.pan);
        v.modX = clampf(ev.modX, 0.0f, 1.0f);
        v.modY = clampf(ev.modY, 0.0f, 1.0f);
        v.basePitch = notePitch;
        v.targetPitch = notePitch;
        if (ev.isPortamento)
        {
            v.currentPitch = ev.portaFromPitch;
            const float durSec = std::max(0.01f, static_cast<float>(ev.slideDurationSec));
            v.slideRate = 1.0f - std::exp(-4.0f * dt / durSec);
            v.sliding = true;
        }
        else
        {
            v.currentPitch = notePitch;
            v.sliding = false;
        }
        lastMelodicPitch = notePitch;

        v.volEnv.trigger();
        v.fltEnv.trigger();

        v.cachedHz = clampf(midiToHz(v.currentPitch), 18.0f, 0.42f * fs);
        const float f0 = v.cachedHz;
        const float bright = patch.macros[0];
        const float macro1 = patch.macros[1];
        const float macro2 = patch.macros[2];

        switch (v.model)
        {
            case SynthModel::fletcherPiano:
            {
                // Stiff string inharmonicity B grows with pitch & shorter strings
                const float B = (v.program == 4) ? 0.00055f
                              : (v.program == 5 || v.program == 6) ? 0.00004f
                              : clampf(0.00008f * std::pow(f0 / 261.63f, 1.35f), 0.00002f, 0.0025f);
                const float hammerHardness = 0.35f + 0.65f * v.velocity * (0.4f + 0.8f * bright);
                const int pCount = std::min(maxPartials, std::max(1, static_cast<int>(0.42f * fs / f0)));
                const float detuneCents = (v.program == 4) ? (3.5f + 6.0f * macro2) : (0.6f + 1.8f * macro2);
                const float detuneRatio = std::exp2(detuneCents / 1200.0f);
                const float rollExp = -(1.15f + 1.35f * (1.0f - hammerHardness));
                const float velScale = 0.28f + 0.72f * v.velocity;
                const float pitchDecayScale = std::pow(261.63f / std::max(55.0f, f0), 0.55f);
                const float decayBase = 0.65f * pitchDecayScale * (0.5f + patch.macros[5]);
                const bool isEp = (v.program == 5 || v.program == 6);
                const bool isBrightPiano = (v.program == 2);

                for (int n = 1; n <= pCount; ++n)
                {
                    const float nf = static_cast<float>(n);
                    const float fn = nf * f0 * std::sqrt(1.0f + B * nf * nf);
                    if (fn >= 0.43f * fs)
                        break;

                    const float roll = (n == 1) ? 1.0f : std::exp(rollExp * logPartialIndex[static_cast<std::size_t>(n - 1)]);
                    const float epTilt = isEp ? (n <= 4 ? 1.25f : 0.45f) : 1.0f;
                    const float brightTilt = isBrightPiano ? (1.0f + 0.08f * nf) : 1.0f;
                    const float amp = (roll * epTilt * brightTilt) * velScale;

                    // Weinreich dual-decay: fast Prompt + ~3.8x slower Aftersound
                    const float promptSec = clampf(decayBase / (1.0f + 0.22f * nf), 0.08f, 4.0f);
                    const float afterSec = promptSec * 3.8f;

                    // Small-angle Taylor for phaseJitter in [-0.25, +0.25] rad (error < 1e-6, zero CRT cos/sin)
                    const float pj = nextNoise(v.rng) * 0.25f;
                    const float pj2 = pj * pj;
                    const float re0 = 1.0f - 0.5f * pj2 + (1.0f / 24.0f) * pj2 * pj2;
                    const float im0 = pj * (1.0f - (1.0f / 6.0f) * pj2);
                    const float unisonFactor = (n % 3 == 0 && v.program != 5) ? detuneRatio : 1.0f;
                    v.partials.addModeRawPhase(n - 1, fn * unisonFactor, amp * 0.72f, promptSec,
                                               amp * 0.28f, afterSec, re0, im0, fs);
                }
                v.keybedThumpLeft = 0.018f * fs;
                v.keybedLenInv = 1.0f / std::max(1.0f, v.keybedThumpLeft);
                v.keybedThumpPhase = 0.0f;
                v.keybedFreq = clampf(65.0f + 0.2f * f0, 65.0f, 150.0f);
                break;
            }
            case SynthModel::thiranWaveguide:
            case SynthModel::worldWaveguide:
            case SynthModel::waveguideBass:
            {
                const float minWgHz = fs / static_cast<float>(std::max(16, v.wgMask - 8));
                const float wgF0 = std::max(f0, minWgHz);
                const int period = std::clamp(static_cast<int>(std::floor(fs / wgF0)), 4, v.wgMask - 8);
                const int clearLen = std::min(v.wgLineSize, period + 4);
                for (int i = 0; i < clearLen; ++i)
                {
                    const auto idx = (v.wgCursor - i) & v.wgMask;
                    v.wgVData[idx] = 0.0f;
                    v.wgHData[idx] = 0.0f;
                }
                // Smoothed triangular pluck displacement at ratio beta
                float beta = 0.22f;
                if (v.program == 7) beta = 0.14f;       // Harpsichord
                else if (v.program == 8) beta = 0.18f;  // Clavi
                else if (v.program == 25) beta = 0.27f; // Nylon guitar
                else if (v.program == 29) beta = 0.35f; // Muted guitar
                else if (v.program == 46) beta = 0.32f; // Pizzicato
                else if (v.program == 47) beta = 0.42f; // Harp
                else if (v.program == 105) beta = 0.16f; // Sitar
                else if (v.program == 106) beta = 0.19f; // Banjo
                beta = clampf(beta + (0.5f - bright) * 0.16f, 0.08f, 0.48f);

                const int peakPos = std::max(1, std::min(period - 2, static_cast<int>(beta * static_cast<float>(period))));
                const float pluckGain = 0.55f + 0.45f * v.velocity;
                for (int i = 0; i < period; ++i)
                {
                    float tri = (i < peakPos)
                        ? static_cast<float>(i) / static_cast<float>(peakPos)
                        : static_cast<float>(period - i) / static_cast<float>(std::max(1, period - peakPos));
                    // Blend subtle noise transient for realistic plectrum/finger noise
                    const float excit = (tri * 0.85f + 0.15f * nextNoise(v.rng) * (0.4f + macro1 * 0.6f)) * pluckGain;
                    const int idx = (v.wgCursor - i) & v.wgMask;
                    v.wgVData[idx] = excit;
                    v.wgHData[idx] = excit * 0.72f + 0.14f * nextNoise(v.rng);
                }
                v.wgDamp = (v.program == 29 || v.program == 46) ? 0.968f
                         : (v.program == 33 || v.program == 34 || v.program == 35 || v.program == 36) ? 0.992f
                         : (v.program == 47 || v.program == 105) ? 0.9965f
                         : 0.9945f;
                // Only bodyBands[0] is used by waveguide rendering; avoid configuring 6 unused filters
                v.bodyBands[0].setPeaking(278.0f, 6.0f, 4.2f, fs);
                v.updateWaveguideTuning(fs);
                break;
            }
            case SynthModel::helmholtzBowed:
            case SynthModel::multiVoiceEnsemble:
            {
                configureBodyBands(v.bodyBands, v.program, fs);
                for (std::size_t i = 0; i < v.oscPhase.size(); ++i)
                    v.oscPhase[i] = static_cast<float>(i) * 0.19f + 0.05f * nextNoise(v.rng);
                break;
            }
            case SynthModel::modalIdiophone:
            case SynthModel::tunedMembraneBar:
            {
                const std::array<float, 6>* ratios = &marimbaRatios;
                int modeCount = 6;
                float baseDecay = 0.95f;
                switch (v.program)
                {
                    case 9:  ratios = &bellRatios; baseDecay = 1.10f; break;      // Celesta
                    case 10: ratios = &vibraRatios; baseDecay = 1.45f; break;     // Glockenspiel
                    case 11: ratios = &bellRatios; baseDecay = 1.35f; break;      // Music Box
                    case 12: ratios = &vibraRatios; baseDecay = 1.85f; break;     // Vibraphone
                    case 13: ratios = &marimbaRatios; baseDecay = 0.72f; break;   // Marimba
                    case 14: ratios = &xylophoneRatios; baseDecay = 0.42f; break; // Xylophone
                    case 15: ratios = &bellRatios; baseDecay = 2.60f; break;      // Tubular Bells
                    case 16: ratios = &steelDrumRatios; baseDecay = 1.40f; break; // Dulcimer
                    case 48: ratios = &timpaniRatios; baseDecay = 1.55f; break;   // Timpani
                    case 109: ratios = &marimbaRatios; baseDecay = 0.85f; break;  // Kalimba
                    case 113: ratios = &bellRatios; baseDecay = 1.65f; break;     // Tinkle Bell
                    case 114: ratios = &bellRatios; baseDecay = 0.55f; break;     // Agogo
                    case 115: ratios = &steelDrumRatios; baseDecay = 0.95f; break;// Steel Drums
                    case 116: ratios = &bellRatios; modeCount = 4; baseDecay = 0.16f; break; // Woodblock
                    case 117: ratios = &timpaniRatios; baseDecay = 1.10f; break;  // Taiko Drum
                    case 118: ratios = &timpaniRatios; baseDecay = 0.68f; break;  // Melodic Tom
                    case 119: ratios = &timpaniRatios; baseDecay = 0.48f; break;  // Synth Drum
                    default: ratios = &bellRatios; baseDecay = 1.40f; break;
                }
                const float decScale = 0.45f + 1.15f * macro2;
                for (int i = 0; i < modeCount; ++i)
                {
                    const float mf = f0 * (*ratios)[static_cast<std::size_t>(i)];
                    if (mf >= 0.43f * fs)
                        break;
                    const float a = (0.85f / (1.0f + 0.55f * static_cast<float>(i))) * v.velocity;
                    const float d = baseDecay * decScale / (1.0f + 0.65f * static_cast<float>(i));
                    v.partials.addMode(i, mf, a, d, 0.0f, d, 0.0f, fs);
                }
                break;
            }
            case SynthModel::lipReedBrass:
            {
                v.auxState[0] = 1.0f; // 1-pole pitch-scoop envelope
                v.oscPhase[0] = 0.0f;
                break;
            }
            default:
            {
                for (std::size_t i = 0; i < v.oscPhase.size(); ++i)
                    v.oscPhase[i] = (i == 0) ? 0.0f : static_cast<float>(i) * 0.17f;
                break;
            }
        }
    }

    float renderMelodicSample(MelodicVoice& v, const Patch& patch,
                              float volDecCoeff, float volRelCoeff,
                              float fltDecCoeff, float fltRelCoeff) noexcept
    {
        if (v.sliding)
        {
            v.currentPitch += v.slideRate * (v.targetPitch - v.currentPitch);
            if (std::abs(v.targetPitch - v.currentPitch) < 0.002f)
            {
                v.currentPitch = v.targetPitch;
                v.sliding = false;
            }
            v.cachedHz = clampf(midiToHz(v.currentPitch), 18.0f, 0.42f * fs);
            if (v.model == SynthModel::thiranWaveguide
                || v.model == SynthModel::worldWaveguide
                || v.model == SynthModel::waveguideBass)
            {
                v.updateWaveguideTuning(fs);
            }
        }

        const float env = v.volEnv.next(patch.volEnv, dt, volDecCoeff, volRelCoeff);
        const float fenv = v.fltEnv.next(patch.fltEnv, dt, fltDecCoeff, fltRelCoeff);
        v.ageSec += dt;
        if (v.volEnv.stage == AhdsrState::Stage::release)
            v.releaseAgeSec += dt;

        const float f0 = v.cachedHz;
        const float m0 = patch.macros[0];
        const float m1 = patch.macros[1];
        const float m2 = patch.macros[2];
        const float m4 = patch.macros[4];
        const float m5 = patch.macros[5];

        float sig = 0.0f;

        switch (v.model)
        {
            case SynthModel::fletcherPiano:
            {
                sig = v.partials.step() * 0.36f;
                if (v.keybedThumpLeft > 0.0f)
                {
                    v.keybedThumpPhase += v.keybedFreq * dt;
                    const float normPos = v.keybedThumpLeft * v.keybedLenInv;
                    const float window = 0.5f * (1.0f - fastSin01(normPos + 0.25f));
                    sig += 0.16f * v.velocity * window * fastSin01(v.keybedThumpPhase);
                    v.keybedThumpLeft -= 1.0f;
                }
                break;
            }
            case SynthModel::thiranWaveguide:
            case SynthModel::worldWaveguide:
            case SynthModel::waveguideBass:
            {
                // Subtractive/FM synth bass for GM 39-40
                if (v.model == SynthModel::waveguideBass && (v.program == 39 || v.program == 40))
                {
                    const float inc = f0 * dt;
                    v.oscPhase[0] = wrap01(v.oscPhase[0] + inc);
                    v.oscPhase[1] = wrap01(v.oscPhase[1] + inc * (v.program == 40 ? 0.5f : 1.004f));
                    const float saw = 2.0f * v.oscPhase[0] - 1.0f - polyBlep(v.oscPhase[0], inc);
                    const float sub = std::sin(tau * v.oscPhase[1]);
                    sig = 0.58f * saw + 0.42f * sub;
                    float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                    const float cut = clampf(f0 * (1.8f + 7.0f * fenv * m0), 120.0f, 8000.0f);
                    v.svf.process(sig, cut, 1.8f + 3.0f * m2, fs, lp, bp, hp);
                    sig = softTanh(lp * (1.2f + 2.2f * m4));
                    break;
                }

                // Dual-polarization Thiran 1st-order all-pass fractional delay waveguide (cached tuning when not sliding).
                const int intDelay = v.wgIntDelay;
                const float eta = v.wgEta;

                const int rdIdx = (v.wgCursor - intDelay) & v.wgMask;
                const float rawV = v.wgVData[rdIdx];
                const float rawH = v.wgHData[rdIdx];

                // 1st-order Thiran all-pass in optimal D in [0.5, 1.5) range (<0.2c accuracy)
                const float apV = eta * rawV + v.apV_x1 - eta * v.apV_y1;
                v.apV_x1 = rawV;
                v.apV_y1 = sanitize(apV);

                const float apH = eta * rawH + v.apH_x1 - eta * v.apH_y1;
                v.apH_x1 = rawH;
                v.apH_y1 = sanitize(apH);

                // Linear-phase 2-point FIR averaging loss filter (exact 0.5 sample delay)
                const float damp = clampf(v.wgDamp - (1.0f - m5) * 0.015f, 0.93f, 0.9985f);
                const float fV = damp * 0.5f * (apV + v.wgLpV);
                const float fH = damp * 0.5f * (apH + v.wgLpH);
                v.wgLpV = apV;
                v.wgLpH = apH;

                // Real-symmetric weak polarization coupling (zero eigenmode pitch shift)
                float nextV = 0.999f * fV + 0.001f * fH;
                float nextH = 0.999f * fH + 0.001f * fV;

                // Nonlinear jawari bridge buzz for Sitar (program 105)
                if (v.program == 105)
                {
                    const float buzz = 0.08f + 0.25f * m4;
                    if (nextV > buzz)
                        nextV = buzz + (nextV - buzz) * 0.35f;
                }
                else if (v.program == 110) // Bagpipe drone harmonic layer
                {
                    v.oscPhase[0] = wrap01(v.oscPhase[0] + f0 * dt);
                    v.oscPhase[1] = wrap01(v.oscPhase[1] + 0.5f * f0 * dt);
                    nextV += 0.04f * (std::sin(tau * v.oscPhase[0]) + 0.5f * std::sin(tau * v.oscPhase[1]));
                }
                else if (v.program == 112) // Shanai nasal double-reed
                {
                    v.oscPhase[0] = wrap01(v.oscPhase[0] + f0 * dt);
                    nextV += 0.05f * std::tanh(3.0f * std::sin(tau * v.oscPhase[0]));
                }

                v.wgVData[v.wgCursor] = sanitize(nextV);
                v.wgHData[v.wgCursor] = sanitize(nextH);
                v.wgCursor = (v.wgCursor + 1) & v.wgMask;

                sig = 0.65f * apV + 0.35f * apH;
                // Overdriven/Distortion electric guitars (GM 30, 31)
                if (v.program == 30 || v.program == 31)
                {
                    const float drive = (v.program == 31 ? 4.8f : 2.6f) * (0.5f + 0.8f * m1);
                    sig = softTanh(sig * drive) * 0.65f;
                }
                else
                {
                    // Guitar/wood body formant coloring
                    sig = v.bodyBands[0].process(sig) * 0.65f + sig * 0.35f;
                }
                break;
            }
            case SynthModel::helmholtzBowed:
            case SynthModel::multiVoiceEnsemble:
            {
                // Delayed wrist vibrato
                const float vibDelay = clampf((v.ageSec - 0.16f) / 0.35f, 0.0f, 1.0f);
                const float vibDepth = 0.008f * vibDelay * (0.35f + 0.65f * m4);
                const float vibLfo = fastSin01(5.4f * v.ageSec);
                const float vibMult = 1.0f + vibDepth * vibLfo;

                const int layers = (v.model == SynthModel::multiVoiceEnsemble) ? 5 : 1;
                constexpr std::array<float, 5> detunes { 0.0f, -0.006f, 0.006f, -0.012f, 0.012f };
                float acc = 0.0f;
                for (int i = 0; i < layers; ++i)
                {
                    const float lFreq = f0 * vibMult * (1.0f + detunes[static_cast<std::size_t>(i)] * (0.4f + 1.2f * m2));
                    const float inc = lFreq * dt;
                    v.oscPhase[static_cast<std::size_t>(i)] = wrap01(v.oscPhase[static_cast<std::size_t>(i)] + inc);
                    const float p = v.oscPhase[static_cast<std::size_t>(i)];
                    // Helmholtz stick-slip sawtooth-like wave
                    const float bowWave = (2.0f * p - 1.0f - polyBlep(p, inc)) * 0.85f
                                        + 0.15f * fastSin01(p);
                    acc += bowWave;
                }
                acc /= static_cast<float>(layers);

                // Band-shaped rosin noise
                const float rosin = nextNoise(v.rng) * (0.045f + 0.05f * m0);
                float bodyIn = acc + rosin;

                // Tremolo strings (GM 45)
                if (v.program == 45)
                    bodyIn *= 0.65f + 0.35f * std::sin(tau * 11.5f * v.ageSec);

                // 7-band wood-body modal bank
                float bodyOut = bodyIn;
                for (auto& b : v.bodyBands)
                    bodyOut = b.process(bodyOut);

                // Choir vowel formant shaping (GM 53-55)
                if (v.program >= 53 && v.program <= 55)
                {
                    float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                    const float formant = (v.program == 54) ? 480.0f : 760.0f;
                    v.svf.process(bodyOut, formant + 220.0f * m3(patch), 3.4f, fs, lp, bp, hp);
                    sig = 0.60f * bp + 0.40f * lp;
                }
                else
                {
                    sig = bodyOut * 0.48f;
                }
                break;
            }
            case SynthModel::modalIdiophone:
            case SynthModel::tunedMembraneBar:
            {
                sig = v.partials.step() * 0.52f;
                if (v.program == 12) // Vibraphone motor tremolo
                    sig *= 0.72f + 0.28f * std::sin(tau * 5.2f * v.ageSec);
                else if (v.program == 120) // Reverse cymbal swell
                {
                    const float swell = clampf(v.ageSec / 0.85f, 0.0f, 1.0f);
                    sig = (sig * 0.25f + nextNoise(v.rng) * 0.55f) * swell * swell;
                }
                break;
            }
            case SynthModel::drawbarOrgan:
            {
                // 9 harmonic drawbars via exact angle-addition recurrence (1 sin + 1 cos vs 9 sin)
                const float rotRate = 0.8f + 5.6f * m2;
                const float rotLfo = fastSin01(rotRate * v.ageSec);
                const float inc = f0 * (1.0f + 0.0025f * rotLfo * m2) * dt;
                v.oscPhase[0] = wrap01(v.oscPhase[0] + inc);
                const float halfPh = 0.5f * tau * v.oscPhase[0];

                const float s05 = std::sin(halfPh);
                const float c05 = std::cos(halfPh);
                const float s1 = 2.0f * s05 * c05;
                const float c1 = c05 * c05 - s05 * s05;
                const float s15 = s1 * c05 + c1 * s05;
                const float s2 = 2.0f * s1 * c1;
                const float c2 = c1 * c1 - s1 * s1;
                const float s3 = s2 * c1 + c2 * s1;
                const float c3 = c2 * c1 - s2 * s1;
                const float s4 = 2.0f * s2 * c2;
                const float c4 = c2 * c2 - s2 * s2;
                const float s5 = s4 * c1 + c4 * s1;
                const float s6 = 2.0f * s3 * c3;
                const float s8 = 2.0f * s4 * c4;
                const std::array<float, 9> drawbarSines { s05, s15, s1, s2, s3, s4, s5, s6, s8 };

                constexpr std::array<float, 9> classicReg { 0.7f, 0.5f, 0.85f, 0.65f, 0.35f, 0.45f, 0.15f, 0.12f, 0.25f };
                float acc = 0.0f;
                const float upperTilt = (v.program == 20) ? 1.0f : (0.4f + 0.8f * m0);
                for (std::size_t d = 0; d < 9; ++d)
                {
                    if (f0 * drawbarRatios[d] >= 0.43f * fs)
                        break;
                    const float tilt = (d > 4) ? upperTilt : 1.0f;
                    acc += classicReg[d] * tilt * drawbarSines[d];
                }
                // Key-click transient on first 6 ms
                if (v.ageSec < 0.006f)
                    acc += nextNoise(v.rng) * (0.18f * m1) * (1.0f - v.ageSec / 0.006f);
                const float drive = (v.program == 19) ? 2.4f : (1.0f + 1.2f * patch.macros[3]);
                sig = softTanh(acc * 0.28f * drive) * (0.82f + 0.18f * rotLfo * m2);
                break;
            }
            case SynthModel::lipReedBrass:
            {
                // Micro pitch scoop (1-pole decay, zero per-sample exp) + lip-reed harmonic bloom
                v.auxState[0] *= brassScoopDec;
                const float scoop = 1.0f - 0.035f * v.auxState[0];
                const float inc = f0 * scoop * dt;
                v.oscPhase[0] = advancePhase01(v.oscPhase[0], inc);
                const float saw = 2.0f * v.oscPhase[0] - 1.0f - polyBlep(v.oscPhase[0], inc);
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                const float cut = clampf(f0 * (1.6f + 6.5f * v.velocity * (0.25f + 0.75f * fenv) * (0.4f + 0.8f * m1)), 180.0f, 12000.0f);
                v.svf.process(saw, cut, (v.program == 60 ? 3.2f : 1.4f), fs, lp, bp, hp);
                sig = softTanh(lp * (1.15f + 0.8f * m0)) * 0.65f;
                break;
            }
            case SynthModel::conicalReed:
            {
                const float inc = f0 * dt;
                v.oscPhase[0] = advancePhase01(v.oscPhase[0], inc);
                const float p = v.oscPhase[0];
                const float pHalf = (p < 0.5f) ? (p + 0.5f) : (p - 0.5f);
                const float sq = (p < 0.5f ? 1.0f : -1.0f) + polyBlep(p, inc) - polyBlep(pHalf, inc);
                const float saw = 2.0f * p - 1.0f - polyBlep(p, inc);
                // Clarinet (GM 72) is odd-harmonic cylindrical bore; Sax/Oboe conical
                const float raw = (v.program == 72) ? sq : (0.55f * saw + 0.45f * sq);
                const float breath = nextNoise(v.rng) * (0.04f + 0.05f * m0);
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                const float cut = clampf(f0 * (2.2f + 4.5f * fenv * (0.5f + 0.7f * m1)), 250.0f, 8000.0f);
                v.svf.process(raw + breath, cut, 1.8f, fs, lp, bp, hp);
                sig = lp * 0.56f;
                break;
            }
            case SynthModel::airJetPipe:
            {
                const float vib = 1.0f + 0.006f * clampf((v.ageSec - 0.14f) / 0.25f, 0.0f, 1.0f) * std::sin(tau * 5.0f * v.ageSec);
                v.oscPhase[0] = wrap01(v.oscPhase[0] + f0 * vib * dt);
                const float fund = std::sin(tau * v.oscPhase[0]) + 0.18f * std::sin(2.0f * tau * v.oscPhase[0]);
                const float chiffEnv = std::exp(-v.ageSec / 0.032f);
                const float breath = nextNoise(v.rng) * (0.06f * m0 + 0.22f * chiffEnv * (0.3f + 0.7f * m5));
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                v.svf.process(breath, clampf(f0 * 2.1f, 300.0f, 7000.0f), 2.4f, fs, lp, bp, hp);
                sig = 0.62f * fund + 0.45f * bp;
                break;
            }
            case SynthModel::analogFmLead:
            {
                const float det = 0.004f + 0.012f * m2;
                const float inc1 = f0 * (1.0f - det) * dt;
                const float inc2 = f0 * (1.0f + det) * dt;
                v.oscPhase[0] = wrap01(v.oscPhase[0] + inc1);
                v.oscPhase[1] = wrap01(v.oscPhase[1] + inc2);
                const float osc1 = 2.0f * v.oscPhase[0] - 1.0f - polyBlep(v.oscPhase[0], inc1);
                const float osc2 = (v.program == 81)
                    ? ((v.oscPhase[1] < 0.5f ? 1.0f : -1.0f) + polyBlep(v.oscPhase[1], inc2) - polyBlep(wrap01(v.oscPhase[1] + 0.5f), inc2))
                    : (2.0f * v.oscPhase[1] - 1.0f - polyBlep(v.oscPhase[1], inc2));
                const float raw = 0.5f * (osc1 + osc2);
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                const float cut = clampf(f0 * (1.5f + 10.0f * fenv * (0.25f + 0.75f * m0)), 140.0f, 14000.0f);
                v.svf.process(raw, cut, 1.0f + 5.5f * m1, fs, lp, bp, hp);
                sig = softTanh(lp * (1.1f + 1.0f * m5)) * 0.62f;
                break;
            }
            case SynthModel::evolvingPad:
            {
                constexpr std::array<float, 4> spread { -0.011f, -0.003f, 0.004f, 0.012f };
                float acc = 0.0f;
                for (std::size_t i = 0; i < 4; ++i)
                {
                    const float inc = f0 * (1.0f + spread[i] * (0.4f + 1.2f * m2)) * dt;
                    v.oscPhase[i] = wrap01(v.oscPhase[i] + inc);
                    acc += 2.0f * v.oscPhase[i] - 1.0f - polyBlep(v.oscPhase[i], inc);
                }
                acc *= 0.25f;
                const float sweep = 0.5f + 0.5f * std::sin(tau * 0.22f * v.ageSec);
                const float cut = clampf(f0 * (1.2f + 5.5f * (0.35f * sweep + 0.65f * fenv) * (0.3f + 0.7f * m0)), 160.0f, 9500.0f);
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                v.svf.process(acc, cut, 0.9f + 2.6f * m1, fs, lp, bp, hp);
                sig = lp * 0.58f;
                break;
            }
            case SynthModel::spectralFx:
            {
                const float ratio = 1.414f + 0.5f * static_cast<float>(v.program - 97);
                v.oscPhase[0] = wrap01(v.oscPhase[0] + f0 * dt);
                v.oscPhase[1] = wrap01(v.oscPhase[1] + f0 * ratio * dt);
                const float idx = (0.4f + 2.6f * m0) * (0.5f + 0.5f * std::sin(tau * 0.45f * v.ageSec));
                const float fm = std::sin(tau * v.oscPhase[0] + idx * std::sin(tau * v.oscPhase[1]));
                const float air = nextNoise(v.rng) * 0.14f;
                float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                v.svf.process(fm + air, clampf(f0 * (1.5f + 6.0f * m1), 180.0f, 11000.0f), 2.5f, fs, lp, bp, hp);
                sig = 0.55f * (0.7f * lp + 0.3f * bp);
                break;
            }
            case SynthModel::proceduralSfx:
            {
                const float n = nextNoise(v.rng);
                switch (v.program)
                {
                    case 121: // Fret noise
                    case 122: // Breath noise
                    {
                        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                        const float fc = (v.program == 121) ? 2600.0f : 1400.0f;
                        v.svf.process(n, fc, 3.2f, fs, lp, bp, hp);
                        sig = bp * std::exp(-v.ageSec * 3.5f) * 0.9f;
                        break;
                    }
                    case 123: // Seashore
                    {
                        const float wave = 0.5f + 0.5f * std::sin(tau * 0.28f * v.ageSec);
                        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                        v.svf.process(n, 320.0f + 1600.0f * wave, 0.8f, fs, lp, bp, hp);
                        sig = lp * (0.35f + 0.45f * wave);
                        break;
                    }
                    case 124: // Bird tweet
                    {
                        const float chirp = f0 * (1.8f + 0.7f * std::sin(tau * 14.0f * v.ageSec));
                        v.oscPhase[0] = wrap01(v.oscPhase[0] + chirp * dt);
                        sig = std::sin(tau * v.oscPhase[0]) * 0.45f;
                        break;
                    }
                    case 125: // Telephone ring
                    {
                        v.oscPhase[0] = wrap01(v.oscPhase[0] + 440.0f * dt);
                        v.oscPhase[1] = wrap01(v.oscPhase[1] + 480.0f * dt);
                        const float gate = std::sin(tau * 18.0f * v.ageSec) > 0.0f ? 1.0f : 0.25f;
                        sig = 0.35f * (std::sin(tau * v.oscPhase[0]) + std::sin(tau * v.oscPhase[1])) * gate;
                        break;
                    }
                    case 126: // Helicopter
                    {
                        const float rotor = 0.2f + 0.8f * std::pow(0.5f + 0.5f * std::sin(tau * 11.0f * v.ageSec), 3.0f);
                        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                        v.svf.process(n, 240.0f + 420.0f * rotor, 1.5f, fs, lp, bp, hp);
                        sig = lp * rotor * 1.4f;
                        break;
                    }
                    case 127: // Applause
                    {
                        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                        v.svf.process(n, 1550.0f, 1.2f, fs, lp, bp, hp);
                        sig = bp * (0.45f + 0.35f * std::abs(std::sin(tau * 9.0f * v.ageSec)));
                        break;
                    }
                    default: // Gunshot (128)
                    {
                        const float burst = std::exp(-v.ageSec * 14.0f);
                        v.oscPhase[0] = wrap01(v.oscPhase[0] + (55.0f + 280.0f * burst) * dt);
                        sig = softTanh((n * 1.4f + std::sin(tau * v.oscPhase[0]) * 0.9f) * burst * 2.2f) * 0.8f;
                        break;
                    }
                }
                break;
            }
            default:
                break;
        }

        const float out = sanitize(sig) * env * v.velocity * 0.55f;
        const bool hasSteal = std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f;
        if (!hasSteal && v.volEnv.stage == AhdsrState::Stage::release)
        {
            if (std::abs(out) < 1e-5f)
            {
                if (++v.silentFrames >= 256)
                    v.active = false;
            }
            else
            {
                v.silentFrames = 0;
            }
        }
        else if (v.model == SynthModel::fletcherPiano && v.partials.count == 0 && v.keybedThumpLeft <= 0.0f && !hasSteal)
        {
            v.active = false;
        }

        if (!v.volEnv.active() && !hasSteal)
            v.active = false;

        return out;
    }

    static float m3(const Patch& patch) noexcept { return patch.macros[3]; }

    void triggerDrumNote(const NoteEvent& ev, const Patch& patch) noexcept
    {
        const int note = (ev.pitch >= gm47MinNote && ev.pitch <= gm47MaxNote)
            ? ev.pitch
            : (gm47MinNote + (((ev.pitch - gm47MinNote) % gm47Count) + gm47Count) % gm47Count);
        const auto* info = findDrumKey(note);
        const ChokeGroup group = info ? info->chokeGroup : ChokeGroup::none;

        // CH1-CH4 choke arbiter: 14 ms exponential fade on active voices in same choke group
        if (group != ChokeGroup::none)
        {
            for (auto& d : drums)
            {
                if (d.active && d.chokeGroup == group)
                {
                    d.choking = true;
                }
            }
            telemetryData.lastChokeGroup.store(static_cast<std::uint8_t>(group), std::memory_order_relaxed);
        }

        auto& d = allocateDrumVoice();
        const float carriedStealL = d.stealFadeL;
        const float carriedStealR = d.stealFadeR;
        const float carriedStep = d.stealStep;
        const auto savedRng = d.rng;
        d.clearState();
        d.rng = savedRng;
        d.stealFadeL = carriedStealL;
        d.stealFadeR = carriedStealR;
        d.stealStep = carriedStep > 0.0f ? carriedStep : stealDecayCoeff;

        d.active = true;
        d.id = ev.id;
        d.birthOrder = ++birthCounter;
        d.note = note;
        d.chokeGroup = group;
        d.velocity = clampf(ev.velocity, 0.02f, 1.0f);
        d.style = drumKit(patch.kitIndex).style;

        const float defaultPan = info ? info->defaultPan : 0.0f;
        d.pan = clampf((ev.pan != 0.0f ? ev.pan : defaultPan) * patch.drum.overheadWidth, -1.0f, 1.0f);
        d.panGainL = panLeftGain(d.pan);
        d.panGainR = panRightGain(d.pan);

        const float pitchMult = std::exp2(patch.drum.kitPitchSemi / 12.0f);
        const float decScale = clampf(patch.drum.kitDecayScale, 0.25f, 3.0f);
        const float styleBright = (d.style == DrumKitStyle::jazz || d.style == DrumKitStyle::brush) ? 0.85f
                                : (d.style == DrumKitStyle::power || d.style == DrumKitStyle::electro) ? 1.15f
                                : 1.0f;

        auto setupBessel = [&](float f0, float dropSt, float dropRate, float baseDec, float wireLagSec, float noiseAmt) noexcept
        {
            d.baseFreq = f0 * pitchMult;
            d.pitchDropSt = dropSt;
            d.pitchDropRate = dropRate;
            d.pitchDropEnv = (dropSt > 0.001f) ? 1.0f : 0.0f;
            d.pitchDropDec = std::exp(-dropRate * dt);
            d.wireDelaySec = wireLagSec;
            d.noiseEnv = noiseAmt * styleBright;
            d.dec2 = std::exp(-1.0f / std::max(0.01f, baseDec * 0.65f * decScale) * dt);
            d.besselActiveModes = besselModes;
            for (std::size_t i = 0; i < besselModes; ++i)
            {
                d.bAmp[i] = (i == 0 ? 1.0f : (0.55f / static_cast<float>(i + 1)));
                d.bDec[i] = std::exp(-1.0f / std::max(0.008f, baseDec * decScale / (1.0f + 0.8f * static_cast<float>(i))) * dt);
            }
            d.maxDurationSec = baseDec * decScale * 3.8f + 0.12f;
        };

        auto setupB20Cymbal = [&](float baseHz, float decaySec, float noiseAmt) noexcept
        {
            d.noiseEnv = noiseAmt;
            d.env1 = 1.0f;
            d.dec1 = std::exp(-1.0f / std::max(0.015f, decaySec * decScale) * dt);
            d.isMetal = true;
            d.metalCount = cymbalPartials;
            for (int i = 0; i < cymbalPartials; ++i)
            {
                const auto k = static_cast<std::size_t>(i);
                const float f = clampf(baseHz * b20Ratios[k] * pitchMult, 200.0f, 0.43f * fs);
                const float w = tau * f * dt;
                d.mCos[k] = std::cos(w);
                d.mSin[k] = std::sin(w);
                const float ph01 = 0.5f * (nextNoise(d.rng) + 1.0f);
                const float phCos = ph01 + 0.25f;
                d.mRe[k] = fastSinUnit(phCos >= 1.0f ? phCos - 1.0f : phCos);
                d.mIm[k] = fastSinUnit(ph01);
                d.mAmp[k] = 0.08f + 0.04f * (1.0f - static_cast<float>(i) / 22.0f);
                d.mDec[k] = std::exp(-1.0f / std::max(0.015f, decaySec * decScale / (1.0f + 0.05f * static_cast<float>(i))) * dt);
            }
            d.maxDurationSec = decaySec * decScale * 4.2f + 0.08f;
        };

        // Complete 47-key GM1 Ch.10 recipes (notes 35..81)
        switch (note)
        {
            case 35: setupBessel(54.0f, 22.0f, 26.0f, 0.34f, 0.0f, 0.14f); break;  // Acoustic Bass Drum
            case 36: setupBessel(58.0f, 28.0f, 34.0f, 0.30f, 0.0f, 0.22f); break;  // Bass Drum 1
            case 37: setupBessel(440.0f, 2.0f, 40.0f, 0.06f, 0.0f, 0.28f); break;  // Side Stick
            case 38: setupBessel(188.0f, 10.0f, 38.0f, 0.18f, 0.0035f, 0.95f * patch.drum.snareWire); break; // Acoustic Snare (3.5ms wires)
            case 39: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.14f * decScale)); d.maxDurationSec = 0.55f * decScale; break; // Hand Clap (5-flam)
            case 40: setupBessel(208.0f, 12.0f, 42.0f, 0.19f, 0.0035f, 1.15f * patch.drum.snareWire); break; // Electric Snare
            case 41: setupBessel(82.0f, 10.0f, 18.0f, 0.34f, 0.0f, 0.12f); break;  // Low Floor Tom
            case 42: setupB20Cymbal(560.0f, 0.042f, 0.72f); break;                  // Closed Hi-Hat (CH1)
            case 43: setupBessel(96.0f, 10.0f, 19.0f, 0.30f, 0.0f, 0.12f); break;  // High Floor Tom
            case 44: setupB20Cymbal(510.0f, 0.055f, 0.65f); break;                  // Pedal Hi-Hat (CH1)
            case 45: setupBessel(118.0f, 11.0f, 20.0f, 0.28f, 0.0f, 0.12f); break; // Low Tom
            case 46: setupB20Cymbal(540.0f, 0.36f, 0.78f); break;                   // Open Hi-Hat (CH1)
            case 47: setupBessel(142.0f, 11.0f, 22.0f, 0.25f, 0.0f, 0.12f); break; // Low-Mid Tom
            case 48: setupBessel(168.0f, 11.0f, 24.0f, 0.23f, 0.0f, 0.12f); break; // Hi-Mid Tom
            case 49: setupB20Cymbal(420.0f, 0.85f, 0.62f); break;                   // Crash 1
            case 50: setupBessel(196.0f, 12.0f, 26.0f, 0.21f, 0.0f, 0.12f); break; // High Tom
            case 51: setupB20Cymbal(620.0f, 0.72f, 0.34f); break;                   // Ride 1
            case 52: setupB20Cymbal(360.0f, 0.76f, 0.70f); break;                   // Chinese Cymbal
            case 53: setupB20Cymbal(890.0f, 0.58f, 0.20f); break;                   // Ride Bell
            case 54: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.14f * decScale)); d.maxDurationSec = 0.5f * decScale; break; // Tambourine
            case 55: setupB20Cymbal(680.0f, 0.32f, 0.66f); break;                   // Splash Cymbal
            case 56: d.baseFreq = 540.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.22f * decScale)); d.maxDurationSec = 0.8f * decScale; break; // Cowbell
            case 57: setupB20Cymbal(470.0f, 0.90f, 0.64f); break;                   // Crash 2
            case 58: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.36f * decScale)); d.maxDurationSec = 1.1f * decScale; break; // Vibraslap
            case 59: setupB20Cymbal(580.0f, 0.82f, 0.38f); break;                   // Ride 2
            case 60: setupBessel(310.0f, 7.0f, 32.0f, 0.14f, 0.0f, 0.10f); break;  // Hi Bongo
            case 61: setupBessel(215.0f, 7.0f, 30.0f, 0.17f, 0.0f, 0.10f); break;  // Low Bongo
            case 62: setupBessel(285.0f, 5.0f, 40.0f, 0.08f, 0.0f, 0.16f); break;  // Mute Hi Conga
            case 63: setupBessel(265.0f, 6.0f, 28.0f, 0.22f, 0.0f, 0.10f); break;  // Open Hi Conga
            case 64: setupBessel(182.0f, 7.0f, 26.0f, 0.26f, 0.0f, 0.10f); break;  // Low Conga
            case 65: setupBessel(390.0f, 6.0f, 28.0f, 0.18f, 0.0f, 0.20f); break;  // High Timbale
            case 66: setupBessel(240.0f, 6.0f, 26.0f, 0.22f, 0.0f, 0.18f); break;  // Low Timbale
            case 67: d.baseFreq = 780.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.20f * decScale)); d.maxDurationSec = 0.7f * decScale; break; // Hi Agogo
            case 68: d.baseFreq = 580.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.24f * decScale)); d.maxDurationSec = 0.8f * decScale; break; // Low Agogo
            case 69: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.09f * decScale)); d.maxDurationSec = 0.35f * decScale; break; // Cabasa
            case 70: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.07f * decScale)); d.maxDurationSec = 0.30f * decScale; break; // Maracas
            case 71: d.baseFreq = 2650.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.14f * decScale)); d.maxDurationSec = 0.45f * decScale; break; // Short Whistle (CH2)
            case 72: d.baseFreq = 2420.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.45f * decScale)); d.maxDurationSec = 1.25f * decScale; break; // Long Whistle (CH2)
            case 73: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.12f * decScale)); d.maxDurationSec = 0.35f * decScale; break; // Short Guiro (CH3)
            case 74: d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.34f * decScale)); d.maxDurationSec = 0.90f * decScale; break; // Long Guiro (CH3)
            case 75: d.baseFreq = 2150.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.045f * decScale)); d.maxDurationSec = 0.25f * decScale; break; // Claves
            case 76: d.baseFreq = 1120.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.065f * decScale)); d.maxDurationSec = 0.30f * decScale; break; // Hi Wood Block
            case 77: d.baseFreq = 820.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.075f * decScale)); d.maxDurationSec = 0.32f * decScale; break; // Low Wood Block
            case 78: d.baseFreq = 380.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.18f * decScale)); d.maxDurationSec = 0.55f * decScale; break; // Mute Cuica (CH4)
            case 79: d.baseFreq = 310.0f * pitchMult; d.env1 = 1.0f; d.dec1 = std::exp(-dt / (0.30f * decScale)); d.maxDurationSec = 0.85f * decScale; break; // Open Cuica (CH4)
            case 80: setupB20Cymbal(1680.0f, 0.08f, 0.05f); break; // Mute Triangle
            case 81: setupB20Cymbal(1680.0f, 0.72f, 0.05f); break; // Open Triangle
            default: setupBessel(150.0f, 10.0f, 25.0f, 0.22f, 0.0f, 0.2f); break;
        }
        d.tailFadeStartSec = std::max(0.005f, d.maxDurationSec - 0.015f);
    }

    float renderSpecialDrumSample(DrumVoice& d) noexcept
    {
        float sig = 0.0f;
        if (d.note == 39) // Hand Clap (5-flam staggered palm bursts)
        {
            d.env1 *= d.dec1;
            float flam = 0.0f;
            if (d.ageSec < 0.060f)
            {
                constexpr std::array<float, 5> offsets { 0.0f, 0.011f, 0.022f, 0.032f, 0.044f };
                for (float off : offsets)
                {
                    const float rel = d.ageSec - off;
                    if (rel >= 0.0f && rel < 0.015f)
                        flam += std::exp(-rel / 0.0045f);
                }
            }
            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            d.svf1.process(nextNoise(d.rng), 1450.0f, 1.8f, fs, lp, bp, hp);
            sig = bp * (flam * 0.52f + d.env1 * 0.65f);
        }
        else if (d.note == 54 || d.note == 69 || d.note == 70) // Tambourine / Cabasa / Maracas
        {
            d.env1 *= d.dec1;
            const float grain = 0.5f + 0.5f * std::abs(fastSin01((d.note == 69 ? 48.0f : 34.0f) * d.ageSec));
            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            d.svf1.process(nextNoise(d.rng), (d.note == 54 ? 7200.0f : 5400.0f), 1.4f, fs, lp, bp, hp);
            sig = hp * d.env1 * grain * 0.85f;
        }
        else if (d.note == 56 || d.note == 67 || d.note == 68) // Cowbell / Agogo
        {
            d.env1 *= d.dec1;
            const float f1 = d.baseFreq;
            const float f2 = d.baseFreq * (d.note == 56 ? 1.49f : 1.38f);
            d.bodyPhase = advancePhase01(d.bodyPhase, f1 * dt);
            d.bodyPhase2 = advancePhase01(d.bodyPhase2, f2 * dt);
            const float s = (d.bodyPhase < 0.5f ? 0.6f : -0.6f) + (d.bodyPhase2 < 0.5f ? 0.6f : -0.6f);
            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            d.svf1.process(s, d.baseFreq * 1.3f, 2.2f, fs, lp, bp, hp);
            sig = bp * d.env1 * 0.78f;
        }
        else if (d.note == 58) // Vibraslap
        {
            d.env1 *= d.dec1;
            const float rattle = 0.35f + 0.65f * std::abs(fastSin01(28.0f * d.ageSec));
            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            d.svf1.process(nextNoise(d.rng), 1950.0f, 3.0f, fs, lp, bp, hp);
            sig = bp * d.env1 * rattle * 1.1f;
        }
        else if (d.note == 71 || d.note == 72) // Pea Whistle FM (CH2)
        {
            d.env1 *= d.dec1;
            const float mod = fastSin01(38.0f * d.ageSec) * (0.42f / tau);
            d.bodyPhase = advancePhase01(d.bodyPhase, d.baseFreq * dt);
            sig = (fastSin01(d.bodyPhase + mod) * 0.62f + nextNoise(d.rng) * 0.08f) * d.env1;
        }
        else if (d.note == 73 || d.note == 74) // Guiro (CH3)
        {
            d.env1 *= d.dec1;
            const float scrape = fastSin01(42.0f * d.ageSec) > 0.2f ? 1.0f : 0.15f;
            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
            d.svf1.process(nextNoise(d.rng), 2850.0f, 3.5f, fs, lp, bp, hp);
            sig = bp * d.env1 * scrape * 1.1f;
        }
        else if (d.note == 75 || d.note == 76 || d.note == 77) // Claves / Wood Blocks
        {
            d.env1 *= d.dec1;
            for (std::size_t i = 0; i < woodbarRatios.size(); ++i)
            {
                d.bPhase[i] = advancePhase01(d.bPhase[i], d.baseFreq * woodbarRatios[i] * dt);
                sig += fastSinUnit(d.bPhase[i]) * (0.55f / static_cast<float>(i + 1));
            }
            sig *= d.env1;
        }
        else // Cuica friction drum (CH4: 78, 79)
        {
            d.env1 *= d.dec1;
            const float bend = (d.note == 78) ? 1.18f : (0.85f + 0.55f * (1.0f - d.env1));
            d.bodyPhase = advancePhase01(d.bodyPhase, d.baseFreq * bend * dt);
            const float p2 = d.bodyPhase + d.bodyPhase;
            sig = (fastSinUnit(d.bodyPhase) + 0.3f * fastSinUnit(p2 >= 1.0f ? p2 - 1.0f : p2)) * d.env1 * 0.65f;
        }
        return sig;
    }

    void renderDrumVoiceChunk(DrumVoice& d, float* dstL, float* dstR, int frames) noexcept
    {
        const float gL = d.panGainL;
        const float gR = d.panGainR;
        const float velScale = d.velocity * 0.75f;
        const float hardCeiling = d.maxDurationSec + 0.030f;

        if (!d.active)
        {
            for (int i = 0; i < frames; ++i)
            {
                if (std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                {
                    dstL[i] += d.stealFadeL;
                    dstR[i] += d.stealFadeR;
                    d.lastSampleL = d.stealFadeL;
                    d.lastSampleR = d.stealFadeR;
                    d.stealFadeL *= d.stealStep;
                    d.stealFadeR *= d.stealStep;
                }
                else
                {
                    d.stealFadeL = 0.0f;
                    d.stealFadeR = 0.0f;
                    d.lastSampleL = 0.0f;
                    d.lastSampleR = 0.0f;
                    break;
                }
            }
            return;
        }

        const bool isCymbal = d.isMetal;
        const bool isBessel = !isCymbal
            && d.note != 39 && d.note != 54 && d.note != 56 && d.note != 58
            && !(d.note >= 67 && d.note <= 79);

        int pos = 0;
        while (pos < frames)
        {
            const int slice = std::min(frames - pos, 256);

            if (isCymbal && d.active)
            {
                // Prune dead partials and renormalize once per slice so the inner loop auto-vectorizes.
                int k = 0;
                while (k < d.metalCount)
                {
                    const auto idx = static_cast<std::size_t>(k);
                    if (d.mAmp[idx] < 1e-5f)
                    {
                        --d.metalCount;
                        if (k < d.metalCount)
                        {
                            const auto last = static_cast<std::size_t>(d.metalCount);
                            d.mRe[idx] = d.mRe[last];
                            d.mIm[idx] = d.mIm[last];
                            d.mCos[idx] = d.mCos[last];
                            d.mSin[idx] = d.mSin[last];
                            d.mAmp[idx] = d.mAmp[last];
                            d.mDec[idx] = d.mDec[last];
                        }
                        continue;
                    }
                    const float r = d.mRe[idx];
                    const float m = d.mIm[idx];
                    const float magSq = r * r + m * m;
                    if (magSq > 1e-8f)
                    {
                        const float inv = 0.5f * (3.0f - magSq);
                        d.mRe[idx] = r * inv;
                        d.mIm[idx] = m * inv;
                    }
                    ++k;
                }

                const int mCount = d.metalCount;
                float* __restrict rArr = d.mRe.data();
                float* __restrict mArr = d.mIm.data();
                const float* __restrict cArr = d.mCos.data();
                const float* __restrict sArr = d.mSin.data();
                float* __restrict aArr = d.mAmp.data();
                const float* __restrict decArr = d.mDec.data();

                for (int i = 0; i < slice; ++i)
                {
                    float s = 0.0f;
                    if (d.active)
                    {
                        d.ageSec += dt;
                        if (d.ageSec >= d.tailFadeStartSec)
                            d.choking = true;
                        if (d.choking)
                        {
                            d.chokeGain *= chokeDecayCoeff;
                            if (d.chokeGain < 0.0005f)
                                d.active = false;
                        }
                        if (d.active && d.ageSec >= hardCeiling)
                            d.active = false;
                    }

                    if (d.active)
                    {
                        float metallic = 0.0f;
                        for (int p = 0; p < mCount; ++p)
                        {
                            const float r = rArr[p];
                            const float m = mArr[p];
                            const float nr = r * cArr[p] - m * sArr[p];
                            const float nm = r * sArr[p] + m * cArr[p];
                            rArr[p] = nr;
                            mArr[p] = nm;
                            const float amp = aArr[p] * decArr[p];
                            aArr[p] = amp;
                            metallic += nm * amp;
                        }
                        d.env1 *= d.dec1;
                        const float n = nextNoise(d.rng);
                        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                        d.svf1.process(n, 6400.0f, 0.9f, fs, lp, bp, hp);
                        const float sig = metallic * 0.42f + hp * d.noiseEnv * d.env1 * 0.55f;
                        if (d.onsetRamp < 1.0f)
                            d.onsetRamp = std::min(1.0f, d.onsetRamp + drumOnsetStep);
                        s = sanitize(sig) * velScale * d.chokeGain * d.onsetRamp;

                        if (d.ageSec > 0.070f && std::abs(s) < 1.78e-4f)
                        {
                            if (++d.silentFrames >= 128)
                                d.active = false;
                        }
                        else
                        {
                            d.silentFrames = 0;
                        }
                    }

                    float l = s * gL;
                    float r = s * gR;
                    if (std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                    {
                        l += d.stealFadeL;
                        r += d.stealFadeR;
                        d.stealFadeL *= d.stealStep;
                        d.stealFadeR *= d.stealStep;
                    }
                    else
                    {
                        d.stealFadeL = 0.0f;
                        d.stealFadeR = 0.0f;
                    }
                    dstL[pos + i] += l;
                    dstR[pos + i] += r;
                    d.lastSampleL = l;
                    d.lastSampleR = r;
                }
            }
            else if (isBessel && d.active)
            {
                // Prune dead trailing Bessel modes once per slice
                while (d.besselActiveModes > 0 && d.bAmp[static_cast<std::size_t>(d.besselActiveModes - 1)] < 1e-5f)
                    --d.besselActiveModes;
                const int bModes = d.besselActiveModes;
                const bool isSnare = (d.note == 38 || d.note == 40);
                const float noiseFc = isSnare ? 3400.0f : 1200.0f;
                const float drive = 1.0f + 0.35f * d.velocity;

                for (int i = 0; i < slice; ++i)
                {
                    float s = 0.0f;
                    if (d.active)
                    {
                        d.ageSec += dt;
                        if (d.ageSec >= d.tailFadeStartSec)
                            d.choking = true;
                        if (d.choking)
                        {
                            d.chokeGain *= chokeDecayCoeff;
                            if (d.chokeGain < 0.0005f)
                                d.active = false;
                        }
                        if (d.active && d.ageSec >= hardCeiling)
                            d.active = false;
                    }

                    if (d.active)
                    {
                        d.pitchDropEnv *= d.pitchDropDec;
                        const float instFreq = (d.pitchDropEnv > 1e-4f)
                            ? (d.baseFreq * fastExp2Pos(d.pitchDropSt * d.pitchDropEnv * (1.0f / 12.0f)))
                            : d.baseFreq;
                        const float instDt = instFreq * dt;

                        float body = 0.0f;
                        for (int m = 0; m < bModes; ++m)
                        {
                            const auto k = static_cast<std::size_t>(m);
                            const float ph = advancePhase01(d.bPhase[k], instDt * besselRatios[k]);
                            d.bPhase[k] = ph;
                            const float amp = d.bAmp[k] * d.bDec[k];
                            d.bAmp[k] = amp;
                            body += fastSinUnit(ph) * amp;
                        }

                        // 3.5 ms delayed snare wire noise burst (with 0.5 ms onset ramp) or beater click
                        float noisePart = 0.0f;
                        if (d.noiseEnv > 0.001f && d.ageSec >= d.wireDelaySec)
                        {
                            const float n = nextNoise(d.rng);
                            float lp = 0.0f, bp = 0.0f, hp = 0.0f;
                            d.svf1.process(n, noiseFc, 1.0f, fs, lp, bp, hp);
                            d.wireEnv = (d.ageSec - d.wireDelaySec < 0.005f) ? 1.0f : (d.wireEnv * d.dec2);
                            if (d.wireRamp < 1.0f)
                                d.wireRamp = std::min(1.0f, d.wireRamp + drumOnsetStep);
                            noisePart = (isSnare ? (0.5f * bp + 0.5f * hp) : lp) * d.noiseEnv * d.wireEnv * d.wireRamp * 0.72f;
                        }

                        const float sig = softTanh((body * 0.68f + noisePart) * drive);
                        if (d.onsetRamp < 1.0f)
                            d.onsetRamp = std::min(1.0f, d.onsetRamp + drumOnsetStep);
                        s = sanitize(sig) * velScale * d.chokeGain * d.onsetRamp;

                        if (d.ageSec > 0.070f && std::abs(s) < 1.78e-4f)
                        {
                            if (++d.silentFrames >= 128)
                                d.active = false;
                        }
                        else
                        {
                            d.silentFrames = 0;
                        }
                    }

                    float l = s * gL;
                    float r = s * gR;
                    if (std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                    {
                        l += d.stealFadeL;
                        r += d.stealFadeR;
                        d.stealFadeL *= d.stealStep;
                        d.stealFadeR *= d.stealStep;
                    }
                    else
                    {
                        d.stealFadeL = 0.0f;
                        d.stealFadeR = 0.0f;
                    }
                    dstL[pos + i] += l;
                    dstR[pos + i] += r;
                    d.lastSampleL = l;
                    d.lastSampleR = r;
                }
            }
            else
            {
                for (int i = 0; i < slice; ++i)
                {
                    float s = 0.0f;
                    if (d.active)
                    {
                        d.ageSec += dt;
                        if (d.ageSec >= d.tailFadeStartSec)
                            d.choking = true;
                        if (d.choking)
                        {
                            d.chokeGain *= chokeDecayCoeff;
                            if (d.chokeGain < 0.0005f)
                                d.active = false;
                        }
                        if (d.active && d.ageSec >= hardCeiling)
                            d.active = false;
                    }

                    if (d.active)
                    {
                        const float sig = renderSpecialDrumSample(d);
                        if (d.onsetRamp < 1.0f)
                            d.onsetRamp = std::min(1.0f, d.onsetRamp + drumOnsetStep);
                        s = sanitize(sig) * velScale * d.chokeGain * d.onsetRamp;

                        if (d.ageSec > 0.070f && std::abs(s) < 1.78e-4f)
                        {
                            if (++d.silentFrames >= 128)
                                d.active = false;
                        }
                        else
                        {
                            d.silentFrames = 0;
                        }
                    }

                    float l = s * gL;
                    float r = s * gR;
                    if (std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                    {
                        l += d.stealFadeL;
                        r += d.stealFadeR;
                        d.stealFadeL *= d.stealStep;
                        d.stealFadeR *= d.stealStep;
                    }
                    else
                    {
                        d.stealFadeL = 0.0f;
                        d.stealFadeR = 0.0f;
                    }
                    dstL[pos + i] += l;
                    dstR[pos + i] += r;
                    d.lastSampleL = l;
                    d.lastSampleR = r;
                }
            }

            pos += slice;
        }
    }

    void trigger808Note(const NoteEvent& ev, const Patch& patch) noexcept
    {
        if (ev.isSlide && ev.velocity <= 0.0f && !sub808.active)
            return;

        const auto& p = patch.sub808;
        const float notePitch = static_cast<float>(ev.pitch) + ev.finePitchSemi;
        const float nextHz = clampf(midiToHz(notePitch), 20.0f, 520.0f);

        const bool wasActive = sub808.active;
        if (wasActive && p.monoCut4ms && !ev.isSlide)
        {
            sub808.cutTail = sub808.lastSample;
            sub808.cutDec = std::exp(-5.0f / std::max(1.0f, 0.004f * fs));
        }

        const bool glide = ev.isSlide || ev.isPortamento;
        const float prevHz = telemetryData.last808Hz.load(std::memory_order_relaxed);
        const bool legatoGlide = wasActive && glide && prevHz > 18.0f;

        sub808.active = true;
        sub808.id = ev.id;
        if (ev.velocity > 0.0f)
            sub808.velocity = clampf(ev.velocity, 0.05f, 1.0f);
        sub808.targetHz = nextHz;
        if (glide && prevHz > 18.0f)
        {
            sub808.currentHz = prevHz;
            const float gSec = ev.isSlide
                ? std::max(0.008f, static_cast<float>(ev.slideDurationSec))
                : std::max(0.010f, p.glideMs * 0.001f);
            sub808.glideAlpha = 1.0f - std::exp(-4.0f * dt / gSec);
        }
        else
        {
            sub808.currentHz = nextHz;
            sub808.glideAlpha = 1.0f;
        }

        if (!legatoGlide)
        {
            sub808.phase = 0.0f;
            sub808.modPhase = 0.0f;
            sub808.fmEnv = 1.0f;
            sub808.pitchEnv = 1.0f;
            sub808.clickEnv = 1.0f;
            sub808.attackRamp = 0.0f;
            sub808.xoverLp1 = 0.0f;
            sub808.xoverLp2 = 0.0f;
            sub808.toneFilter.reset();
        }

        sub808.releasing = false;
        sub808.ageSec = 0.0f;
        sub808.ampEnv = 1.0f;
        sub808.pitchEnvDec = std::exp(-4.2f * dt / std::max(0.008f, p.punchMs * 0.001f));
        sub808.ampEnvDec = std::exp(-4.5f * dt / std::max(0.30f, p.decaySec));
        sub808.releaseDec = std::exp(-5.0f * dt / std::max(0.03f, patch.volEnv.releaseSec));
        sub808.clickDec = std::exp(-dt / 0.0045f);

        telemetryData.last808Hz.store(nextHz, std::memory_order_relaxed);
    }

    float render808Sample(const Patch& patch) noexcept
    {
        const auto& p = patch.sub808;
        float out = 0.0f;

        if (sub808.cutTail > 1e-5f || sub808.cutTail < -1e-5f)
        {
            out += sub808.cutTail;
            sub808.cutTail *= sub808.cutDec;
        }
        else
        {
            sub808.cutTail = 0.0f;
        }

        if (!sub808.active)
            return out;

        sub808.ageSec += dt;
        sub808.currentHz += sub808.glideAlpha * (sub808.targetHz - sub808.currentHz);
        sub808.pitchEnv *= sub808.pitchEnvDec;
        const float instHz = clampf(sub808.currentHz * fastExp2Pos((p.pitchDropSt * sub808.pitchEnv) * (1.0f / 12.0f)), 18.0f, 1600.0f);

        sub808.phase = advancePhase01(sub808.phase, instHz * dt);
        sub808.modPhase = advancePhase01(sub808.modPhase, instHz * 2.0f * dt);

        sub808.fmEnv *= sub808.fmEnvDec;
        const float fm = p.fmGrit * 2.4f * std::sin(tau * sub808.modPhase) * sub808.fmEnv;
        const float osc = std::sin(tau * sub808.phase + fm);

        sub808.clickEnv *= sub808.clickDec;
        const float click = p.click * sub808.clickEnv * (0.65f * nextNoise(sub808.rng) + 0.35f * fastSin01(sub808.phase * 7.0f));

        const float raw = osc + click;

        // 90 Hz parallel sub-safe crossover: keeps sub fundamental phase-pure
        float shaped = raw;
        if (p.subSafeXover90Hz)
        {
            const float xAlpha = xover90Alpha;
            sub808.xoverLp1 += xAlpha * (raw - sub808.xoverLp1);
            sub808.xoverLp2 += xAlpha * (sub808.xoverLp1 - sub808.xoverLp2);
            const float subBand = sub808.xoverLp2;
            const float highBand = raw - subBand;
            shaped = subBand + applySatMode(highBand, p.drive, p.satMode);
        }
        else
        {
            shaped = applySatMode(raw, p.drive, p.satMode);
        }

        // Tone LPF
        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
        sub808.toneFilter.process(shaped, clampf(p.toneHz, 240.0f, 3200.0f), 0.78f, fs, lp, bp, hp);

        // Smooth 2 ms attack ramp to avoid onset clicks
        sub808.attackRamp = std::min(1.0f, sub808.attackRamp + dt / 0.002f);
        sub808.ampEnv *= (sub808.releasing ? sub808.releaseDec : sub808.ampEnvDec);

        const float voiceOut = sanitize(lp) * sub808.ampEnv * sub808.attackRamp * sub808.velocity * 0.85f;
        sub808.lastSample = voiceOut;
        out += voiceOut;
        if (sub808.ampEnv < 0.00015f)
        {
            sub808.active = false;
            sub808.lastSample = 0.0f;
        }

        return out;
    }

    void handleNoteEvent(const NoteEvent& ev, const Patch& patch) noexcept
    {
        if (ev.isSlide || ev.velocity > 0.0f)
        {
            switch (patch.mode)
            {
                case PresetType::melodic: triggerMelodicNote(ev, patch); break;
                case PresetType::drum:    if (ev.velocity > 0.0f) triggerDrumNote(ev, patch); break;
                case PresetType::sub808:  trigger808Note(ev, patch); break;
            }
        }
        else
        {
            // Note-off matched by id across all active pools
            for (auto& v : melodic)
            {
                if (v.active && v.id == ev.id)
                {
                    if (patch.sustainPedal)
                    {
                        v.sustainHeld = true;
                    }
                    else
                    {
                        v.volEnv.noteOff();
                        v.fltEnv.noteOff();
                        v.releaseAgeSec = 0.0f;
                    }
                }
            }
            if (sub808.active && sub808.id == ev.id && !patch.sustainPedal)
                sub808.releasing = true;
        }
    }

    void renderMelodicVoiceChunk(MelodicVoice& v, float* dstL, float* dstR, int frames,
                                 const Patch& patch, float volDecCoeff, float volRelCoeff,
                                 float fltDecCoeff, float fltRelCoeff) noexcept
    {
        const float gL = v.panGainL;
        const float gR = v.panGainR;

        if (!v.active)
        {
            for (int i = 0; i < frames; ++i)
            {
                if (std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f)
                {
                    dstL[i] += v.stealFadeL;
                    dstR[i] += v.stealFadeR;
                    v.lastSampleL = v.stealFadeL;
                    v.lastSampleR = v.stealFadeR;
                    v.stealFadeL *= v.stealStep;
                    v.stealFadeR *= v.stealStep;
                }
                else
                {
                    v.stealFadeL = 0.0f;
                    v.stealFadeR = 0.0f;
                    v.lastSampleL = 0.0f;
                    v.lastSampleR = 0.0f;
                    break;
                }
            }
            return;
        }

        const bool usesModalBank = (v.model == SynthModel::fletcherPiano
                                    || v.model == SynthModel::modalIdiophone
                                    || v.model == SynthModel::tunedMembraneBar);

        int pos = 0;
        while (pos < frames)
        {
            const int slice = std::min(frames - pos, 256);
            if (usesModalBank && v.active)
                v.partials.prepareChunk();

            if (v.model == SynthModel::fletcherPiano && !v.sliding)
            {
                const float velGain = v.velocity * 0.55f;
                for (int i = 0; i < slice; ++i)
                {
                    float out = 0.0f;
                    if (v.active)
                    {
                        const float env = v.volEnv.next(patch.volEnv, dt, volDecCoeff, volRelCoeff);
                        v.ageSec += dt;
                        if (v.volEnv.stage == AhdsrState::Stage::release)
                            v.releaseAgeSec += dt;

                        float sig = v.partials.step() * 0.36f;
                        if (v.keybedThumpLeft > 0.0f)
                        {
                            v.keybedThumpPhase = advancePhase01(v.keybedThumpPhase, v.keybedFreq * dt);
                            const float normPos = v.keybedThumpLeft * v.keybedLenInv;
                            const float window = 0.5f * (1.0f - fastSin01(normPos + 0.25f));
                            sig += 0.16f * v.velocity * window * fastSinUnit(v.keybedThumpPhase);
                            v.keybedThumpLeft -= 1.0f;
                        }

                        out = sanitize(sig) * env * velGain;
                        const bool hasSteal = std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f;
                        if (!hasSteal && v.volEnv.stage == AhdsrState::Stage::release)
                        {
                            if (std::abs(out) < 1e-5f)
                            {
                                if (++v.silentFrames >= 256)
                                    v.active = false;
                            }
                            else
                            {
                                v.silentFrames = 0;
                            }
                        }
                        else if (v.partials.count == 0 && v.keybedThumpLeft <= 0.0f && !hasSteal)
                        {
                            v.active = false;
                        }
                        if (!v.volEnv.active() && !hasSteal)
                            v.active = false;
                    }

                    float l = out * gL;
                    float r = out * gR;
                    if (std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f)
                    {
                        l += v.stealFadeL;
                        r += v.stealFadeR;
                        v.stealFadeL *= v.stealStep;
                        v.stealFadeR *= v.stealStep;
                    }
                    else
                    {
                        v.stealFadeL = 0.0f;
                        v.stealFadeR = 0.0f;
                    }
                    dstL[pos + i] += l;
                    dstR[pos + i] += r;
                    v.lastSampleL = l;
                    v.lastSampleR = r;
                }
            }
            else
            {
                for (int i = 0; i < slice; ++i)
                {
                    const float s = v.active
                        ? renderMelodicSample(v, patch, volDecCoeff, volRelCoeff, fltDecCoeff, fltRelCoeff)
                        : 0.0f;
                    float l = s * gL;
                    float r = s * gR;
                    if (std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f)
                    {
                        l += v.stealFadeL;
                        r += v.stealFadeR;
                        v.stealFadeL *= v.stealStep;
                        v.stealFadeR *= v.stealStep;
                    }
                    else
                    {
                        v.stealFadeL = 0.0f;
                        v.stealFadeR = 0.0f;
                    }
                    dstL[pos + i] += l;
                    dstR[pos + i] += r;
                    v.lastSampleL = l;
                    v.lastSampleR = r;
                }
            }

            pos += slice;
        }
    }

    void renderVoicesSlice(int offset, int frames, int outerFrames, const Patch& patch,
                           bool& touchedMel, bool& touchedDrum, bool& touchedSub,
                           bool& ahdsrReady, float& volDecCoeff, float& volRelCoeff,
                           float& fltDecCoeff, float& fltRelCoeff) noexcept
    {
        for (auto& v : melodic)
        {
            const bool hasSteal = std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f;
            if (!v.active && !hasSteal)
                continue;
            if (!touchedMel)
            {
                std::fill_n(melodicL.data(), outerFrames, 0.0f);
                std::fill_n(melodicR.data(), outerFrames, 0.0f);
                touchedMel = true;
            }
            if (!ahdsrReady)
            {
                volDecCoeff = 1.0f - std::exp(-4.6f * dt / std::max(0.03f, patch.volEnv.decaySec));
                volRelCoeff = 1.0f - std::exp(-5.5f * dt / std::max(0.03f, patch.volEnv.releaseSec));
                fltDecCoeff = 1.0f - std::exp(-4.6f * dt / std::max(0.03f, patch.fltEnv.decaySec));
                fltRelCoeff = 1.0f - std::exp(-5.5f * dt / std::max(0.03f, patch.fltEnv.releaseSec));
                ahdsrReady = true;
            }
            renderMelodicVoiceChunk(v, melodicL.data() + offset, melodicR.data() + offset, frames,
                                    patch, volDecCoeff, volRelCoeff, fltDecCoeff, fltRelCoeff);
        }

        for (auto& d : drums)
        {
            const bool hasSteal = std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f;
            if (!d.active && !hasSteal)
                continue;
            if (!touchedDrum)
            {
                std::fill_n(drumL.data(), outerFrames, 0.0f);
                std::fill_n(drumR.data(), outerFrames, 0.0f);
                touchedDrum = true;
            }
            renderDrumVoiceChunk(d, drumL.data() + offset, drumR.data() + offset, frames);
        }

        const bool subActive = sub808.active || std::abs(sub808.cutTail) > 1e-5f;
        if (subActive)
        {
            if (!touchedSub)
            {
                std::fill_n(subL.data(), outerFrames, 0.0f);
                std::fill_n(subR.data(), outerFrames, 0.0f);
                touchedSub = true;
            }
            float* sL = subL.data() + offset;
            float* sR = subR.data() + offset;
            for (int i = 0; i < frames; ++i)
            {
                const float s = render808Sample(patch);
                sL[i] = s;
                sR[i] = s;
            }
        }
    }

    void finishOuterChunk(float* outL, float* outR, int frames, const Patch& patch,
                          bool touchedMel, bool touchedDrum, bool touchedSub) noexcept
    {
        int activeMel = 0;
        for (const auto& v : melodic)
            if (v.active || std::abs(v.stealFadeL) > 1e-5f || std::abs(v.stealFadeR) > 1e-5f)
                ++activeMel;

        int activeDrums = 0;
        for (const auto& d : drums)
            if (d.active || std::abs(d.stealFadeL) > 1e-5f || std::abs(d.stealFadeR) > 1e-5f)
                ++activeDrums;

        // Drum room + tape glue bus runs ONCE per outer block (not per note sub-chunk)
        const bool wantRoom = patch.drum.roomMix > 0.0005f;
        const bool wantGlue = patch.drum.tapeGlue > 0.0005f;
        if (touchedDrum && wantRoom)
            drumBusTailFrames = static_cast<int>(0.85f * fs);
        if (!wantRoom && drumBusTailFrames > 0)
        {
            drumBusTailFrames = 0;
            effects.clearDrumRoom();
        }
        if ((touchedDrum && (wantRoom || wantGlue)) || drumBusTailFrames > 0)
        {
            if (!touchedDrum)
            {
                std::fill_n(drumL.data(), frames, 0.0f);
                std::fill_n(drumR.data(), frames, 0.0f);
                touchedDrum = true;
            }
            effects.processDrumBusBlock(drumL.data(), drumR.data(), frames, patch.drum);
            if (activeDrums == 0 && drumBusTailFrames > 0)
            {
                drumBusTailFrames = std::max(0, drumBusTailFrames - frames);
                if (drumBusTailFrames == 0 || (drumBusTailFrames < static_cast<int>(0.70f * fs) && effects.drumRoomEnergy() < 1e-5f))
                {
                    drumBusTailFrames = 0;
                    effects.clearDrumRoom();
                }
            }
        }

        // Sum only touched voice pools into output buffers (overwrite semantics per Engine.h)
        const int touchedMask = (touchedMel ? 1 : 0) | (touchedDrum ? 2 : 0) | (touchedSub ? 4 : 0);
        if (touchedMask == 0)
        {
            std::fill_n(outL, frames, 0.0f);
            std::fill_n(outR, frames, 0.0f);
        }
        else if (touchedMask == 1)
        {
            std::copy_n(melodicL.data(), frames, outL);
            std::copy_n(melodicR.data(), frames, outR);
        }
        else if (touchedMask == 2)
        {
            std::copy_n(drumL.data(), frames, outL);
            std::copy_n(drumR.data(), frames, outR);
        }
        else if (touchedMask == 4)
        {
            std::copy_n(subL.data(), frames, outL);
            std::copy_n(subR.data(), frames, outR);
        }
        else
        {
            for (int i = 0; i < frames; ++i)
            {
                const auto idx = static_cast<std::size_t>(i);
                float l = 0.0f;
                float r = 0.0f;
                if (touchedMel) { l += melodicL[idx]; r += melodicR[idx]; }
                if (touchedDrum) { l += drumL[idx]; r += drumR[idx]; }
                if (touchedSub) { l += subL[idx]; r += subR[idx]; }
                outL[i] = sanitize(l);
                outR[i] = sanitize(r);
            }
        }

        // Master FX chain runs ONCE per outer block
        effects.processBlock(outL, outR, frames, patch);

        // Scope ring buffer + lock-free telemetry updated ONCE per outer block
        scopeRing.pushBlock(outL, outR, frames);

        float pkL = 0.0f;
        float pkR = 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            pkL = std::max(pkL, std::abs(outL[i]));
            pkR = std::max(pkR, std::abs(outR[i]));
        }
        const float decay = std::exp(-static_cast<float>(frames) / (0.18f * fs));
        peakDecayL = std::max(pkL, peakDecayL * decay);
        peakDecayR = std::max(pkR, peakDecayR * decay);

        telemetryData.activeMelodicVoices.store(activeMel, std::memory_order_relaxed);
        telemetryData.activeDrumVoices.store(activeDrums, std::memory_order_relaxed);
        telemetryData.active808.store(sub808.active, std::memory_order_relaxed);
        telemetryData.peakLeft.store(peakDecayL, std::memory_order_relaxed);
        telemetryData.peakRight.store(peakDecayR, std::memory_order_relaxed);
        telemetryData.limiterGainReductionDb.store(effects.gainReduction(), std::memory_order_relaxed);
    }
};

Engine::Engine() : state(std::make_unique<State>()) {}
Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

void Engine::prepare(double sampleRate, int maxBlockSize)
{
    state->prepare(sampleRate, maxBlockSize);
}

void Engine::reset() noexcept
{
    state->reset();
}

void Engine::render(float* left, float* right, int frames, double bpm, const Patch& patch, bool /*offline*/,
                    std::span<const NoteEvent> notes, bool panic) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    if (!left || !right || frames <= 0)
        return;

    auto& s = *state;
    if (!s.prepared)
    {
        std::fill_n(left, frames, 0.0f);
        std::fill_n(right, frames, 0.0f);
        return;
    }

    if (panic)
        s.reset();

    // Release sustained voices when sustain pedal transitions from down to up
    if (s.prevSustainPedal && !patch.sustainPedal)
        s.releaseSustainedVoices();
    s.prevSustainPedal = patch.sustainPedal;

    s.effects.configure(patch, bpm);

    if (notes.empty() && !s.anyActiveVoice() && !s.effects.sounding() && s.drumBusTailFrames == 0)
    {
        std::fill_n(left, frames, 0.0f);
        std::fill_n(right, frames, 0.0f);
        const float decay = std::exp(-static_cast<float>(frames) / (0.18f * s.fs));
        s.peakDecayL *= decay;
        s.peakDecayR *= decay;
        if (s.peakDecayL < 1e-6f) s.peakDecayL = 0.0f;
        if (s.peakDecayR < 1e-6f) s.peakDecayR = 0.0f;
        s.telemetryData.activeMelodicVoices.store(0, std::memory_order_relaxed);
        s.telemetryData.activeDrumVoices.store(0, std::memory_order_relaxed);
        s.telemetryData.active808.store(false, std::memory_order_relaxed);
        s.telemetryData.peakLeft.store(s.peakDecayL, std::memory_order_relaxed);
        s.telemetryData.peakRight.store(s.peakDecayR, std::memory_order_relaxed);
        s.telemetryData.limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const std::size_t noteCount = std::min(notes.size(), maxNoteEventsPerBlock);
    bool useOrder = false;
    if (noteCount > 1)
    {
        int prevFrame = std::clamp(notes[0].frame, 0, frames - 1);
        for (std::size_t i = 1; i < noteCount; ++i)
        {
            const int curFrame = std::clamp(notes[i].frame, 0, frames - 1);
            if (curFrame < prevFrame)
            {
                useOrder = true;
                break;
            }
            prevFrame = curFrame;
        }
        if (useOrder)
        {
            for (std::size_t i = 0; i < noteCount; ++i)
                s.noteOrder[i] = static_cast<std::uint16_t>(i);
            // Zero-allocation stable insertion sort by clamped frame
            for (std::size_t i = 1; i < noteCount; ++i)
            {
                const std::uint16_t keyIdx = s.noteOrder[i];
                const int keyFrame = std::clamp(notes[keyIdx].frame, 0, frames - 1);
                std::size_t j = i;
                while (j > 0 && std::clamp(notes[s.noteOrder[j - 1]].frame, 0, frames - 1) > keyFrame)
                {
                    s.noteOrder[j] = s.noteOrder[j - 1];
                    --j;
                }
                s.noteOrder[j] = keyIdx;
            }
        }
    }

    auto noteAt = [&](std::size_t idx) noexcept -> const NoteEvent&
    {
        return notes[useOrder ? static_cast<std::size_t>(s.noteOrder[idx]) : idx];
    };
    auto noteFrameAt = [&](std::size_t idx) noexcept -> int
    {
        return std::clamp(noteAt(idx).frame, 0, frames - 1);
    };

    std::size_t noteIdx = 0;
    int outerPos = 0;
    while (outerPos < frames)
    {
        const int outerFrames = std::min(frames - outerPos, s.chunkCap);
        const int outerEnd = outerPos + outerFrames;

        bool touchedMel = false;
        bool touchedDrum = false;
        bool touchedSub = false;
        bool ahdsrReady = false;
        float volDecCoeff = 0.0f, volRelCoeff = 0.0f, fltDecCoeff = 0.0f, fltRelCoeff = 0.0f;

        int subPos = outerPos;
        while (subPos < outerEnd)
        {
            while (noteIdx < noteCount && noteFrameAt(noteIdx) <= subPos)
                s.handleNoteEvent(noteAt(noteIdx++), patch);

            const int nextEvent = (noteIdx < noteCount) ? std::min(outerEnd, noteFrameAt(noteIdx)) : outerEnd;
            const int sliceFrames = nextEvent - subPos;
            s.renderVoicesSlice(subPos - outerPos, sliceFrames, outerFrames, patch,
                                touchedMel, touchedDrum, touchedSub,
                                ahdsrReady, volDecCoeff, volRelCoeff, fltDecCoeff, fltRelCoeff);
            subPos += sliceFrames;
        }

        s.finishOuterChunk(left + outerPos, right + outerPos, outerFrames, patch,
                           touchedMel, touchedDrum, touchedSub);
        outerPos += outerFrames;
    }
}

bool Engine::sounding() const noexcept
{
    return state->anyActiveVoice() || state->effects.sounding() || state->drumBusTailFrames > 0;
}

double Engine::sampleRate() const noexcept
{
    return static_cast<double>(state->fs);
}

const ScopeRingBuffer& Engine::scope() const noexcept
{
    return state->scopeRing;
}

const EngineTelemetry& Engine::telemetry() const noexcept
{
    return state->telemetryData;
}
} // namespace musika::octaform
