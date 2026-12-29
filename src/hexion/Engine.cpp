// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Engine.h"
#include "Effects.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>
#include <numbers>

namespace musika::hexion
{
namespace
{
constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr int maxNotes = 16, subvoices = 36, maxHeld = 256, maxInternalBlock = 256, halfBandHist = 21;
constexpr double twoPow32 = 4294967296.0;

inline float fastClamp(float v, float lo, float hi) noexcept
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float fastLerp(float a, float b, float t) noexcept
{
    return a + t * (b - a);
}

inline float fastTanh(float x) noexcept
{
    if (x <= -4.97f) return -1.f;
    if (x >= 4.97f) return 1.f;
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return x * (945.f + 105.f * x2 + x4) / (945.f + 420.f * x2 + 15.f * x4);
}

inline std::uint32_t hzToPhaseInc(float hz, float internalRate) noexcept
{
    const double cycles = static_cast<double>(hz) / static_cast<double>(internalRate);
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(std::llround(cycles * twoPow32)));
}

inline float fastCurveValue(const Point* pts, int count, float time, int& hint) noexcept
{
    if (count <= 0) return 0.f;
    if (time <= pts[0].time)
    {
        hint = 0;
        return pts[0].value;
    }
    if (time >= pts[count - 1].time)
    {
        hint = count - 1;
        return pts[count - 1].value;
    }
    int idx = hint;
    if (idx < 0 || idx >= count - 1) idx = 0;
    while (idx > 0 && time < pts[idx].time) --idx;
    while (idx + 1 < count - 1 && time >= pts[idx + 1].time) ++idx;
    hint = idx;
    const auto& before = pts[idx];
    const auto& next = pts[idx + 1];
    const float uLinear = (time - before.time) / (next.time - before.time);
    if (uLinear <= 0.f) return before.value;
    if (uLinear >= 1.f) return next.value;
    float u = uLinear;
    if (next.tension != 0.f)
        u = next.tension > 0.f ? std::pow(u, 1.f + 4.f * next.tension)
                               : 1.f - std::pow(1.f - u, 1.f - 4.f * next.tension);
    return before.value + u * (next.value - before.value);
}

void forActive(unsigned mask, auto visit) noexcept
{
    for (; mask != 0; mask &= mask - 1)
        visit(std::countr_zero(mask));
}

inline float wrap(float phase) noexcept { return phase - std::floor(phase); }

inline float random(std::uint32_t& seed) noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed >> 8) * (1.f / 8388608.f) - 1.f;
}

inline float midiHz(int note) noexcept { return 440.f * std::exp2(static_cast<float>(note - 69) / 12.f); }

struct EnvState
{
    int envHint {};
    int lfoHint {};
    float relCorrection {};
    float relInvLen {};
    bool relCached {};
    bool finished {};
};

float evaluateStatic(const Articulation& a, float key, float velocity, float unison, float rnd) noexcept
{
    float result = 0.f;
    const std::array inputs { key, velocity, unison, rnd };
    constexpr std::array sources { art::key, art::velocity, art::unison, art::random };
    for (std::size_t k = 0; k < inputs.size(); ++k)
    {
        const auto& mapping = a.curves[static_cast<std::size_t>(sources[k])];
        if (mapping.depth != 0.f && !mapping.points.empty())
            result += mapping.depth * curveValue(mapping.points, inputs[k]);
    }
    return result;
}

float evaluateXy(const Articulation& a, float x, float y) noexcept
{
    float result = 0.f;
    const auto& mx = a.curves[art::x];
    if (mx.depth != 0.f && !mx.points.empty())
        result += mx.depth * curveValue(mx.points, x);
    const auto& my = a.curves[art::y];
    if (my.depth != 0.f && !my.points.empty())
        result += my.depth * curveValue(my.points, y);
    return result;
}

float evaluateDynamic(const Articulation& a, EnvState& es, double age, double beats,
                      double releaseAge, double releaseBeats, double globalSec, double globalBeats,
                      bool released, bool sharedPitch, bool pitch) noexcept
{
    float result = 0.f;
    const auto& env = a.curves[art::env];
    if (!env.points.empty() && env.depth != 0.f)
    {
        const auto envAge = sharedPitch ? (env.sync ? globalBeats : globalSec)
                                        : (env.sync ? beats : age);
        const auto release = env.sync ? releaseBeats : releaseAge;
        const bool isReleased = released && !sharedPitch;
        const bool inRelease = isReleased && env.sustain >= 0;
        const int sustainIdx = env.sustain;
        const auto* pts = env.points.data();
        const int nPts = static_cast<int>(env.points.size());
        const float sustainTime = sustainIdx >= 0 ? pts[sustainIdx].time : std::numeric_limits<float>::infinity();
        const bool hasLoop = (env.loopStart >= 0 && env.loopEnd > env.loopStart
                              && pts[env.loopEnd].time <= sustainTime);

        if (!isReleased && sustainIdx >= 0 && !hasLoop && static_cast<float>(envAge) >= sustainTime)
        {
            const float value = pts[sustainIdx].value;
            const float arp = pitch ? static_cast<float>(arpStep(env, sustainTime)) / 12.f : 0.f;
            result += env.depth * (value + arp);
            es.relCached = false;
            es.finished = false;
        }
        else
        {
            const float t = envelopeTime(env, static_cast<float>(envAge), static_cast<float>(release), isReleased);
            float value = fastCurveValue(pts, nPts, t, es.envHint);
            if (inRelease)
            {
                if (!es.relCached)
                {
                    const float atRelease = envelopeTime(env, static_cast<float>(std::max(0.0, envAge - release)), 0.f, false);
                    int tmpHint = 0;
                    es.relCorrection = fastCurveValue(pts, nPts, atRelease, tmpHint) - pts[sustainIdx].value;
                    es.relInvLen = 1.f / std::max(.001f, pts[nPts - 1].time - sustainTime);
                    es.relCached = true;
                }
                const float fade = fastClamp(1.f - static_cast<float>(release) * es.relInvLen, 0.f, 1.f);
                value += es.relCorrection * fade;
                es.finished = (t >= pts[nPts - 1].time) && (fade <= 0.f);
            }
            else
            {
                es.relCached = false;
                es.finished = isReleased && (t >= pts[nPts - 1].time);
            }
            result += env.depth * (value + (pitch ? static_cast<float>(arpStep(env, t)) / 12.f : 0.f));
        }
    }
    else
    {
        es.finished = released;
    }

    const auto& l = a.curves[art::lfo];
    if (l.depth != 0.f)
    {
        es.finished = false;
        const auto& p = a.lfo;
        const auto clock = p[lfo::global] != 0.f ? (p[lfo::sync] != 0.f ? globalBeats : globalSec)
                                                 : (p[lfo::sync] != 0.f ? beats : age);
        const auto cycles = clock * p[lfo::speed] + p[lfo::phase];
        auto phase = static_cast<float>(cycles - std::floor(cycles));
        const float midpoint = fastClamp(p[lfo::width] + .42f * p[lfo::skew], .03f, .97f);
        phase = phase < midpoint ? .5f * phase / midpoint : .5f + .5f * (phase - midpoint) / (1.f - midpoint);
        float wave = l.points.empty()
            ? std::sin(tau * phase)
            : fastCurveValue(l.points.data(), static_cast<int>(l.points.size()), phase, es.lfoHint);
        if (p[lfo::tension] != 0.f && wave != 0.f)
            wave = std::copysign(std::pow(std::abs(wave), std::exp2(2.f * p[lfo::tension])), wave);
        const float fade = p[lfo::attack] > 0.f ? std::min(1.f, static_cast<float>(age) / p[lfo::attack]) : 1.f;
        result += l.depth * wave * fade;
    }
    return result;
}

int sections(float slope) noexcept
{
    return (slope >= 3 ? 2 : static_cast<int>(slope) + 1);
}

float resonance(float res, float slope) noexcept
{
    const auto q = .52f + res * res * 9.f;
    return q * (slope == 3 ? .65f : slope == 4 ? 1.4f : 1.f);
}

float feedbackResonance(float res, float slope) noexcept
{
    return std::min(1.f, res * (slope == 3 ? .65f : slope == 4 ? 1.35f : 1.f));
}

engine::Biquad biquad(int kind, float frequency, float q, float gain, float rate) noexcept
{
    const auto w = tau * std::clamp(frequency, 5.f, .45f * rate) / rate;
    const auto s = std::sin(w), c = std::cos(w);
    const auto a = s / (2 * q);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1 + a, a1 = -2 * c, a2 = 1 - a;
    switch (kind)
    {
        case 4: b0 = a; b2 = -a; break;
        case 5: b0 = b2 = 1; b1 = -2 * c; break;
        case 6: b0 = b2 = (1 + c) * .5; b1 = -(1 + c); break;
        case 7: b0 = 1 - a; b1 = a1; b2 = 1 + a; break;
        case 8: case 9: case 10:
        {
            engine::EffectParameters values {};
            const auto band = kind - 8;
            values[3 * band] = frequency;
            values[3 * band + 1] = gain;
            values[3 * band + 2] = q;
            return engine::trackEqualizerBand(values, band, rate);
        }
        default: b0 = b2 = (1 - c) * .5; b1 = 1 - c; break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

struct FilterState
{
    struct Stage { float a {}, b {}; };
    struct BiquadStage { double a {}, b {}; };
    std::array<Stage, 6> stages {};
    std::array<BiquadStage, 6> biquadStages {};
    engine::Biquad coefficients;
    float frequency {}, q {}, rate {}, gain {}, g {}, r {}, ap {}, phaser {};
    int kind { -1 };

    void reset() noexcept
    {
        stages = {};
        biquadStages = {};
        phaser = 0.f;
        kind = -1;
    }

    void update(int type, float hz, float quality, float db, float internalRate) noexcept
    {
        if (kind == type && frequency == hz && q == quality && rate == internalRate && gain == db)
            return;
        if (kind != type)
        {
            stages = {};
            biquadStages = {};
            phaser = 0.f;
        }
        kind = type;
        frequency = hz;
        q = quality;
        rate = internalRate;
        gain = db;
        if (type == 0 || type == 11)
        {
            g = std::tan(.5f * tau * hz / rate);
            r = 1.f / (1.f + g * (g + 1.f / q));
        }
        else if (type == 1 || type == 2)
        {
            g = 1.f - std::exp(-tau * hz / rate);
        }
        else if (type == 12)
        {
            const auto t = std::tan(.5f * tau * hz / rate);
            ap = (1.f - t) / (1.f + t);
        }
        else
        {
            coefficients = biquad(type, hz, q, db, rate);
        }
    }

    void processBlockConst(float* buf, int count, int stageCount, float res) noexcept
    {
        auto* st = stages.data();
        switch (kind)
        {
            case 0:
            {
                const float gLoc = g, rLoc = r;
                for (int s = 0; s < count; ++s)
                {
                    float x = buf[s];
                    for (int i = 0; i < stageCount; ++i)
                    {
                        const float v1 = rLoc * (st[i].a + gLoc * (x - st[i].b));
                        const float v2 = st[i].b + gLoc * v1;
                        st[i].a = 2.f * v1 - st[i].a;
                        st[i].b = 2.f * v2 - st[i].b;
                        x = v2;
                    }
                    if (!(std::abs(x) <= 64.f))
                    {
                        stages = {};
                        x = 0.f;
                    }
                    buf[s] = x;
                }
                break;
            }
            case 11:
            {
                const float gLoc = g, rLoc = r, fb = res * .36f;
                for (int s = 0; s < count; ++s)
                {
                    float x = buf[s];
                    for (int i = 0; i < stageCount; ++i)
                    {
                        const float input = fastTanh(1.8f * x - fb * (fastTanh(st[i].b + .1f) - .099668f));
                        const float v1 = rLoc * (st[i].a + gLoc * (input - st[i].b));
                        const float v2 = st[i].b + gLoc * v1;
                        st[i].a = 2.f * v1 - st[i].a;
                        st[i].b = 2.f * v2 - st[i].b;
                        x = v2;
                    }
                    if (!(std::abs(x) <= 64.f))
                    {
                        stages = {};
                        x = 0.f;
                    }
                    buf[s] = x;
                }
                break;
            }
            case 1:
            case 2:
            {
                const float gLoc = g, fb = res * 2.f;
                const bool lp = (kind == 1);
                for (int s = 0; s < count; ++s)
                {
                    float x = buf[s];
                    for (int i = 0; i < stageCount; ++i)
                    {
                        const float input = fastTanh(x - fb * st[i].b);
                        st[i].a += gLoc * (input - st[i].a);
                        st[i].b += gLoc * (st[i].a - st[i].b);
                        x = lp ? st[i].b : (input - 2.f * st[i].a + st[i].b);
                    }
                    if (!(std::abs(x) <= 64.f))
                    {
                        stages = {};
                        x = 0.f;
                    }
                    buf[s] = x;
                }
                break;
            }
            case 12:
            {
                const float apLoc = ap, fb = .77f * res;
                const int allpassStages = 2 * stageCount;
                float ph = phaser;
                for (int s = 0; s < count; ++s)
                {
                    const float x = buf[s];
                    float y = x + fb * ph;
                    for (int i = 0; i < allpassStages; ++i)
                    {
                        const float next = st[i].a - apLoc * y;
                        st[i].a = y + apLoc * next;
                        y = next;
                    }
                    ph = y;
                    float out = .5f * (x + y);
                    if (!(std::abs(out) <= 64.f))
                    {
                        stages = {};
                        ph = 0.f;
                        out = 0.f;
                    }
                    buf[s] = out;
                }
                phaser = ph;
                break;
            }
            default:
            {
                const double b0 = coefficients.b0, b1 = coefficients.b1, b2 = coefficients.b2;
                const double a1 = coefficients.a1, a2 = coefficients.a2;
                auto* bs = biquadStages.data();
                for (int s = 0; s < count; ++s)
                {
                    double x = buf[s];
                    for (int i = 0; i < stageCount; ++i)
                    {
                        const double out = b0 * x + bs[i].a;
                        bs[i].a = b1 * x - a1 * out + bs[i].b;
                        bs[i].b = b2 * x - a2 * out;
                        x = out;
                    }
                    auto xf = static_cast<float>(x);
                    if (!(std::abs(xf) <= 64.f))
                    {
                        biquadStages = {};
                        xf = 0.f;
                    }
                    buf[s] = xf;
                }
                break;
            }
        }
    }

    void processBlockMod(float* buf, int start, int len, int type, float targetHz, float targetQ,
                         float targetDb, float targetFbRes, float prevFbRes, int stageCount, float internalRate) noexcept
    {
        if (kind != type)
            update(type, targetHz, targetQ, targetDb, internalRate);

        const float invLen = 1.f / static_cast<float>(len);
        float fb = prevFbRes;
        const float dFb = (targetFbRes - prevFbRes) * invLen;
        auto* st = stages.data();

        if (type == 0 || type == 11)
        {
            const float targetG = std::tan(.5f * tau * targetHz / internalRate);
            const float targetR = 1.f / (1.f + targetG * (targetG + 1.f / targetQ));
            const float dG = (targetG - g) * invLen;
            const float dR = (targetR - r) * invLen;
            float gLoc = g, rLoc = r;
            const bool mango = (type == 11);
            for (int s = start; s < start + len; ++s)
            {
                gLoc += dG;
                rLoc += dR;
                fb += dFb;
                float x = buf[s];
                for (int i = 0; i < stageCount; ++i)
                {
                    const float input = mango ? fastTanh(1.8f * x - fb * .36f * (fastTanh(st[i].b + .1f) - .099668f)) : x;
                    const float v1 = rLoc * (st[i].a + gLoc * (input - st[i].b));
                    const float v2 = st[i].b + gLoc * v1;
                    st[i].a = 2.f * v1 - st[i].a;
                    st[i].b = 2.f * v2 - st[i].b;
                    x = v2;
                }
                if (!(std::abs(x) <= 64.f)) { stages = {}; x = 0.f; }
                buf[s] = x;
            }
            g = targetG;
            r = targetR;
        }
        else if (type == 1 || type == 2)
        {
            const float targetG = 1.f - std::exp(-tau * targetHz / internalRate);
            const float dG = (targetG - g) * invLen;
            float gLoc = g;
            const bool lp = (type == 1);
            for (int s = start; s < start + len; ++s)
            {
                gLoc += dG;
                fb += dFb;
                float x = buf[s];
                for (int i = 0; i < stageCount; ++i)
                {
                    const float input = fastTanh(x - fb * 2.f * st[i].b);
                    st[i].a += gLoc * (input - st[i].a);
                    st[i].b += gLoc * (st[i].a - st[i].b);
                    x = lp ? st[i].b : (input - 2.f * st[i].a + st[i].b);
                }
                if (!(std::abs(x) <= 64.f)) { stages = {}; x = 0.f; }
                buf[s] = x;
            }
            g = targetG;
        }
        else if (type == 12)
        {
            const float t = std::tan(.5f * tau * targetHz / internalRate);
            const float targetAp = (1.f - t) / (1.f + t);
            const float dAp = (targetAp - ap) * invLen;
            float apLoc = ap, ph = phaser;
            const int allpassStages = 2 * stageCount;
            for (int s = start; s < start + len; ++s)
            {
                apLoc += dAp;
                fb += dFb;
                const float x = buf[s];
                float y = x + .77f * fb * ph;
                for (int i = 0; i < allpassStages; ++i)
                {
                    const float next = st[i].a - apLoc * y;
                    st[i].a = y + apLoc * next;
                    y = next;
                }
                ph = y;
                float out = .5f * (x + y);
                if (!(std::abs(out) <= 64.f)) { stages = {}; ph = 0.f; out = 0.f; }
                buf[s] = out;
            }
            ap = targetAp;
            phaser = ph;
        }
        else
        {
            const auto targetC = biquad(type, targetHz, targetQ, targetDb, internalRate);
            const double invD = 1.0 / static_cast<double>(len);
            double b0 = coefficients.b0, b1 = coefficients.b1, b2 = coefficients.b2;
            double a1 = coefficients.a1, a2 = coefficients.a2;
            const double dB0 = (targetC.b0 - b0) * invD, dB1 = (targetC.b1 - b1) * invD, dB2 = (targetC.b2 - b2) * invD;
            const double dA1 = (targetC.a1 - a1) * invD, dA2 = (targetC.a2 - a2) * invD;
            auto* bs = biquadStages.data();
            for (int s = start; s < start + len; ++s)
            {
                b0 += dB0; b1 += dB1; b2 += dB2; a1 += dA1; a2 += dA2;
                double x = buf[s];
                for (int i = 0; i < stageCount; ++i)
                {
                    const double out = b0 * x + bs[i].a;
                    bs[i].a = b1 * x - a1 * out + bs[i].b;
                    bs[i].b = b2 * x - a2 * out;
                    x = out;
                }
                auto xf = static_cast<float>(x);
                if (!(std::abs(xf) <= 64.f)) { biquadStages = {}; xf = 0.f; }
                buf[s] = xf;
            }
            coefficients = targetC;
        }
        frequency = targetHz;
        q = targetQ;
        gain = targetDb;
        rate = internalRate;
    }
};

class FractionalString
{
public:
    void prepare(int minLength)
    {
        const int pow2 = static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::max(16, minLength))));
        if (pow2 != size)
        {
            ring = std::make_unique_for_overwrite<float[]>(static_cast<std::size_t>(pow2));
            size = pow2;
            mask = pow2 - 1;
        }
        reset();
    }
    void reset() noexcept { head = filled = 0; last = next = 0.f; }

    void stepHostFrame(float frequency, float damp, float hostRate, std::uint32_t& seed,
                       float& outLast, float& outNext) noexcept
    {
        last = next;
        const float maxLag = static_cast<float>(size - 2);
        const float absF = std::abs(frequency);
        const float lag = fastClamp(hostRate / (absF > 8.f ? absF : 8.f), 2.f, maxLag);
        const int base = static_cast<int>(lag);
        if (filled < base + 1)
        {
            next = random(seed) * .8f;
        }
        else
        {
            const auto* r = ring.get();
            const float low = r[(head - base) & mask];
            const float high = r[(head - base - 1) & mask];
            const float fraction = lag - static_cast<float>(base);
            const float center = low + fraction * (high - low);
            const float prevSample = r[(head - base + 1) & mask];
            const float nextSample = filled > base + 1 ? r[(head - base - 2) & mask] : high;
            const float n0 = prevSample + fraction * (low - prevSample);
            const float n1 = high + fraction * (nextSample - high);
            const float neighbors = .5f * (n0 + n1);
            next = center + (.65f * damp) * (neighbors - center);
            next *= 1.f - (.00035f + .013f * damp * damp);
        }
        ring[static_cast<std::size_t>(head)] = next;
        head = (head + 1) & mask;
        if (filled < size) ++filled;
        outLast = last;
        outNext = next;
    }

private:
    std::unique_ptr<float[]> ring;
    int size {}, mask {}, head {}, filled {};
    float last {}, next {};
};

constexpr std::array<float, 23> halfBandTaps()
{
    std::array<float, 23> taps {};
    constexpr int center = 23 / 2;
    float sum = 0.f;
    for (int i = 0; i < center; i += 2)
    {
        const auto distance = static_cast<float>(i - center);
        const auto windowPhase = tau * static_cast<float>(i) / 22.f;
        const auto sinc = std::sin(.25f * tau * distance) / (.5f * tau * distance);
        taps[static_cast<std::size_t>(i)] = sinc * (.42f - .5f * std::cos(windowPhase) + .08f * std::cos(2.f * windowPhase));
        sum += taps[static_cast<std::size_t>(i)];
    }
    for (auto& tap : taps) tap *= .25f / sum;
    return taps;
}

void decimateChannel(float* buf, int inputCount, std::array<float, halfBandHist>& hist,
                     const std::array<float, 23>& taps, float* scratch) noexcept
{
    std::memcpy(scratch, hist.data(), static_cast<std::size_t>(halfBandHist) * sizeof(float));
    std::memcpy(scratch + halfBandHist, buf, static_cast<std::size_t>(inputCount) * sizeof(float));
    const float t0 = taps[0], t2 = taps[2], t4 = taps[4], t6 = taps[6], t8 = taps[8], t10 = taps[10];
    const int outCount = inputCount >> 1;
    for (int k = 0; k < outCount; ++k)
    {
        const float* p = scratch + 2 * k;
        buf[k] = .5f * p[11]
            + t0 * (p[0] + p[22])
            + t2 * (p[2] + p[20])
            + t4 * (p[4] + p[18])
            + t6 * (p[6] + p[16])
            + t8 * (p[8] + p[14])
            + t10 * (p[10] + p[12]);
    }
    std::memcpy(hist.data(), scratch + inputCount, static_cast<std::size_t>(halfBandHist) * sizeof(float));
}

struct Note
{
    NoteEvent event;
    std::array<int, 9> sub {};
    int count {};
    unsigned ageOrder {};
    double age {}, beats {}, release {}, releaseBeats {};
    float currentPitch {}, targetPitch {}, random {};
    bool slideActive { false };
    float slideStartPitch {}, slideStartPan {}, slideTargetPan {};
    double slideElapsedSec {}, slideDurationSec { 0.05 };
    bool releasing {};
    int silentHostFrames {};
    Stereo lastOut {};
    std::array<std::array<FilterState, filters>, 2> noteFilter {};
};

struct Modulation
{
    std::array<std::array<float, 6>, operators> osc {};
    std::array<std::array<float, 4>, filters> filt {};
};

struct SubVoice
{
    std::array<std::uint32_t, operators> phaseU32 {};
    std::array<float, operators> previous {}, soften {};
    std::array<FractionalString, operators> string;
    std::array<FilterState, filters> filter;
    std::array<std::array<EnvState, 6>, operators> oscEnv {};
    std::array<std::array<EnvState, 4>, filters> filtEnv {};
    Modulation staticMod {}, xyMod {};
    float unison {}, rateScale { 1.f }, detune {}, detuneRatio { 1.f }, weight {}, pan {};
    float cachedPitch { std::numeric_limits<float>::infinity() }, baseHz {};
    uint64_t staticRevision {};
    int staticPitch { -1 };
    float staticVelocity { -1.f };
    bool active {};
    std::uint32_t seed { 1 };

    void configure(const Patch& patch, float spread, int index, int count) noexcept
    {
        const auto& g = patch.global;
        unison = spread;
        rateScale = 1.f + unison * g[main::env] * .6f;
        const bool subOctave = index % 2 != 0 && g[main::sub] > 0;
        detune = unison * g[main::detune] / 100.f - (subOctave ? 12.f : 0.f);
        detuneRatio = std::exp2(detune / 12.f);
        weight = (1.f - .65f * std::abs(unison) * (1.f - g[main::volume]))
            * (subOctave ? g[main::sub] : 1.f) / std::sqrt(static_cast<float>(count));
        pan = unison * g[main::pan];
        cachedPitch = std::numeric_limits<float>::infinity();
        staticRevision = 0;
    }

    void start(const Patch& patch, float spread, double globalSeconds, float noteHz, std::uint32_t noiseSeed) noexcept
    {
        active = true;
        previous = soften = {};
        for (auto& f : filter) f.reset();
        oscEnv = {};
        filtEnv = {};
        staticRevision = 0;
        cachedPitch = std::numeric_limits<float>::infinity();
        seed = noiseSeed;
        for (int i = 0; i < operators; ++i)
        {
            const auto& p = patch.osc[i].values;
            const auto free = p[op::global] != 0.f ? globalSeconds * (noteHz * p[op::ratio] + p[op::offset]) : 0.0;
            const float ph = wrap(p[op::phase] + static_cast<float>(free - std::floor(free)) + spread * patch.global[main::phase]);
            phaseU32[i] = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::llround(static_cast<double>(ph) * twoPow32)));
            string[i].reset();
        }
    }

    void refreshStatic(const Patch& patch, const Note& note) noexcept
    {
        if (staticRevision == patch.revision && staticPitch == note.event.pitch && staticVelocity == note.event.velocity)
            return;
        const float keyNorm = static_cast<float>(note.event.pitch) / 127.f;
        const float vel = note.event.velocity;
        const float uniNorm = .5f * (unison + 1.f);
        const float rnd = note.random;
        for (int oi = 0; oi < patch.activeOpCount; ++oi)
        {
            const int i = patch.activeOps[oi];
            forActive(patch.oscStaticArtMask[i], [&](int j)
            {
                staticMod.osc[i][j] = evaluateStatic(patch.osc[i].articulation[j], keyNorm, vel, uniNorm, rnd);
            });
            for (int j = 0; j < 6; ++j)
            {
                if (!(patch.oscStaticArtMask[i] & (1u << j)))
                    staticMod.osc[i][j] = 0.f;
                oscEnv[i][j].relCached = false;
            }
        }
        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
        {
            const int i = patch.activeFilters[fi];
            forActive(patch.filterStaticArtMask[i], [&](int j)
            {
                staticMod.filt[i][j] = evaluateStatic(patch.filter[i].articulation[j], keyNorm, vel, uniNorm, rnd);
            });
            for (int j = 0; j < 4; ++j)
            {
                if (!(patch.filterStaticArtMask[i] & (1u << j)))
                    staticMod.filt[i][j] = 0.f;
                filtEnv[i][j].relCached = false;
            }
        }
        staticRevision = patch.revision;
        staticPitch = note.event.pitch;
        staticVelocity = note.event.velocity;
    }
};
} // namespace

struct Engine::State
{
    Effects effects;
    std::array<Note, maxNotes> voices {};
    std::array<SubVoice, subvoices> subs {};
    std::array<NoteEvent, maxHeld> held {};
    int heldCount {};
    std::array<std::array<std::array<float, halfBandHist>, 4>, 6> decimatorHist {};
    const std::array<float, 23> taps = halfBandTaps();
    std::uint32_t seed { 0xe9c4d631u };
    unsigned order {};
    int logFactor {}, factor { 1 };
    int decimatorOutTail {}, decimatorFxTail {};
    float hostRate { 48000.f }, internalRate { 48000.f }, x {}, y {};
    double elapsed {}, elapsedBeats {}, pitchClock {}, pitchBeats {};
    float master {}, masterGoal {};
    float beatIncrement {};
    float releaseLimit { .22f }, softenPole {}, glidePole {}, macroPole {}, levelPole {};
    bool inMono {}, anyVoice {}, hq {}, prepared {};
    uint64_t lastRevision {};
    double lastBpm {};
    std::array<float, 6> lastUnison {};
    Stereo stealClick {};

    // Pre-allocated L1-friendly scratch buffers (zero allocations in render)
    alignas(32) std::array<float, maxInternalBlock> busOutL {}, busOutR {}, busFxL {}, busFxR {};
    alignas(32) std::array<float, maxInternalBlock> masterBlock {}, xBlock {}, yBlock {};
    alignas(32) std::array<float, maxInternalBlock> notePitchHz {}, filtBuf {}, serialBuf {};
    alignas(32) std::array<std::array<float, maxInternalBlock>, filters> filtSumL {}, filtSumR {};
    alignas(32) std::array<float, maxInternalBlock> filtSerialL {}, filtSerialR {};
    alignas(32) std::array<float, maxInternalBlock + halfBandHist> halfBandScratch {};
    alignas(32) std::array<std::array<float, maxInternalBlock>, operators> opAudio {};
    alignas(32) std::array<std::array<std::array<float, maxInternalBlock>, 6>, operators> oscMod {}, sharedOscMod {};
    alignas(32) std::array<std::array<std::array<float, maxInternalBlock>, 4>, filters> filtMod {}, sharedFiltMod {};
    std::array<std::array<bool, 6>, operators> oscDynActive {}, sharedOscDynActive {};
    std::array<std::array<bool, 4>, filters> filtDynActive {}, sharedFiltDynActive {};

    static float spread(int index, int count) noexcept
    {
        return count == 1 ? 0.f : 2.f * static_cast<float>(index) / static_cast<float>(count - 1) - 1.f;
    }

    void clear() noexcept
    {
        for (auto& sub : subs) sub.active = false;
        voices = {};
        heldCount = 0;
        decimatorHist = {};
        decimatorOutTail = decimatorFxTail = 0;
        stealClick = {};
        effects.reset();
        anyVoice = false;
    }

    void remove(Note& note) noexcept
    {
        for (int i = 0; i < note.count; ++i)
            subs[static_cast<std::size_t>(note.sub[i])].active = false;
        note = {};
    }

    Note& victim() noexcept
    {
        return *std::min_element(voices.begin(), voices.end(), [](const Note& a, const Note& b)
        {
            if ((a.count == 0) != (b.count == 0)) return a.count == 0;
            if (a.releasing != b.releasing) return a.releasing;
            return a.ageOrder < b.ageOrder;
        });
    }

    void start(const NoteEvent& event, const Patch& patch) noexcept
    {
        const auto count = static_cast<int>(patch.global[main::order]);
        auto& note = victim();
        if (note.count > 0)
        {
            stealClick.left += note.lastOut.left;
            stealClick.right += note.lastOut.right;
        }
        remove(note);
        auto available = static_cast<int>(std::count_if(subs.begin(), subs.end(), [](const SubVoice& v) { return !v.active; }));
        while (available < count)
        {
            auto* oldest = static_cast<Note*>(nullptr);
            for (auto& candidate : voices)
                if (candidate.count > 0 && (oldest == nullptr || (candidate.releasing != oldest->releasing
                        ? candidate.releasing : candidate.ageOrder < oldest->ageOrder)))
                    oldest = &candidate;
            if (oldest == nullptr) return;
            available += oldest->count;
            stealClick.left += oldest->lastOut.left;
            stealClick.right += oldest->lastOut.right;
            remove(*oldest);
        }
        if (!anyVoice) pitchClock = pitchBeats = 0.0;
        anyVoice = true;
        note.event = event;
        note.count = count;
        note.ageOrder = ++order;
        note.beats = event.elapsedBeats;
        note.age = beatIncrement > 0.f ? note.beats / (beatIncrement * internalRate) : 0.0;
        note.targetPitch = static_cast<float>(event.pitch) + event.finePitchSemi;
        if (event.isPortamento && std::abs(event.portaFromPitch - note.targetPitch) > 1.0e-4f)
        {
            note.currentPitch = event.portaFromPitch;
            note.slideActive = true;
            note.slideStartPitch = event.portaFromPitch;
            note.slideStartPan = event.pan;
            note.slideTargetPan = event.pan;
            note.slideElapsedSec = 0.0;
            note.slideDurationSec = std::max(0.005, event.slideDurationSec);
        }
        else
        {
            note.currentPitch = note.targetPitch;
            note.slideActive = false;
        }
        note.random = .5f * (random(seed) + 1.f);
        note.silentHostFrames = 0;
        note.lastOut = {};
        for (int i = 0, taken = 0; taken < count; ++i)
        {
            auto& sub = subs[static_cast<std::size_t>(i)];
            if (sub.active) continue;
            note.sub[taken] = i;
            random(seed);
            const auto phaseSpread = spread(taken, count) * .5f * static_cast<float>(count - 1) / static_cast<float>(count);
            sub.configure(patch, spread(taken, count), taken, count);
            sub.start(patch, phaseSpread, elapsed, 440.f * std::exp2((note.currentPitch - 69.f) / 12.f), seed);
            ++taken;
        }
    }

    void note(const NoteEvent& event, const Patch& patch) noexcept
    {
        if (event.isSlide)
        {
            const float destPitch = static_cast<float>(event.pitch) + event.finePitchSemi;
            const double durSec = std::max(0.005, event.slideDurationSec);
            for (auto& voice : voices)
            {
                if (voice.count > 0 && !voice.releasing && voice.event.colorGroup == event.colorGroup)
                {
                    voice.slideActive = true;
                    voice.slideStartPitch = voice.currentPitch;
                    voice.targetPitch = destPitch;
                    voice.slideStartPan = voice.event.pan;
                    voice.slideTargetPan = event.pan;
                    voice.slideElapsedSec = 0.0;
                    voice.slideDurationSec = durSec;
                }
            }
            return;
        }
        const auto end = held.begin() + heldCount;
        const auto found = std::find_if(held.begin(), end, [&](const NoteEvent& n) { return n.id == event.id; });
        if (found != end)
        {
            std::move(found + 1, end, found);
            --heldCount;
        }
        if (event.velocity > 0.f)
        {
            if (heldCount == maxHeld)
            {
                std::move(held.begin() + 1, held.end(), held.begin());
                --heldCount;
            }
            held[static_cast<std::size_t>(heldCount++)] = event;
        }
        if (inMono)
        {
            const auto active = std::find_if(voices.begin(), voices.end(), [](const Note& n) { return n.count > 0 && !n.releasing; });
            if (heldCount == 0)
            {
                if (active != voices.end()) active->releasing = true;
            }
            else if (active == voices.end())
                start(held[static_cast<std::size_t>(heldCount - 1)], patch);
            else
            {
                active->event = held[static_cast<std::size_t>(heldCount - 1)];
                active->targetPitch = static_cast<float>(active->event.pitch) + active->event.finePitchSemi;
                active->slideActive = false;
            }
            return;
        }
        for (auto& voice : voices)
            if (voice.count > 0 && voice.event.id == event.id)
                voice.releasing = true;
        if (event.velocity > 0.f) start(event, patch);
    }

    void configure(const Patch& patch, bool offline, double bpm) noexcept
    {
        const auto quality = static_cast<int>(patch.global[offline ? main::render : main::draft]);
        const auto highQuality = patch.global[offline ? main::hqRender : main::hqDraft] != 0.f;
        if (lastRevision == patch.revision && lastBpm == bpm && logFactor == quality && hq == highQuality)
            return;
        if (quality != logFactor)
        {
            decimatorHist = {};
            decimatorOutTail = decimatorFxTail = 0;
        }
        logFactor = quality;
        factor = factors[static_cast<std::size_t>(quality)];
        internalRate = hostRate * static_cast<float>(factor);
        const auto switchedMode = inMono != (patch.global[main::mono] != 0.f);
        inMono = patch.global[main::mono] != 0.f;
        beatIncrement = static_cast<float>(bpm / 60.0) / internalRate;
        hq = highQuality;
        masterGoal = std::pow(10.f, patch.global[main::level] / 20.f);
        if (lastRevision == 0)
        {
            master = masterGoal;
            x = patch.global[main::x];
            y = patch.global[main::y];
        }
        softenPole = 1.f - std::exp(-tau * 950.f / internalRate);
        const auto glide = patch.global[main::glide];
        glidePole = glide > 0.f && inMono ? 1.f - std::exp(-3000.f / (glide * internalRate)) : 1.f;
        macroPole = 1.f - std::exp(-1.f / (.015f * hostRate));
        levelPole = 1.f - std::exp(-1.f / (.008f * hostRate));

        releaseLimit = .16f;
        const auto addRelease = [&](const auto& articulations)
        {
            for (const auto& a : articulations)
            {
                const auto& env = a.curves[art::env];
                if (env.depth == 0.f || env.sustain < 0) continue;
                const auto length = env.points.back().time - env.points[static_cast<std::size_t>(env.sustain)].time;
                const auto seconds = env.sync ? length * static_cast<float>(60.0 / bpm) : length;
                releaseLimit = std::max(releaseLimit, seconds + .008f);
            }
        };
        for (int oi = 0; oi < patch.activeOpCount; ++oi)
            addRelease(patch.osc[patch.activeOps[oi]].articulation);
        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
            addRelease(patch.filter[patch.activeFilters[fi]].articulation);

        const std::array curUnison {
            patch.global[main::order], patch.global[main::pan], patch.global[main::volume],
            patch.global[main::detune], patch.global[main::sub], patch.global[main::env]
        };
        if (lastRevision == 0 || curUnison != lastUnison)
        {
            for (const auto& voice : voices)
                for (int i = 0; i < voice.count; ++i)
                    subs[static_cast<std::size_t>(voice.sub[i])].configure(patch, spread(i, voice.count), i, voice.count);
            lastUnison = curUnison;
        }
        if (switchedMode && heldCount > 0)
        {
            for (auto& voice : voices) remove(voice);
            const auto first = inMono ? heldCount - 1 : 0;
            for (int i = first; i < heldCount; ++i) start(held[static_cast<std::size_t>(i)], patch);
        }
        lastRevision = patch.revision;
        lastBpm = bpm;
    }

    // Fill strided modulation trajectory into outBuf[0..activeSlices-1] using a single evaluation per stride.
    // Returns true if all evaluated envelope curves have finished (for silent-voice auto-cull).
    bool fillModTrajectory(float* outBuf, const Articulation& a, EnvState& es,
                           float staticVal, bool hasDyn, bool hasXy, bool xyStationary, float xyConst,
                           const Note& note, float rateScale, int activeSlices,
                           bool sharedPitch, bool pitch, bool clampOutput = true) const noexcept
    {
        if (!hasDyn && !(hasXy && !xyStationary))
        {
            // Constant across the chunk; callers only read outBuf when dynActive[target] is true.
            es.finished = note.releasing;
            return es.finished;
        }

        const int stride = hq
            ? (hasDyn ? std::max(factor, 1) : factor)
            : (hasDyn ? std::min(activeSlices, 16 * factor) : factor);

        const double dtSlice = 1.0 / static_cast<double>(internalRate);
        const double dAge = static_cast<double>(rateScale) * dtSlice;
        const double dBeat = static_cast<double>(rateScale) * static_cast<double>(beatIncrement);
        const double invHost = 1.0 / static_cast<double>(hostRate);
        const double hostBeatStep = static_cast<double>(factor) * static_cast<double>(beatIncrement);

        auto evalAt = [&](int s) noexcept -> float
        {
            const int hf = s / factor;
            const double gSec = sharedPitch ? (pitchClock + static_cast<double>(s) * dtSlice)
                                            : (elapsed + static_cast<double>(hf) * invHost);
            const double gBeat = sharedPitch ? (pitchBeats + static_cast<double>(s) * static_cast<double>(beatIncrement))
                                             : (elapsedBeats + static_cast<double>(hf) * hostBeatStep);
            float dyn = 0.f;
            if (hasDyn)
            {
                dyn = evaluateDynamic(a, es,
                                      note.age + static_cast<double>(s) * dAge,
                                      note.beats + static_cast<double>(s) * dBeat,
                                      note.release + static_cast<double>(s) * dAge,
                                      note.releaseBeats + static_cast<double>(s) * dBeat,
                                      gSec, gBeat, note.releasing, sharedPitch, pitch);
            }
            else
            {
                es.finished = note.releasing;
            }
            const float xyV = hasXy ? (xyStationary ? xyConst : evaluateXy(a, xBlock[hf], yBlock[hf])) : 0.f;
            const float sum = staticVal + xyV + dyn;
            return clampOutput ? fastClamp(sum, -4.f, 4.f) : sum;
        };

        if (stride <= 1)
        {
            for (int s = 0; s < activeSlices; ++s)
                outBuf[s] = evalAt(s);
            return es.finished;
        }

        float cur = evalAt(0);
        int pos = 0;
        while (pos < activeSlices)
        {
            const int step = std::min(stride, activeSlices - pos);
            if (step == 1)
            {
                outBuf[pos] = cur;
                break;
            }
            const float next = evalAt(pos + step);
            const float delta = (next - cur) / static_cast<float>(step);
            float v = cur;
            for (int k = 0; k < step; ++k)
            {
                outBuf[pos + k] = v;
                v += delta;
            }
            cur = next;
            pos += step;
        }
        return es.finished;
    }

    void renderChunk(float* outLeft, float* outRight, int chunkFrames, const Patch& patch) noexcept
    {
        const int chunkSlices = chunkFrames * factor;

        // Precompute host-rate master, X, Y trajectories
        const float targetX = patch.global[main::x];
        const float targetY = patch.global[main::y];
        const bool xyStationary = std::abs(targetX - x) < 1e-6f && std::abs(targetY - y) < 1e-6f;
        if (xyStationary)
        {
            x = targetX;
            y = targetY;
        }
        const bool masterStationary = std::abs(masterGoal - master) < 1e-6f;
        if (masterStationary)
            master = masterGoal;

        for (int f = 0; f < chunkFrames; ++f)
        {
            if (!xyStationary)
            {
                x += macroPole * (targetX - x);
                y += macroPole * (targetY - y);
            }
            xBlock[f] = x;
            yBlock[f] = y;
            if (!masterStationary)
                master += levelPole * (masterGoal - master);
            masterBlock[f] = master;
        }

        // Check active voices
        anyVoice = false;
        for (const auto& v : voices)
        {
            if (v.count > 0)
            {
                anyVoice = true;
                break;
            }
        }

        const bool fxNeededByEffects = effects.needsFxBus();
        const bool needFxSlices = (patch.hasFxSend && fxNeededByEffects) || decimatorFxTail > 0;
        const bool needOutSlices = patch.hasDirectOut || decimatorOutTail > 0;

        if (!anyVoice && decimatorOutTail == 0 && decimatorFxTail == 0)
        {
            std::fill_n(busOutL.data(), chunkFrames, 0.f);
            std::fill_n(busOutR.data(), chunkFrames, 0.f);
            std::fill_n(busFxL.data(), chunkFrames, 0.f);
            std::fill_n(busFxR.data(), chunkFrames, 0.f);
            for (int f = 0; f < chunkFrames; ++f)
            {
                if (std::abs(stealClick.left) <= 1e-6f && std::abs(stealClick.right) <= 1e-6f)
                {
                    stealClick = {};
                    break;
                }
                stealClick.left *= .92f;
                stealClick.right *= .92f;
                busOutL[f] += stealClick.left;
                busOutR[f] += stealClick.right;
            }
            effects.processBlock(outLeft, outRight, busOutL.data(), busOutR.data(),
                                 busFxL.data(), busFxR.data(), masterBlock.data(), chunkFrames, patch);
            elapsed += static_cast<double>(chunkFrames) / static_cast<double>(hostRate);
            elapsedBeats += static_cast<double>(chunkSlices) * static_cast<double>(beatIncrement);
            return;
        }

        if (anyVoice)
        {
            decimatorOutTail = (logFactor != 0 && patch.hasDirectOut) ? 23 : 0;
            decimatorFxTail = (logFactor != 0 && patch.hasFxSend) ? 23 : 0;
        }
        else
        {
            decimatorOutTail = std::max(0, decimatorOutTail - chunkFrames);
            decimatorFxTail = std::max(0, decimatorFxTail - chunkFrames);
        }

        if (needOutSlices)
        {
            std::fill_n(busOutL.data(), chunkSlices, 0.f);
            std::fill_n(busOutR.data(), chunkSlices, 0.f);
        }
        else
        {
            std::fill_n(busOutL.data(), chunkFrames, 0.f);
            std::fill_n(busOutR.data(), chunkFrames, 0.f);
        }

        if (needFxSlices)
        {
            std::fill_n(busFxL.data(), chunkSlices, 0.f);
            std::fill_n(busFxR.data(), chunkSlices, 0.f);
        }
        else
        {
            std::fill_n(busFxL.data(), chunkFrames, 0.f);
            std::fill_n(busFxR.data(), chunkFrames, 0.f);
        }

        if (anyVoice)
        {
            const float onsetBase = patch.global[main::soften];
            const float xCur = xBlock[0], yCur = yBlock[0];
            const bool sharedPitchGlobal = patch.global[main::globalPitch] != 0.f;
            const bool canShareUnison = (patch.global[main::env] == 0.f);

            for (auto& note : voices)
            {
                if (note.count == 0) continue;

                int activeSlices = chunkSlices;
                bool willExpire = false;
                if (note.releasing)
                {
                    const double remSec = static_cast<double>(releaseLimit) - note.release;
                    if (remSec <= 0.0)
                    {
                        remove(note);
                        continue;
                    }
                    const int maxSlices = static_cast<int>(std::ceil(remSec * static_cast<double>(internalRate)));
                    if (maxSlices <= chunkSlices)
                    {
                        activeSlices = std::max(1, maxSlices);
                        willExpire = true;
                    }
                }

                // Note-level slide / portamento / mono-glide pitch precomputation
                const float targetPitch = note.targetPitch;
                const bool monoGliding = !note.slideActive && (glidePole < 1.f) && (std::abs(targetPitch - note.currentPitch) > 1e-6f);
                const bool gliding = note.slideActive || monoGliding;
                if (!gliding)
                {
                    note.currentPitch = targetPitch;
                }
                else if (note.slideActive)
                {
                    const double dtSlice = 1.0 / static_cast<double>(internalRate);
                    float p = note.currentPitch;
                    for (int s = 0; s < activeSlices; ++s)
                    {
                        note.slideElapsedSec += dtSlice;
                        const float alpha = fastClamp(static_cast<float>(note.slideElapsedSec / std::max(0.001, note.slideDurationSec)), 0.f, 1.f);
                        p = fastLerp(note.slideStartPitch, targetPitch, alpha);
                        notePitchHz[s] = 440.f * std::exp2((p - 69.f) / 12.f);
                    }
                    note.currentPitch = p;
                    const float endAlpha = fastClamp(static_cast<float>(note.slideElapsedSec / std::max(0.001, note.slideDurationSec)), 0.f, 1.f);
                    note.event.pan = fastLerp(note.slideStartPan, note.slideTargetPan, endAlpha);
                    if (note.slideElapsedSec >= note.slideDurationSec)
                    {
                        note.currentPitch = targetPitch;
                        note.event.pan = note.slideTargetPan;
                        note.slideActive = false;
                    }
                }
                else
                {
                    float p = note.currentPitch;
                    for (int s = 0; s < activeSlices; ++s)
                    {
                        p += glidePole * (targetPitch - p);
                        notePitchHz[s] = 440.f * std::exp2((p - 69.f) / 12.f);
                    }
                    note.currentPitch = p;
                }

                // If unison envelope spread == 0 and note has > 1 subvoices, precompute shared dynamic mod once
                bool sharedComputed = false;
                bool sharedAllVolDone = true;
                if (canShareUnison && note.count > 1)
                {
                    auto& repSub = subs[static_cast<std::size_t>(note.sub[0])];
                    repSub.refreshStatic(patch, note);
                    for (int oi = 0; oi < patch.activeOpCount; ++oi)
                    {
                        const int i = patch.activeOps[oi];
                        const unsigned dynMask = patch.oscDynamicArtMask[i];
                        const unsigned xyMask = patch.oscXyArtMask[i];
                        for (int j = 0; j < 6; ++j)
                        {
                            const bool isDyn = (dynMask & (1u << j)) != 0;
                            const bool isXyMoving = !xyStationary && ((xyMask & (1u << j)) != 0);
                            sharedOscDynActive[i][j] = isDyn || isXyMoving;
                            if (sharedOscDynActive[i][j])
                            {
                                const bool isPitch = (j == target::pitch);
                                const bool done = fillModTrajectory(
                                    sharedOscMod[i][j].data(), patch.osc[i].articulation[j], repSub.oscEnv[i][j],
                                    0.f, isDyn, (xyMask & (1u << j)) != 0, xyStationary, 0.f,
                                    note, 1.f, activeSlices, isPitch && sharedPitchGlobal, isPitch, false);
                                if (j == target::volume && !done) sharedAllVolDone = false;
                            }
                        }
                    }
                    for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                    {
                        const int i = patch.activeFilters[fi];
                        const unsigned dynMask = patch.filterDynamicArtMask[i];
                        const unsigned xyMask = patch.filterXyArtMask[i];
                        for (int j = 0; j < 4; ++j)
                        {
                            const bool isDyn = (dynMask & (1u << j)) != 0;
                            const bool isXyMoving = !xyStationary && ((xyMask & (1u << j)) != 0);
                            sharedFiltDynActive[i][j] = isDyn || isXyMoving;
                            if (sharedFiltDynActive[i][j])
                            {
                                const bool done = fillModTrajectory(
                                    sharedFiltMod[i][j].data(), patch.filter[i].articulation[j], repSub.filtEnv[i][j],
                                    0.f, isDyn, (xyMask & (1u << j)) != 0, xyStationary, 0.f,
                                    note, 1.f, activeSlices, false, false, false);
                                if (j == filterTarget::volume && !done) sharedAllVolDone = false;
                            }
                        }
                    }
                    sharedComputed = true;
                }

                float notePeak = 0.f;
                Stereo noteEndOut {};
                bool allVolEnvsDone = true;

                // Exact linearity fast-path: when multiple unison subvoices share envelopes/LFOs
                // and every active filter is linear (Vanilla biquads 3..10) with zero waveshaper
                // drive, zero per-voice/dynamic modulation, and zero route pan offset, summing
                // subvoices into L/R before filtering is mathematically identical and cuts filter
                // evaluations from note.count (up to 9x) down to 2x (stereo L/R).
                bool useSharedLinearFilters = (sharedComputed && note.count > 1 && patch.activeFilterCount > 0);
                if (useSharedLinearFilters)
                {
                    for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                    {
                        const int i = patch.activeFilters[fi];
                        const auto& p = patch.filter[i].values;
                        const int type = static_cast<int>(p[filt::type]);
                        const auto& route = patch.route[operators + i];
                        if (type < 3 || type > 10 || p[filt::drive] != 0.f || route.pan != 0.f
                            || patch.filterStaticArtMask[i] != 0 || patch.filterXyArtMask[i] != 0
                            || patch.filterDynamicArtMask[i] != 0)
                        {
                            useSharedLinearFilters = false;
                            break;
                        }
                    }
                }
                if (useSharedLinearFilters)
                {
                    for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                    {
                        const int i = patch.activeFilters[fi];
                        std::fill_n(filtSumL[i].data(), activeSlices, 0.f);
                        std::fill_n(filtSumR[i].data(), activeSlices, 0.f);
                    }
                }

                for (int svIdx = 0; svIdx < note.count; ++svIdx)
                {
                    auto& sub = subs[static_cast<std::size_t>(note.sub[svIdx])];
                    sub.refreshStatic(patch, note);

                    if (note.currentPitch != sub.cachedPitch)
                    {
                        sub.cachedPitch = note.currentPitch;
                        sub.baseHz = 440.f * std::exp2((note.currentPitch + sub.detune - 69.f) / 12.f);
                    }
                    const float subBaseHz = sub.baseHz;
                    const float subPan = note.event.pan + sub.pan;

                    // Compute XY constant modulation and dynamic modulation trajectories for this subvoice
                    std::array<std::array<float, 6>, operators> constOscMod {};
                    std::array<std::array<float, 4>, filters> constFiltMod {};

                    if (sharedComputed)
                    {
                        if (!sharedAllVolDone) allVolEnvsDone = false;
                        for (int oi = 0; oi < patch.activeOpCount; ++oi)
                        {
                            const int i = patch.activeOps[oi];
                            for (int j = 0; j < 6; ++j)
                            {
                                const float stVal = sub.staticMod.osc[i][j];
                                const float xyVal = (xyStationary && (patch.oscXyArtMask[i] & (1u << j)))
                                    ? evaluateXy(patch.osc[i].articulation[j], xCur, yCur) : 0.f;
                                if (sharedOscDynActive[i][j])
                                {
                                    oscDynActive[i][j] = true;
                                    const float offset = stVal + xyVal;
                                    const float* src = sharedOscMod[i][j].data();
                                    float* dst = oscMod[i][j].data();
                                    if (offset == 0.f)
                                        std::memcpy(dst, src, static_cast<std::size_t>(activeSlices) * sizeof(float));
                                    else
                                        for (int s = 0; s < activeSlices; ++s)
                                            dst[s] = fastClamp(src[s] + offset, -4.f, 4.f);
                                }
                                else
                                {
                                    oscDynActive[i][j] = false;
                                    constOscMod[i][j] = fastClamp(stVal + xyVal, -4.f, 4.f);
                                }
                            }
                        }
                        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                        {
                            const int i = patch.activeFilters[fi];
                            for (int j = 0; j < 4; ++j)
                            {
                                const float stVal = sub.staticMod.filt[i][j];
                                const float xyVal = (xyStationary && (patch.filterXyArtMask[i] & (1u << j)))
                                    ? evaluateXy(patch.filter[i].articulation[j], xCur, yCur) : 0.f;
                                if (sharedFiltDynActive[i][j])
                                {
                                    filtDynActive[i][j] = true;
                                    const float offset = stVal + xyVal;
                                    const float* src = sharedFiltMod[i][j].data();
                                    float* dst = filtMod[i][j].data();
                                    if (offset == 0.f)
                                        std::memcpy(dst, src, static_cast<std::size_t>(activeSlices) * sizeof(float));
                                    else
                                        for (int s = 0; s < activeSlices; ++s)
                                            dst[s] = fastClamp(src[s] + offset, -4.f, 4.f);
                                }
                                else
                                {
                                    filtDynActive[i][j] = false;
                                    constFiltMod[i][j] = fastClamp(stVal + xyVal, -4.f, 4.f);
                                }
                            }
                        }
                    }
                    else
                    {
                        for (int oi = 0; oi < patch.activeOpCount; ++oi)
                        {
                            const int i = patch.activeOps[oi];
                            const unsigned dynMask = patch.oscDynamicArtMask[i];
                            const unsigned xyMask = patch.oscXyArtMask[i];
                            for (int j = 0; j < 6; ++j)
                            {
                                const float stVal = sub.staticMod.osc[i][j];
                                const float xyVal = (xyStationary && (xyMask & (1u << j)))
                                    ? evaluateXy(patch.osc[i].articulation[j], xCur, yCur) : 0.f;
                                const bool isDyn = (dynMask & (1u << j)) != 0;
                                const bool isXyMoving = !xyStationary && ((xyMask & (1u << j)) != 0);
                                oscDynActive[i][j] = isDyn || isXyMoving;
                                if (oscDynActive[i][j])
                                {
                                    const bool isPitch = (j == target::pitch);
                                    const bool done = fillModTrajectory(
                                        oscMod[i][j].data(), patch.osc[i].articulation[j], sub.oscEnv[i][j],
                                        stVal, isDyn, (xyMask & (1u << j)) != 0, xyStationary, xyVal,
                                        note, sub.rateScale, activeSlices, isPitch && sharedPitchGlobal, isPitch);
                                    if (j == target::volume && !done) allVolEnvsDone = false;
                                }
                                else
                                {
                                    constOscMod[i][j] = fastClamp(stVal + xyVal, -4.f, 4.f);
                                }
                            }
                        }
                        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                        {
                            const int i = patch.activeFilters[fi];
                            const unsigned dynMask = patch.filterDynamicArtMask[i];
                            const unsigned xyMask = patch.filterXyArtMask[i];
                            for (int j = 0; j < 4; ++j)
                            {
                                const float stVal = sub.staticMod.filt[i][j];
                                const float xyVal = (xyStationary && (xyMask & (1u << j)))
                                    ? evaluateXy(patch.filter[i].articulation[j], xCur, yCur) : 0.f;
                                const bool isDyn = (dynMask & (1u << j)) != 0;
                                const bool isXyMoving = !xyStationary && ((xyMask & (1u << j)) != 0);
                                filtDynActive[i][j] = isDyn || isXyMoving;
                                if (filtDynActive[i][j])
                                {
                                    const bool done = fillModTrajectory(
                                        filtMod[i][j].data(), patch.filter[i].articulation[j], sub.filtEnv[i][j],
                                        stVal, isDyn, (xyMask & (1u << j)) != 0, xyStationary, xyVal,
                                        note, sub.rateScale, activeSlices, false, false);
                                    if (j == filterTarget::volume && !done) allVolEnvsDone = false;
                                }
                                else
                                {
                                    constFiltMod[i][j] = fastClamp(stVal + xyVal, -4.f, 4.f);
                                }
                            }
                        }
                    }

                    // Common note gain envelopes across the chunk (declick, releaseGate, onset)
                    const double dtSlice = 1.0 / static_cast<double>(internalRate);
                    const bool needDeclickAny = note.age < 0.0021;
                    const bool needReleaseGate = note.releasing && (note.release + static_cast<double>(activeSlices) * dtSlice >= static_cast<double>(releaseLimit) - 0.02);
                    const bool needOnset = onsetBase > 0.f && (note.age * 38.0 < 1.0);
                    const float baseGain = note.event.velocity * sub.weight;

                    // Precompute operators
                    if (!patch.anyFmOrRm)
                    {
                        for (int oi = 0; oi < patch.activeOpCount; ++oi)
                        {
                            const int i = patch.activeOps[oi];
                            const auto& p = patch.osc[i].values;
                            const float ratio = p[op::ratio];
                            const float offset = p[op::offset];
                            const bool bandLimited = p[op::bandLimit] != 0.f;
                            const float noiseAmt = p[op::noise];
                            const bool declickOp = (p[op::declick] != 0.f) && needDeclickAny;
                            const auto* table = patch.tables[i].get();
                            float* audio = opAudio[i].data();

                            const bool pitchDyn = gliding || oscDynActive[i][target::pitch];
                            const bool phaseDyn = oscDynActive[i][target::phase];
                            const bool volDyn = oscDynActive[i][target::volume];
                            const bool panDyn = oscDynActive[i][target::pan];

                            if (p[op::mode] == 2)
                            {
                                // Pluck string mode: evaluate once per host frame + linear slice ramp
                                const int fullHosts = activeSlices / factor;
                                const int remSlices = activeSlices % factor;
                                const int hostSteps = fullHosts + (remSlices > 0 ? 1 : 0);
                                const float baseDamp = p[op::damp];
                                const bool dampDyn = oscDynActive[i][target::damp];
                                const float constPitchMul = constOscMod[i][target::pitch] == 0.f ? 1.f : std::exp2(constOscMod[i][target::pitch]);
                                const float maxFreq = .49f * internalRate;
                                float* dst = audio;
                                int sIdx = 0;
                                for (int h = 0; h < hostSteps; ++h)
                                {
                                    const float bHz = gliding ? (notePitchHz[sIdx] * sub.detuneRatio) : subBaseHz;
                                    const float pitchMul = oscDynActive[i][target::pitch]
                                        ? (oscMod[i][target::pitch][sIdx] == 0.f ? 1.f : std::exp2(oscMod[i][target::pitch][sIdx]))
                                        : constPitchMul;
                                    const float f = fastClamp(bHz * pitchMul * ratio + offset, -maxFreq, maxFreq);
                                    const float dampVal = fastClamp(baseDamp + (dampDyn ? oscMod[i][target::damp][sIdx] : constOscMod[i][target::damp]), 0.f, 1.f);
                                    float sLast = 0.f, sNext = 0.f;
                                    sub.string[i].stepHostFrame(f, dampVal, hostRate, sub.seed, sLast, sNext);
                                    const float stepVal = (sNext - sLast) / static_cast<float>(factor);
                                    float v = sLast + stepVal;
                                    const int nSl = (h == fullHosts) ? remSlices : factor;
                                    for (int sl = 0; sl < nSl; ++sl)
                                    {
                                        float sample = v;
                                        v += stepVal;
                                        if (noiseAmt != 0.f)
                                            sample += noiseAmt * (random(sub.seed) - sample);
                                        dst[sl] = sample;
                                    }
                                    dst += nSl;
                                    sIdx += nSl;
                                }
                            }
                            else if (!pitchDyn && !phaseDyn)
                            {
                                const float pitchMul = constOscMod[i][target::pitch] == 0.f ? 1.f : std::exp2(constOscMod[i][target::pitch]);
                                const float maxFreq = .49f * internalRate;
                                const float f = fastClamp(subBaseHz * pitchMul * ratio + offset, -maxFreq, maxFreq);
                                const float harmLimit = .48f * internalRate / std::max(1.f, std::abs(f));
                                const auto band = table->resolveBand(harmLimit, bandLimited);
                                const std::uint32_t inc = hzToPhaseInc(f, internalRate);
                                const std::uint32_t phOff = static_cast<std::uint32_t>(static_cast<std::int64_t>(
                                    static_cast<double>(constOscMod[i][target::phase] * .5f) * twoPow32));
                                std::uint32_t ph = sub.phaseU32[i] + phOff;
                                if (noiseAmt == 0.f)
                                {
                                    for (int s = 0; s < activeSlices; ++s)
                                    {
                                        audio[s] = Wavetable::sampleBand(band, ph);
                                        ph += inc;
                                    }
                                }
                                else
                                {
                                    for (int s = 0; s < activeSlices; ++s)
                                    {
                                        const float w = Wavetable::sampleBand(band, ph);
                                        audio[s] = w + noiseAmt * (random(sub.seed) - w);
                                        ph += inc;
                                    }
                                }
                                sub.phaseU32[i] = ph - phOff;
                            }
                            else
                            {
                                const float maxFreq = .49f * internalRate;
                                const float constPitchMul = constOscMod[i][target::pitch] == 0.f ? 1.f : std::exp2(constOscMod[i][target::pitch]);
                                const float constPhOff = constOscMod[i][target::phase] * .5f;
                                std::uint32_t ph = sub.phaseU32[i];
                                for (int s = 0; s < activeSlices; ++s)
                                {
                                    const float bHz = gliding ? (notePitchHz[s] * sub.detuneRatio) : subBaseHz;
                                    const float pitchMul = oscDynActive[i][target::pitch]
                                        ? (oscMod[i][target::pitch][s] == 0.f ? 1.f : std::exp2(oscMod[i][target::pitch][s]))
                                        : constPitchMul;
                                    const float f = fastClamp(bHz * pitchMul * ratio + offset, -maxFreq, maxFreq);
                                    const float phOff = (phaseDyn ? oscMod[i][target::phase][s] * .5f : constPhOff);
                                    const std::uint32_t phSample = ph + static_cast<std::uint32_t>(static_cast<std::int64_t>(static_cast<double>(phOff) * twoPow32));
                                    ph += hzToPhaseInc(f, internalRate);
                                    const auto band = table->resolveBand(.48f * internalRate / std::max(1.f, std::abs(f)), bandLimited);
                                    float w = Wavetable::sampleBand(band, phSample);
                                    if (noiseAmt != 0.f)
                                        w += noiseAmt * (random(sub.seed) - w);
                                    audio[s] = w;
                                }
                                sub.phaseU32[i] = ph;
                            }

                            // Clamp, gain, declick, releaseGate, soften, and route
                            const float constVol = fastClamp(1.f + constOscMod[i][target::volume], 0.f, 2.f);
                            const auto& route = patch.route[i];
                            const bool hasOut = route.out != 0.f;
                            const bool hasFx = (route.fx != 0.f) && needFxSlices;
                            const float* volArr = oscMod[i][target::volume].data();
                            const float* panArr = oscMod[i][target::pan].data();
                            const float constPan = fastClamp(subPan + route.pan + constOscMod[i][target::pan], -1.f, 1.f);
                            const float constGainL = 1.f - std::max(constPan, 0.f);
                            const float constGainR = 1.f + std::min(constPan, 0.f);
                            float soft = sub.soften[i];

                            if (!volDyn && !declickOp && !needReleaseGate && !needOnset)
                            {
                                const float gain = constVol * baseGain;
                                sub.previous[i] = activeSlices > 0 ? fastClamp(audio[activeSlices - 1], -4.f, 4.f) : 0.f;
                                for (int s = 0; s < activeSlices; ++s)
                                {
                                    const float prev = fastClamp(audio[s], -4.f, 4.f);
                                    audio[s] = prev * gain;
                                }
                            }
                            else
                            {
                                const float age0 = static_cast<float>(note.age);
                                const float rel0 = static_cast<float>(note.release);
                                const float dtF = static_cast<float>(dtSlice);
                                float prevClamped = sub.previous[i];
                                for (int s = 0; s < activeSlices; ++s)
                                {
                                    const float prev = fastClamp(audio[s], -4.f, 4.f);
                                    prevClamped = prev;
                                    const float vol = volDyn ? fastClamp(1.f + volArr[s], 0.f, 2.f) : constVol;
                                    const float ageS = age0 + static_cast<float>(s) * dtF;
                                    const float declick = declickOp ? std::min(1.f, ageS * 500.f) : 1.f;
                                    const float relGate = needReleaseGate
                                        ? fastClamp((releaseLimit - (rel0 + static_cast<float>(s) * dtF)) / .02f, 0.f, 1.f)
                                        : 1.f;
                                    float sig = prev * vol * declick * relGate * baseGain;
                                    if (needOnset)
                                    {
                                        const float onset = onsetBase * std::max(0.f, 1.f - ageS * 38.f);
                                        if (onset > 0.f)
                                        {
                                            soft += softenPole * (sig - soft);
                                            sig = soft + (sig - soft) * (1.f - onset);
                                        }
                                    }
                                    audio[s] = sig;
                                }
                                sub.previous[i] = prevClamped;
                                sub.soften[i] = soft;
                            }

                            if (hasOut || hasFx)
                            {
                                float* outL = busOutL.data();
                                float* outR = busOutR.data();
                                float* fxL = busFxL.data();
                                float* fxR = busFxR.data();
                                const float rOut = route.out, rFx = route.fx;
                                if (!panDyn)
                                {
                                    if (hasOut)
                                    {
                                        const float gL = constGainL * rOut, gR = constGainR * rOut;
                                        for (int s = 0; s < activeSlices; ++s)
                                        {
                                            const float sig = audio[s];
                                            outL[s] += sig * gL;
                                            outR[s] += sig * gR;
                                        }
                                        const float lastSig = audio[activeSlices - 1];
                                        noteEndOut.left += lastSig * gL;
                                        noteEndOut.right += lastSig * gR;
                                    }
                                    if (hasFx)
                                    {
                                        const float gL = constGainL * rFx, gR = constGainR * rFx;
                                        for (int s = 0; s < activeSlices; ++s)
                                        {
                                            const float sig = audio[s];
                                            fxL[s] += sig * gL;
                                            fxR[s] += sig * gR;
                                        }
                                    }
                                }
                                else
                                {
                                    for (int s = 0; s < activeSlices; ++s)
                                    {
                                        const float sig = audio[s];
                                        const float pVal = fastClamp(subPan + route.pan + panArr[s], -1.f, 1.f);
                                        const float l = sig * (1.f - std::max(pVal, 0.f));
                                        const float r = sig * (1.f + std::min(pVal, 0.f));
                                        if (hasOut)
                                        {
                                            outL[s] += l * rOut;
                                            outR[s] += r * rOut;
                                        }
                                        if (hasFx)
                                        {
                                            fxL[s] += l * rFx;
                                            fxR[s] += r * rFx;
                                        }
                                    }
                                    if (hasOut)
                                    {
                                        const float lastSig = audio[activeSlices - 1];
                                        const float pVal = fastClamp(subPan + route.pan + panArr[activeSlices - 1], -1.f, 1.f);
                                        noteEndOut.left += lastSig * (1.f - std::max(pVal, 0.f)) * rOut;
                                        noteEndOut.right += lastSig * (1.f + std::min(pVal, 0.f)) * rOut;
                                    }
                                }
                            }
                            if (note.releasing)
                                for (int s = 0; s < activeSlices; ++s)
                                    notePeak = std::max(notePeak, std::abs(audio[s]));
                        }
                    }
                    else
                    {
                        // Coupled FM/RM path: subvoice-outer, slice-inner!
                        std::array<Wavetable::BandSlice, operators> constBands {};
                        std::array<std::uint32_t, operators> constPhaseInc {}, ph {};
                        std::array<float, operators> prev {}, soft {}, constPitchMul {}, constVol {}, constModGain {}, constPhOff {};
                        std::array<bool, operators> opConstFreq {};

                        for (int oi = 0; oi < patch.activeOpCount; ++oi)
                        {
                            const int i = patch.activeOps[oi];
                            ph[i] = sub.phaseU32[i];
                            prev[i] = sub.previous[i];
                            soft[i] = sub.soften[i];
                            constPitchMul[i] = constOscMod[i][target::pitch] == 0.f ? 1.f : std::exp2(constOscMod[i][target::pitch]);
                            constVol[i] = fastClamp(1.f + constOscMod[i][target::volume], 0.f, 2.f);
                            constModGain[i] = fastClamp(1.f + constOscMod[i][target::mod], 0.f, 2.f);
                            constPhOff[i] = constOscMod[i][target::phase] * .5f;
                            opConstFreq[i] = (patch.osc[i].values[op::mode] != 2) && !gliding && !oscDynActive[i][target::pitch];
                            if (opConstFreq[i])
                            {
                                const auto& p = patch.osc[i].values;
                                const float f = fastClamp(subBaseHz * constPitchMul[i] * p[op::ratio] + p[op::offset],
                                                          -.49f * internalRate, .49f * internalRate);
                                constBands[i] = patch.tables[i]->resolveBand(.48f * internalRate / std::max(1.f, std::abs(f)), p[op::bandLimit] != 0.f);
                                constPhaseInc[i] = hzToPhaseInc(f, internalRate);
                            }
                        }

                        const float age0 = static_cast<float>(note.age);
                        const float rel0 = static_cast<float>(note.release);
                        const float dtF = static_cast<float>(dtSlice);
                        const float maxFreq = .49f * internalRate;

                        // Cache pluck host-frame renders if any active op is pluck
                        std::array<std::array<float, maxInternalBlock>, operators> pluckBuf {};
                        if (patch.anyPluck)
                        {
                            const int fullHosts = activeSlices / factor;
                            const int remSlices = activeSlices % factor;
                            const int hostSteps = fullHosts + (remSlices > 0 ? 1 : 0);
                            for (int oi = 0; oi < patch.activeOpCount; ++oi)
                            {
                                const int i = patch.activeOps[oi];
                                const auto& p = patch.osc[i].values;
                                if (p[op::mode] != 2) continue;
                                const float ratio = p[op::ratio], offset = p[op::offset], baseDamp = p[op::damp];
                                const bool dampDyn = oscDynActive[i][target::damp];
                                int sIdx = 0;
                                for (int h = 0; h < hostSteps; ++h)
                                {
                                    const float bHz = gliding ? (notePitchHz[sIdx] * sub.detuneRatio) : subBaseHz;
                                    const float pm = oscDynActive[i][target::pitch]
                                        ? (oscMod[i][target::pitch][sIdx] == 0.f ? 1.f : std::exp2(oscMod[i][target::pitch][sIdx]))
                                        : constPitchMul[i];
                                    const float f = fastClamp(bHz * pm * ratio + offset, -maxFreq, maxFreq);
                                    const float dampVal = fastClamp(baseDamp + (dampDyn ? oscMod[i][target::damp][sIdx] : constOscMod[i][target::damp]), 0.f, 1.f);
                                    float sLast = 0.f, sNext = 0.f;
                                    sub.string[i].stepHostFrame(f, dampVal, hostRate, sub.seed, sLast, sNext);
                                    const float stepVal = (sNext - sLast) / static_cast<float>(factor);
                                    float v = sLast + stepVal;
                                    const int nSl = (h == fullHosts) ? remSlices : factor;
                                    for (int sl = 0; sl < nSl; ++sl)
                                    {
                                        pluckBuf[i][sIdx + sl] = v;
                                        v += stepVal;
                                    }
                                    sIdx += nSl;
                                }
                            }
                        }

                        for (int s = 0; s < activeSlices; ++s)
                        {
                            std::array<float, operators> base {};
                            for (int oi = 0; oi < patch.activeOpCount; ++oi)
                            {
                                const int i = patch.activeOps[oi];
                                const auto& p = patch.osc[i].values;
                                if (p[op::mode] == 2)
                                {
                                    base[i] = pluckBuf[i][s];
                                }
                                else
                                {
                                    float phaseOffset = oscDynActive[i][target::phase] ? oscMod[i][target::phase][s] * .5f : constPhOff[i];
                                    const int fmCount = patch.activeFmCount[i];
                                    for (int fi = 0; fi < fmCount; ++fi)
                                    {
                                        const int j = patch.activeFm[i][fi];
                                        const float modGain = oscDynActive[j][target::mod]
                                            ? fastClamp(1.f + oscMod[j][target::mod][s], 0.f, 2.f) : constModGain[j];
                                        phaseOffset += patch.fm[i][j] * modGain * prev[j];
                                    }
                                    const std::uint32_t phSample = ph[i] + static_cast<std::uint32_t>(static_cast<std::int64_t>(
                                        static_cast<double>(phaseOffset) * twoPow32));
                                    if (opConstFreq[i])
                                    {
                                        ph[i] += constPhaseInc[i];
                                        base[i] = Wavetable::sampleBand(constBands[i], phSample);
                                    }
                                    else
                                    {
                                        const float bHz = gliding ? (notePitchHz[s] * sub.detuneRatio) : subBaseHz;
                                        const float pm = oscDynActive[i][target::pitch]
                                            ? (oscMod[i][target::pitch][s] == 0.f ? 1.f : std::exp2(oscMod[i][target::pitch][s]))
                                            : constPitchMul[i];
                                        const float f = fastClamp(bHz * pm * p[op::ratio] + p[op::offset], -maxFreq, maxFreq);
                                        ph[i] += hzToPhaseInc(f, internalRate);
                                        const auto band = patch.tables[i]->resolveBand(.48f * internalRate / std::max(1.f, std::abs(f)),
                                                                                       p[op::bandLimit] != 0.f);
                                        base[i] = Wavetable::sampleBand(band, phSample);
                                    }
                                }
                                if (p[op::noise] != 0.f)
                                    base[i] += p[op::noise] * (random(sub.seed) - base[i]);
                            }

                            const float ageS = age0 + static_cast<float>(s) * dtF;
                            const float relGate = needReleaseGate
                                ? fastClamp((releaseLimit - (rel0 + static_cast<float>(s) * dtF)) / .02f, 0.f, 1.f)
                                : 1.f;
                            const float onset = needOnset ? onsetBase * std::max(0.f, 1.f - ageS * 38.f) : 0.f;

                            for (int oi = 0; oi < patch.activeOpCount; ++oi)
                            {
                                const int i = patch.activeOps[oi];
                                float sig = base[i];
                                const int rmCount = patch.activeRmCount[i];
                                for (int ri = 0; ri < rmCount; ++ri)
                                {
                                    const int j = patch.activeRm[i][ri];
                                    const float modGain = oscDynActive[j][target::mod]
                                        ? fastClamp(1.f + oscMod[j][target::mod][s], 0.f, 2.f) : constModGain[j];
                                    sig *= 1.f + patch.rm[i][j] * modGain * (base[j] - 1.f);
                                }
                                const float clamped = fastClamp(sig, -4.f, 4.f);
                                prev[i] = clamped;
                                const float vol = oscDynActive[i][target::volume]
                                    ? fastClamp(1.f + oscMod[i][target::volume][s], 0.f, 2.f) : constVol[i];
                                const float declick = (patch.osc[i].values[op::declick] != 0.f && needDeclickAny)
                                    ? std::min(1.f, ageS * 500.f) : 1.f;
                                sig = clamped * vol * declick * relGate * baseGain;
                                if (onset > 0.f)
                                {
                                    soft[i] += softenPole * (sig - soft[i]);
                                    sig = soft[i] + (sig - soft[i]) * (1.f - onset);
                                }
                                opAudio[i][s] = sig;
                                notePeak = std::max(notePeak, std::abs(sig));

                                const auto& route = patch.route[i];
                                if (route.out != 0.f || (route.fx != 0.f && needFxSlices))
                                {
                                    const float pMod = oscDynActive[i][target::pan] ? oscMod[i][target::pan][s] : constOscMod[i][target::pan];
                                    const float pVal = fastClamp(subPan + route.pan + pMod, -1.f, 1.f);
                                    const float l = sig * (1.f - std::max(pVal, 0.f));
                                    const float r = sig * (1.f + std::min(pVal, 0.f));
                                    if (route.out != 0.f)
                                    {
                                        busOutL[s] += l * route.out;
                                        busOutR[s] += r * route.out;
                                        if (s == activeSlices - 1)
                                        {
                                            noteEndOut.left += l * route.out;
                                            noteEndOut.right += r * route.out;
                                        }
                                    }
                                    if (route.fx != 0.f && needFxSlices)
                                    {
                                        busFxL[s] += l * route.fx;
                                        busFxR[s] += r * route.fx;
                                    }
                                }
                            }
                        }

                        for (int oi = 0; oi < patch.activeOpCount; ++oi)
                        {
                            const int i = patch.activeOps[oi];
                            sub.phaseU32[i] = ph[i];
                            sub.previous[i] = prev[i];
                            sub.soften[i] = soft[i];
                        }
                    }

                    // Block-based filters
                    if (useSharedLinearFilters)
                    {
                        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                        {
                            const int i = patch.activeFilters[fi];
                            const int inCount = patch.activeFiltInCount[i];
                            if (inCount == 0)
                                continue;
                            const float pVal = fastClamp(subPan, -1.f, 1.f);
                            const float gL = 1.f - std::max(pVal, 0.f);
                            const float gR = 1.f + std::min(pVal, 0.f);
                            float* dstL = filtSumL[i].data();
                            float* dstR = filtSumR[i].data();
                            for (int ii = 0; ii < inCount; ++ii)
                            {
                                const int j = patch.activeFiltIn[i][ii];
                                const float weight = patch.filterInput[i][j];
                                const float wL = weight * gL;
                                const float wR = weight * gR;
                                const float* src = opAudio[j].data();
                                for (int s = 0; s < activeSlices; ++s)
                                {
                                    const float x = src[s];
                                    dstL[s] += wL * x;
                                    dstR[s] += wR * x;
                                }
                            }
                        }
                    }
                    else if (patch.activeFilterCount > 0)
                    {
                        float prevNext = 0.f;
                        int prevFiltIdx = -1;
                        for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                        {
                            const int i = patch.activeFilters[fi];
                            const auto& filter = patch.filter[i];
                            const auto& p = filter.values;
                            const int inCount = patch.activeFiltInCount[i];
                            float* buf = filtBuf.data();

                            if (prevFiltIdx >= 0 && prevFiltIdx + 1 == i && prevNext != 0.f)
                            {
                                for (int s = 0; s < activeSlices; ++s)
                                    buf[s] = serialBuf[s];
                            }
                            else
                            {
                                std::fill_n(buf, activeSlices, 0.f);
                            }

                            for (int ii = 0; ii < inCount; ++ii)
                            {
                                const int j = patch.activeFiltIn[i][ii];
                                const float weight = patch.filterInput[i][j];
                                const float* src = opAudio[j].data();
                                for (int s = 0; s < activeSlices; ++s)
                                    buf[s] += weight * src[s];
                            }

                            const int type = static_cast<int>(p[filt::type]);
                            const float slope = p[filt::slope];
                            const int stageCount = sections(slope);
                            const float dbPerStage = p[filt::gain] / static_cast<float>(stageCount);
                            auto& fState = sub.filter[i];

                            const bool cutDyn = filtDynActive[i][filterTarget::cut];
                            const bool resDyn = filtDynActive[i][filterTarget::res];
                            const float maxCut = .45f * internalRate;

                            if (!cutDyn && !resDyn)
                            {
                                const float cMod = constFiltMod[i][filterTarget::cut];
                                const float rawCut = cMod == 0.f ? p[filt::cut] : p[filt::cut] * std::exp2(6.f * cMod);
                                const float cutoff = fastClamp(rawCut, 5.f, maxCut);
                                const float res = fastClamp(p[filt::res] + constFiltMod[i][filterTarget::res], 0.f, 1.f);
                                fState.update(type, cutoff, resonance(res, slope), dbPerStage, internalRate);
                                fState.processBlockConst(buf, activeSlices, stageCount, feedbackResonance(res, slope));
                            }
                            else
                            {
                                const float baseCut = p[filt::cut], baseRes = p[filt::res];
                                const float constCut = constFiltMod[i][filterTarget::cut];
                                const float constRes = constFiltMod[i][filterTarget::res];
                                auto evalCut = [&](int s) noexcept
                                {
                                    const float m = cutDyn ? filtMod[i][filterTarget::cut][s] : constCut;
                                    const float raw = m == 0.f ? baseCut : baseCut * std::exp2(6.f * m);
                                    return fastClamp(raw, 5.f, maxCut);
                                };
                                auto evalRes = [&](int s) noexcept
                                {
                                    const float m = resDyn ? filtMod[i][filterTarget::res][s] : constRes;
                                    return fastClamp(baseRes + m, 0.f, 1.f);
                                };

                                const float initRes = evalRes(0);
                                fState.update(type, evalCut(0), resonance(initRes, slope), dbPerStage, internalRate);
                                float prevFb = feedbackResonance(initRes, slope);

                                const int stepSize = hq ? std::max(factor, 4) : 16 * factor;
                                int pos = 0;
                                while (pos < activeSlices)
                                {
                                    const int len = std::min(stepSize, activeSlices - pos);
                                    const int endIdx = pos + len - 1;
                                    const float endCut = evalCut(endIdx);
                                    const float endRes = evalRes(endIdx);
                                    const float endFb = feedbackResonance(endRes, slope);
                                    fState.processBlockMod(buf, pos, len, type, endCut, resonance(endRes, slope),
                                                           dbPerStage, endFb, prevFb, stageCount, internalRate);
                                    prevFb = endFb;
                                    pos += len;
                                }
                            }

                            // Waveshaper drive
                            const float driveAmt = p[filt::drive];
                            if (driveAmt > 0.f && patch.transferLut[i])
                            {
                                const float driveGain = 1.f + 7.f * driveAmt;
                                const float* lut = patch.transferLut[i]->data();
                                for (int s = 0; s < activeSlices; ++s)
                                {
                                    const float x = buf[s];
                                    const float shaped = sampleTransfer(lut, .5f * (1.f + x * driveGain));
                                    buf[s] = x + driveAmt * (shaped - x);
                                }
                            }

                            // Filter output volume & NEXT routing
                            const bool fVolDyn = filtDynActive[i][filterTarget::volume];
                            const float fBaseVol = p[filt::volume];
                            if (!fVolDyn)
                            {
                                const float g = fBaseVol * fastClamp(1.f + constFiltMod[i][filterTarget::volume], 0.f, 2.f);
                                for (int s = 0; s < activeSlices; ++s)
                                    buf[s] *= g;
                            }
                            else
                            {
                                const float* fVolArr = filtMod[i][filterTarget::volume].data();
                                for (int s = 0; s < activeSlices; ++s)
                                    buf[s] *= fBaseVol * fastClamp(1.f + fVolArr[s], 0.f, 2.f);
                            }

                            prevNext = (i + 1 < filters) ? p[filt::next] : 0.f;
                            prevFiltIdx = i;
                            if (prevNext != 0.f && fi + 1 < patch.activeFilterCount && patch.activeFilters[fi + 1] == i + 1)
                            {
                                for (int s = 0; s < activeSlices; ++s)
                                    serialBuf[s] = buf[s] * prevNext;
                            }

                            const auto& route = patch.route[operators + i];
                            const bool hasOut = route.out != 0.f;
                            const bool hasFx = (route.fx != 0.f) && needFxSlices;
                            if (hasOut || hasFx)
                            {
                                const bool fPanDyn = filtDynActive[i][filterTarget::pan];
                                if (!fPanDyn)
                                {
                                    const float pVal = fastClamp(subPan + route.pan + constFiltMod[i][filterTarget::pan], -1.f, 1.f);
                                    const float gLBase = 1.f - std::max(pVal, 0.f);
                                    const float gRBase = 1.f + std::min(pVal, 0.f);
                                    if (hasOut)
                                    {
                                        const float gL = gLBase * route.out, gR = gRBase * route.out;
                                        for (int s = 0; s < activeSlices; ++s)
                                        {
                                            const float sig = buf[s];
                                            busOutL[s] += sig * gL;
                                            busOutR[s] += sig * gR;
                                        }
                                        noteEndOut.left += buf[activeSlices - 1] * gL;
                                        noteEndOut.right += buf[activeSlices - 1] * gR;
                                    }
                                    if (hasFx)
                                    {
                                        const float gL = gLBase * route.fx, gR = gRBase * route.fx;
                                        for (int s = 0; s < activeSlices; ++s)
                                        {
                                            const float sig = buf[s];
                                            busFxL[s] += sig * gL;
                                            busFxR[s] += sig * gR;
                                        }
                                    }
                                }
                                else
                                {
                                    const float* fPanArr = filtMod[i][filterTarget::pan].data();
                                    for (int s = 0; s < activeSlices; ++s)
                                    {
                                        const float sig = buf[s];
                                        const float pVal = fastClamp(subPan + route.pan + fPanArr[s], -1.f, 1.f);
                                        const float l = sig * (1.f - std::max(pVal, 0.f));
                                        const float r = sig * (1.f + std::min(pVal, 0.f));
                                        if (hasOut)
                                        {
                                            busOutL[s] += l * route.out;
                                            busOutR[s] += r * route.out;
                                        }
                                        if (hasFx)
                                        {
                                            busFxL[s] += l * route.fx;
                                            busFxR[s] += r * route.fx;
                                        }
                                    }
                                    if (hasOut)
                                    {
                                        const float lastSig = buf[activeSlices - 1];
                                        const float pVal = fastClamp(subPan + route.pan + fPanArr[activeSlices - 1], -1.f, 1.f);
                                        noteEndOut.left += lastSig * (1.f - std::max(pVal, 0.f)) * route.out;
                                        noteEndOut.right += lastSig * (1.f + std::min(pVal, 0.f)) * route.out;
                                    }
                                }
                            }
                            if (note.releasing)
                                for (int s = 0; s < activeSlices; ++s)
                                    notePeak = std::max(notePeak, std::abs(buf[s]));
                        }
                    }
                }

                if (useSharedLinearFilters)
                {
                    float prevNext = 0.f;
                    int prevFiltIdx = -1;
                    for (int fi = 0; fi < patch.activeFilterCount; ++fi)
                    {
                        const int i = patch.activeFilters[fi];
                        const auto& p = patch.filter[i].values;
                        float* bufL = filtSumL[i].data();
                        float* bufR = filtSumR[i].data();
                        if (prevFiltIdx >= 0 && prevFiltIdx + 1 == i && prevNext != 0.f)
                        {
                            for (int s = 0; s < activeSlices; ++s)
                            {
                                bufL[s] += filtSerialL[s];
                                bufR[s] += filtSerialR[s];
                            }
                        }
                        const int type = static_cast<int>(p[filt::type]);
                        const float slope = p[filt::slope];
                        const int stageCount = sections(slope);
                        const float dbPerStage = p[filt::gain] / static_cast<float>(stageCount);
                        const float cutoff = fastClamp(p[filt::cut], 5.f, .45f * internalRate);
                        const float res = fastClamp(p[filt::res], 0.f, 1.f);
                        const float q = resonance(res, slope);
                        const float fb = feedbackResonance(res, slope);
                        note.noteFilter[0][i].update(type, cutoff, q, dbPerStage, internalRate);
                        note.noteFilter[0][i].processBlockConst(bufL, activeSlices, stageCount, fb);
                        note.noteFilter[1][i].update(type, cutoff, q, dbPerStage, internalRate);
                        note.noteFilter[1][i].processBlockConst(bufR, activeSlices, stageCount, fb);

                        const float fVol = p[filt::volume];
                        if (fVol != 1.f)
                        {
                            for (int s = 0; s < activeSlices; ++s)
                            {
                                bufL[s] *= fVol;
                                bufR[s] *= fVol;
                            }
                        }

                        prevNext = (i + 1 < filters) ? p[filt::next] : 0.f;
                        prevFiltIdx = i;
                        if (prevNext != 0.f && fi + 1 < patch.activeFilterCount && patch.activeFilters[fi + 1] == i + 1)
                        {
                            for (int s = 0; s < activeSlices; ++s)
                            {
                                filtSerialL[s] = bufL[s] * prevNext;
                                filtSerialR[s] = bufR[s] * prevNext;
                            }
                        }

                        const auto& route = patch.route[operators + i];
                        if (route.out != 0.f)
                        {
                            const float rOut = route.out;
                            for (int s = 0; s < activeSlices; ++s)
                            {
                                busOutL[s] += bufL[s] * rOut;
                                busOutR[s] += bufR[s] * rOut;
                            }
                            noteEndOut.left += bufL[activeSlices - 1] * rOut;
                            noteEndOut.right += bufR[activeSlices - 1] * rOut;
                        }
                        if (route.fx != 0.f && needFxSlices)
                        {
                            const float rFx = route.fx;
                            for (int s = 0; s < activeSlices; ++s)
                            {
                                busFxL[s] += bufL[s] * rFx;
                                busFxR[s] += bufR[s] * rFx;
                            }
                        }
                        if (note.releasing)
                            for (int s = 0; s < activeSlices; ++s)
                                notePeak = std::max(notePeak, std::max(std::abs(bufL[s]), std::abs(bufR[s])));
                    }
                }

                note.lastOut = noteEndOut;
                note.age += static_cast<double>(activeSlices) / static_cast<double>(internalRate);
                note.beats += static_cast<double>(activeSlices) * static_cast<double>(beatIncrement);
                if (note.releasing)
                {
                    note.release += static_cast<double>(activeSlices) / static_cast<double>(internalRate);
                    note.releaseBeats += static_cast<double>(activeSlices) * static_cast<double>(beatIncrement);
                    if (willExpire || note.release >= static_cast<double>(releaseLimit))
                    {
                        remove(note);
                        continue;
                    }
                    if (allVolEnvsDone && notePeak < 1e-6f)
                    {
                        note.silentHostFrames += chunkFrames;
                        if (note.silentHostFrames >= 256)
                        {
                            remove(note);
                            continue;
                        }
                    }
                    else
                    {
                        note.silentHostFrames = 0;
                    }
                }
            }

            pitchClock += static_cast<double>(chunkSlices) / static_cast<double>(internalRate);
            pitchBeats += static_cast<double>(chunkSlices) * static_cast<double>(beatIncrement);
        }

        // Half-band decimation
        if (logFactor > 0)
        {
            if (needOutSlices)
            {
                int count = chunkSlices;
                for (int s = 0; s < logFactor; ++s)
                {
                    decimateChannel(busOutL.data(), count, decimatorHist[static_cast<std::size_t>(s)][0], taps, halfBandScratch.data());
                    decimateChannel(busOutR.data(), count, decimatorHist[static_cast<std::size_t>(s)][1], taps, halfBandScratch.data());
                    count >>= 1;
                }
            }
            if (needFxSlices)
            {
                int count = chunkSlices;
                for (int s = 0; s < logFactor; ++s)
                {
                    decimateChannel(busFxL.data(), count, decimatorHist[static_cast<std::size_t>(s)][2], taps, halfBandScratch.data());
                    decimateChannel(busFxR.data(), count, decimatorHist[static_cast<std::size_t>(s)][3], taps, halfBandScratch.data());
                    count >>= 1;
                }
            }
        }

        // Voice-steal micro-declick decay
        if (std::abs(stealClick.left) > 1e-6f || std::abs(stealClick.right) > 1e-6f)
        {
            for (int f = 0; f < chunkFrames; ++f)
            {
                stealClick.left *= .92f;
                stealClick.right *= .92f;
                busOutL[f] += stealClick.left;
                busOutR[f] += stealClick.right;
            }
        }
        else
        {
            stealClick = {};
        }

        // Block-based post-voice effects & master output
        effects.processBlock(outLeft, outRight, busOutL.data(), busOutR.data(),
                             busFxL.data(), busFxR.data(), masterBlock.data(), chunkFrames, patch);

        elapsed += static_cast<double>(chunkFrames) / static_cast<double>(hostRate);
        elapsedBeats += static_cast<double>(chunkSlices) * static_cast<double>(beatIncrement);
    }
};

Engine::Engine() : state(std::make_unique<State>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate)
{
    auto& s = *state;
    s.hostRate = static_cast<float>(sampleRate);
    const auto capacity = 4 + static_cast<int>(std::ceil(sampleRate / 8));
    for (auto& sub : s.subs)
        for (auto& string : sub.string) string.prepare(capacity);
    s.effects.prepare(sampleRate);
    s.clear();
    s.elapsed = s.elapsedBeats = 0;
    s.lastRevision = 0;
    s.prepared = true;
}

bool Engine::sounding() const noexcept
{
    return state->anyVoice || state->decimatorOutTail > 0 || state->decimatorFxTail > 0 || state->effects.sounding();
}

void Engine::render(float* left, float* right, int frames, double bpm, const Patch& patch, bool offline,
                    std::span<const NoteEvent> notes, bool panic) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    auto& s = *state;
    if (!s.prepared || frames <= 0) return;
    if (panic) s.clear();
    s.configure(patch, offline, bpm);
    if (notes.empty() && !sounding())
    {
        s.elapsed += static_cast<double>(frames) / static_cast<double>(s.hostRate);
        s.elapsedBeats += static_cast<double>(frames) * bpm / (60.0 * static_cast<double>(s.hostRate));
        return;
    }
    s.effects.configure(patch, bpm);

    const int maxHostChunk = std::max(1, maxInternalBlock / s.factor);
    std::size_t noteIdx = 0;
    int pos = 0;
    while (pos < frames)
    {
        while (noteIdx < notes.size() && notes[noteIdx].frame <= pos)
            s.note(notes[noteIdx++], patch);

        const int nextEventFrame = noteIdx < notes.size() ? std::min(frames, notes[noteIdx].frame) : frames;
        const int chunkFrames = std::min(nextEventFrame - pos, maxHostChunk);
        s.renderChunk(left + pos, right + pos, chunkFrames, patch);
        pos += chunkFrames;
    }
}

float filterMagnitude(const Filter& filter, float frequency, double sampleRate) noexcept
{
    const auto& p = filter.values;
    const auto type = static_cast<int>(p[filt::type]);
    const auto count = sections(p[filt::slope]);
    const auto rate = static_cast<float>(sampleRate);
    const auto q = resonance(p[filt::res], p[filt::slope]);
    if (type == 1 || type == 2 || type == 12)
    {
        const auto z = std::polar(1.f, -tau * frequency / rate);
        const auto g = 1 - std::exp(-tau * std::min(p[filt::cut], rate * .45f) / rate);
        const auto pole = g / (1.f - (1 - g) * z);
        if (type == 12)
        {
            const auto t = std::tan(.5f * tau * std::min(p[filt::cut], rate * .45f) / rate);
            const auto coefficient = (1 - t) / (1 + t);
            auto ap = std::complex<float> { 1, 0 };
            const auto stage = (z - coefficient) / (1.f - coefficient * z);
            for (int i = 0; i < 2 * count; ++i) ap *= stage;
            return std::abs(.5f * (1.f + ap / (1.f - .77f * feedbackResonance(p[filt::res], p[filt::slope]) * ap)));
        }
        const auto feedback = 1.f + 2 * feedbackResonance(p[filt::res], p[filt::slope]) * pole * pole * z;
        const auto response = type == 1 ? pole * pole / feedback : (1.f - pole) * (1.f - pole) / feedback;
        return std::pow(std::abs(response), static_cast<float>(count));
    }
    const auto coefficients = biquad(type, p[filt::cut], q, p[filt::gain] / static_cast<float>(count), rate);
    if (type == 11)
    {
        const auto z = std::polar(1., -static_cast<double>(tau) * frequency / rate);
        const auto open = coefficients.response(frequency, sampleRate);
        const auto state = (2. * z / (1. + z)) * open;
        const auto feedback = .3564 * feedbackResonance(p[filt::res], p[filt::slope]);
        return static_cast<float>(std::pow(std::abs(1.8 * open / (1. + feedback * state)), count));
    }
    const auto response = coefficients.magnitude(frequency, sampleRate);
    return static_cast<float>(std::pow(response, count));
}
}
