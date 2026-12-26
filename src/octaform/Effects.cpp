// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Effects.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace musika::octaform
{
namespace
{
constexpr float tau = 2.0f * std::numbers::pi_v<float>;
constexpr double tauD = 2.0 * std::numbers::pi;

inline float sanitizeSample(float x) noexcept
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

inline float fastSinUnit(float p) noexcept
{
    const float u = (p < 0.5f) ? (p * 2.0f) : (p * 2.0f - 1.0f);
    const float par = 4.0f * u * (1.0f - u);
    const float y = par * (0.775f + 0.225f * par);
    return p < 0.5f ? y : -y;
}

inline float poleAlpha(float hz, float rate) noexcept
{
    const float clamped = std::clamp(hz, 1.0f, 0.45f * rate);
    return 1.0f - std::exp(-tau * clamped / rate);
}

engine::Biquad makeNotchBiquad(float centerHz, float qFactor, double sampleRate) noexcept
{
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(static_cast<double>(centerHz), 20.0, fs * 0.47);
    const double q = std::clamp(static_cast<double>(qFactor), 0.25, 40.0);
    const double w0 = tauD * fc / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double norm = 1.0 / (1.0 + alpha);

    engine::Biquad b;
    b.b0 = norm;
    b.b1 = -2.0 * cosW0 * norm;
    b.b2 = norm;
    b.a1 = -2.0 * cosW0 * norm;
    b.a2 = (1.0 - alpha) * norm;
    return b;
}

engine::Biquad makeLowPassBiquad(float cutoffHz, float qFactor, double sampleRate) noexcept
{
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(static_cast<double>(cutoffHz), 20.0, fs * 0.46);
    const double q = std::clamp(static_cast<double>(qFactor), 0.25, 12.0);
    const double w0 = tauD * fc / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double norm = 1.0 / (1.0 + alpha);

    engine::Biquad b;
    b.b0 = 0.5 * (1.0 - cosW0) * norm;
    b.b1 = (1.0 - cosW0) * norm;
    b.b2 = b.b0;
    b.a1 = -2.0 * cosW0 * norm;
    b.a2 = (1.0 - alpha) * norm;
    return b;
}

engine::Biquad makeBypassBiquad() noexcept
{
    return { 1.0, 0.0, 0.0, 0.0, 0.0 };
}
} // namespace

void Effects::Line::preparePow2(int minSize)
{
    const auto size = static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::max(4, minSize))));
    if (size != capacity)
    {
        data = std::make_unique_for_overwrite<float[]>(static_cast<std::size_t>(size));
        capacity = size;
    }
    mask = capacity - 1;
    std::fill_n(data.get(), size, 0.0f);
    clear();
}

void Effects::Line::zeroAndClear() noexcept
{
    if (data && capacity > 0)
        std::fill_n(data.get(), capacity, 0.0f);
    cursor = 0;
    valid = 0;
}

float Effects::Line::readPow2(float lag) const noexcept
{
    if (!data || capacity < 4)
        return 0.0f;
    const float maxLag = static_cast<float>(capacity - 2);
    lag = lag < 1.0f ? 1.0f : (lag > maxLag ? maxLag : lag);
    const int n = static_cast<int>(lag);
    if (n > valid)
        return 0.0f;
    const float* d = data.get();
    const float a = d[(cursor - n) & mask];
    const float b = (n < valid) ? d[(cursor - n - 1) & mask] : 0.0f;
    return a + (lag - static_cast<float>(n)) * (b - a);
}

void Effects::Line::pushPow2(float sample) noexcept
{
    if (!data || capacity < 4)
        return;
    data[static_cast<std::size_t>(cursor)] = sanitizeSample(sample);
    cursor = (cursor + 1) & mask;
    if (valid < capacity)
        ++valid;
}

Stereo Effects::BiquadState::process(Stereo input) noexcept
{
    const auto run = [&](float x, std::size_t ch) noexcept -> float
    {
        const double in = std::isfinite(x) ? static_cast<double>(x) : 0.0;
        const double out = coefficients.b0 * in + z1[ch];
        z1[ch] = coefficients.b1 * in - coefficients.a1 * out + z2[ch];
        z2[ch] = coefficients.b2 * in - coefficients.a2 * out;
        return sanitizeSample(static_cast<float>(out));
    };
    return { run(input.left, 0), run(input.right, 1) };
}

void Effects::prepare(double sampleRate)
{
    rate = static_cast<float>(std::clamp(sampleRate, 8000.0, 384000.0));
    const auto sizeForSec = [this](float seconds) -> int
    {
        return 8 + static_cast<int>(std::ceil(rate * seconds));
    };

    for (auto& line : chorusLines)
        line.preparePow2(sizeForSec(0.025f));
    for (auto& line : delayLines)
        line.preparePow2(sizeForSec(0.85f));
    for (auto& line : hallDiffusers)
        line.preparePow2(sizeForSec(0.025f));
    for (auto& line : hallTank)
        line.preparePow2(sizeForSec(0.075f));
    for (auto& line : drumRoomLines)
        line.preparePow2(sizeForSec(0.060f));

    // Precompute concert hall diffuser & FDN lengths & gains (prime ratios for smooth stereo decay)
    constexpr std::array<float, 4> diffSec { 0.0047f, 0.0069f, 0.0103f, 0.0137f };
    constexpr std::array<float, 4> tankSec { 0.0317f, 0.0439f, 0.0563f, 0.0691f };
    constexpr float hallDecaySec = 2.35f;
    for (std::size_t i = 0; i < hallDiffusers.size(); ++i)
        hallDiffLagInt[i] = std::clamp(static_cast<int>(std::lround(diffSec[i] * rate)), 1, hallDiffusers[i].capacity - 2);
    for (std::size_t i = 0; i < hallTank.size(); ++i)
    {
        hallLag[i] = rate * tankSec[i];
        hallTankLagInt[i] = std::clamp(static_cast<int>(std::lround(hallLag[i])), 1, hallTank[i].capacity - 2);
        hallGain[i] = std::pow(0.001f, tankSec[i] / hallDecaySec);
    }
    hallDampCoeff = poleAlpha(5200.0f, rate);
    delayLpAlpha = poleAlpha(4200.0f, rate);
    limAttack = poleAlpha(450.0f, rate);
    limRelease = poleAlpha(18.0f, rate);
    drumDampAlpha = poleAlpha(4200.0f, rate);
    drumEnvAttack = poleAlpha(180.0f, rate);
    drumEnvRelease = poleAlpha(12.0f, rate);

    chorusBaseLag = rate * 0.014f;
    chorusDepthSamples = rate * 0.0045f;
    chorusInc = 0.8f / rate;

    delayLagSamples = rate * 0.28f;
    delaySmoothLag = delayLagSamples;

    drumRoomTap1 = rate * 0.0113f;
    drumRoomTap2 = rate * 0.0197f;
    drumRoomTail = rate * 0.0467f;
    const int drumCapMax = std::max(2, drumRoomLines[0].capacity - 2);
    drumRoomTap1LInt = std::clamp(static_cast<int>(std::lround(drumRoomTap1)), 1, drumCapMax);
    drumRoomTap1RInt = std::clamp(static_cast<int>(std::lround(drumRoomTap1 * 1.07f)), 1, drumCapMax);
    drumRoomTap2LInt = std::clamp(static_cast<int>(std::lround(drumRoomTap2)), 1, drumCapMax);
    drumRoomTap2RInt = std::clamp(static_cast<int>(std::lround(drumRoomTap2 * 0.94f)), 1, drumCapMax);
    drumRoomTailLInt = std::clamp(static_cast<int>(std::lround(drumRoomTail)), 1, drumCapMax);
    drumRoomTailRInt = std::clamp(static_cast<int>(std::lround(drumRoomTail * 1.13f)), 1, drumCapMax);

    cutoutFilter.coefficients = makeBypassBiquad();
    satToneFilter.coefficients = makeLowPassBiquad(12000.0f, 0.707f, rate);

    reset();
}

void Effects::reset() noexcept
{
    cutoutFilter.reset();
    satToneFilter.reset();
    for (auto& line : chorusLines)
        line.clear();
    for (auto& line : delayLines)
        line.clear();
    for (auto& line : hallDiffusers)
        line.zeroAndClear();
    for (auto& line : hallTank)
        line.zeroAndClear();
    for (auto& line : drumRoomLines)
        line.zeroAndClear();

    chorusPhase = 0.0f;
    delayToneState = {};
    hallDampState = {};
    drumRoomDamp = {};
    drumGlueEnv = 0.0f;
    limiterEnv = 1.0f;
    lastGainReductionDb = 0.0f;
    previousRevision = 0;
    previousBpm = 0.0;
    previousCutout = {};
    previousCutout.enabled = false;
    previousCutout.centerHz = 0.0f;
    previousSatToneHz = 0.0f;
    cachedSatDrive = -1.0f;
    satWasActive = false;
    cachedLimThreshDb = -1000.0f;
    cachedDrumGlue = -1.0f;
    remaining = 0;
    tailFrames = 0;
}

void Effects::clearDrumRoom() noexcept
{
    for (auto& line : drumRoomLines)
        line.zeroAndClear();
    drumRoomDamp = {};
    drumGlueEnv = 0.0f;
}

float Effects::drumRoomEnergy() const noexcept
{
    return std::max(std::abs(drumRoomDamp[0]), std::abs(drumRoomDamp[1]));
}

void Effects::updateCutout(const Cutout11kParams& cutout) noexcept
{
    if (cutout.enabled == previousCutout.enabled
        && cutout.centerHz == previousCutout.centerHz
        && cutout.qFactor == previousCutout.qFactor)
        return;

    if (!cutout.enabled)
    {
        cutoutFilter.coefficients = makeBypassBiquad();
        cutoutFilter.reset();
    }
    else
    {
        cutoutFilter.coefficients = makeNotchBiquad(cutout.centerHz, cutout.qFactor, rate);
    }
    previousCutout = cutout;
}

void Effects::updateSatTone(float toneHz) noexcept
{
    const float clamped = std::clamp(toneHz, 1500.0f, 18000.0f);
    if (std::abs(clamped - previousSatToneHz) < 0.5f)
        return;
    satToneFilter.coefficients = makeLowPassBiquad(clamped, 0.707f, rate);
    previousSatToneHz = clamped;
}

void Effects::updateSatDrive(float satDrive) noexcept
{
    const float d = std::clamp(satDrive, 0.0f, 1.0f);
    if (d == cachedSatDrive)
        return;
    cachedSatDrive = d;
    cachedSatPre = 1.0f + 3.2f * d;
    cachedSatNorm = 1.0f / softTanh(cachedSatPre);
    cachedSatMix = std::clamp(0.35f + 0.65f * d, 0.0f, 1.0f);
}

void Effects::updateLimiterThreshold(float threshDb) noexcept
{
    const float clamped = std::clamp(threshDb, -24.0f, 0.0f);
    if (clamped == cachedLimThreshDb)
        return;
    cachedLimThreshDb = clamped;
    cachedLimThreshold = std::pow(10.0f, clamped / 20.0f);
}

void Effects::updateDrumGlue(float tapeGlue) noexcept
{
    const float g = std::clamp(tapeGlue, 0.0f, 1.0f);
    if (g == cachedDrumGlue)
        return;
    cachedDrumGlue = g;
    cachedDrumDrive = 1.0f + 1.85f * g;
    const float makeup = 1.0f + 0.38f * g;
    cachedDrumInvTanhMakeup = makeup / softTanh(cachedDrumDrive);
}

void Effects::configure(const Patch& patch, double bpm) noexcept
{
    if (previousRevision != 0 && previousRevision == patch.revision && previousBpm == bpm)
        return;

    updateCutout(patch.cutout);
    updateSatTone(patch.fx.satToneHz);
    updateSatDrive(patch.fx.satDrive);
    updateLimiterThreshold(patch.fx.limiterThresholdDb);
    updateDrumGlue(patch.drum.tapeGlue);

    chorusInc = std::clamp(patch.fx.chorusRateHz, 0.1f, 4.0f) / rate;
    delayLagSamples = std::clamp(patch.fx.delayTimeSec, 0.06f, 0.75f) * rate;
    if (previousRevision == 0)
        delaySmoothLag = delayLagSamples;

    float tailSec = 0.0f;
    if (patch.fx.delayEnabled && patch.fx.delayMix > 0.001f)
    {
        const float fb = std::clamp(patch.fx.delayFeedback, 0.0f, 0.75f);
        const float repeats = fb > 0.01f
            ? std::max(1.0f, std::ceil(std::log(0.0005f) / std::log(fb)))
            : 1.0f;
        tailSec = std::max(tailSec, patch.fx.delayTimeSec * repeats);
    }
    if (patch.fx.reverbEnabled && patch.fx.reverbMix > 0.001f)
        tailSec = std::max(tailSec, 2.5f);
    if (patch.fx.chorusEnabled && patch.fx.chorusMix > 0.001f)
        tailSec = std::max(tailSec, 0.08f);

    tailFrames = static_cast<int>(std::ceil(tailSec * rate));
    previousRevision = patch.revision;
    previousBpm = bpm;
}

void Effects::processDrumBusBlock(float* left, float* right, int frames, const DrumBusParams& drum) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    if (!left || !right || frames <= 0)
        return;

    const float roomMix = std::clamp(drum.roomMix, 0.0f, 0.8f);
    const float tapeGlue = std::clamp(drum.tapeGlue, 0.0f, 1.0f);
    if (roomMix <= 0.0005f && tapeGlue <= 0.0005f)
        return;

    bool active = false;
    if (roomMix > 0.0005f && drumRoomLines[0].data && drumRoomLines[1].data)
    {
        const float dampAlpha = drumDampAlpha;
        const float feedback = 0.34f + 0.30f * roomMix;
        float* d0 = drumRoomLines[0].data.get();
        float* d1 = drumRoomLines[1].data.get();
        const int m0 = drumRoomLines[0].mask;
        const int m1 = drumRoomLines[1].mask;
        int c0 = drumRoomLines[0].cursor;
        int c1 = drumRoomLines[1].cursor;
        float damp0 = drumRoomDamp[0];
        float damp1 = drumRoomDamp[1];
        const int tap1L = drumRoomTap1LInt;
        const int tap1R = drumRoomTap1RInt;
        const int tap2L = drumRoomTap2LInt;
        const int tap2R = drumRoomTap2RInt;
        const int tailLInt = drumRoomTailLInt;
        const int tailRInt = drumRoomTailRInt;

        for (int i = 0; i < frames; ++i)
        {
            const float l = left[i];
            const float r = right[i];
            if (std::max(std::abs(l), std::abs(r)) > 1e-5f)
                active = true;

            const float erL = 0.55f * d0[(c0 - tap1L) & m0] + 0.35f * d1[(c1 - tap2L) & m1];
            const float erR = 0.55f * d1[(c1 - tap1R) & m1] + 0.35f * d0[(c0 - tap2R) & m0];
            const float tailL = d0[(c0 - tailLInt) & m0];
            const float tailR = d1[(c1 - tailRInt) & m1];

            damp0 += dampAlpha * (tailL - damp0);
            damp1 += dampAlpha * (tailR - damp1);

            d0[c0] = l + feedback * damp1;
            d1[c1] = r + feedback * damp0;
            c0 = (c0 + 1) & m0;
            c1 = (c1 + 1) & m1;

            left[i] = l + (0.45f * erL + 0.55f * damp0) * roomMix;
            right[i] = r + (0.45f * erR + 0.55f * damp1) * roomMix;
        }

        drumRoomLines[0].cursor = c0;
        drumRoomLines[1].cursor = c1;
        drumRoomDamp[0] = sanitizeSample(damp0);
        drumRoomDamp[1] = sanitizeSample(damp1);
    }

    if (tapeGlue > 0.0005f)
    {
        updateDrumGlue(tapeGlue);
        const float envAttack = drumEnvAttack;
        const float envRelease = drumEnvRelease;
        const float drive = cachedDrumDrive;
        const float invTanhMakeup = cachedDrumInvTanhMakeup;
        constexpr float threshold = 0.36f;
        constexpr float ratio = 0.32f;
        float env = drumGlueEnv;

        for (int i = 0; i < frames; ++i)
        {
            const float l = left[i];
            const float r = right[i];
            const float peak = std::max(std::abs(l), std::abs(r));
            const float coeff = peak > env ? envAttack : envRelease;
            env += coeff * (peak - env);

            float compGain = 1.0f;
            if (env > threshold)
            {
                const float target = threshold + (env - threshold) * ratio;
                compGain = target / (env + 1e-6f);
            }
            const float gainDrive = compGain * drive;
            const float gluedL = softTanh(l * gainDrive) * invTanhMakeup;
            const float gluedR = softTanh(r * gainDrive) * invTanhMakeup;

            left[i] = l + tapeGlue * (gluedL - l);
            right[i] = r + tapeGlue * (gluedR - r);
        }
        drumGlueEnv = sanitizeSample(env);
    }

    if (active && roomMix > 0.001f)
        remaining = std::max(remaining, static_cast<int>(rate * 0.45f));
}

Stereo Effects::processSaturation(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.satEnabled || fx.satDrive <= 0.0005f)
    {
        if (satWasActive)
        {
            satToneFilter.reset();
            satWasActive = false;
        }
        return input;
    }
    satWasActive = true;
    updateSatDrive(fx.satDrive);

    Stereo sat { softTanh(input.left * cachedSatPre) * cachedSatNorm,
                 softTanh(input.right * cachedSatPre) * cachedSatNorm };
    sat = satToneFilter.process(sat);
    return {
        input.left + cachedSatMix * (sat.left - input.left),
        input.right + cachedSatMix * (sat.right - input.right)
    };
}

Stereo Effects::processChorus(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.chorusEnabled || fx.chorusMix <= 0.0005f)
        return input;

    chorusPhase += chorusInc;
    if (chorusPhase >= 1.0f)
        chorusPhase -= 1.0f;

    const float lfoL = fastSinUnit(chorusPhase);
    const float phR = chorusPhase + 0.25f;
    const float lfoR = fastSinUnit(phR >= 1.0f ? phR - 1.0f : phR);
    const float lagL = chorusBaseLag + chorusDepthSamples * lfoL;
    const float lagR = chorusBaseLag + chorusDepthSamples * lfoR;

    const float wetL = chorusLines[0].readPow2(lagL);
    const float wetR = chorusLines[1].readPow2(lagR);
    chorusLines[0].pushPow2(input.left);
    chorusLines[1].pushPow2(input.right);

    const float mix = std::clamp(fx.chorusMix, 0.0f, 0.8f);
    return {
        input.left + mix * (wetL - input.left),
        input.right + mix * (wetR - input.right)
    };
}

Stereo Effects::processDelay(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.delayEnabled || fx.delayMix <= 0.0005f)
        return input;

    delaySmoothLag += 0.002f * (delayLagSamples - delaySmoothLag);
    const float lagL = delaySmoothLag;
    const float lagR = std::max(1.0f, delaySmoothLag * 0.992f + 1.0f);

    const float tapL = delayLines[0].readPow2(lagL);
    const float tapR = delayLines[1].readPow2(lagR);

    delayToneState.left += delayLpAlpha * (tapL - delayToneState.left);
    delayToneState.right += delayLpAlpha * (tapR - delayToneState.right);

    const float fb = std::clamp(fx.delayFeedback, 0.0f, 0.75f);
    // Subtle stereo ping-pong cross-feedback for spacious echoes
    delayLines[0].pushPow2(input.left + fb * (0.72f * delayToneState.left + 0.28f * delayToneState.right));
    delayLines[1].pushPow2(input.right + fb * (0.72f * delayToneState.right + 0.28f * delayToneState.left));

    const float mix = std::clamp(fx.delayMix, 0.0f, 0.6f);
    return {
        input.left + tapL * mix,
        input.right + tapR * mix
    };
}

Stereo Effects::processReverb(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.reverbEnabled || fx.reverbMix <= 0.0005f || !hallDiffusers[0].data || !hallTank[0].data)
        return input;

    // 4-stage short all-pass input diffusion (fixed integer lags)
    float mono = 0.5f * (input.left + input.right);
    for (std::size_t i = 0; i < 4; ++i)
    {
        const float delayed = hallDiffusers[i].readFixedInt(hallDiffLagInt[i]);
        const float in = mono + 0.50f * delayed;
        hallDiffusers[i].pushFast(in);
        mono = delayed - 0.50f * in;
    }

    // 4-line Hadamard FDN concert hall tank with high-frequency damping
    std::array<float, 4> d {};
    float sum = 0.0f;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const float read = hallTank[i].readFixedInt(hallTankLagInt[i]);
        hallDampState[i] += hallDampCoeff * (read - hallDampState[i]);
        d[i] = hallDampState[i];
        sum += d[i];
    }
    const float halfSum = 0.5f * sum;

    hallTank[0].pushFast(0.5f * (mono + 0.25f * input.left)  + (d[0] - halfSum) * hallGain[0]);
    hallTank[1].pushFast(0.5f * (mono + 0.25f * input.right) + (d[1] - halfSum) * hallGain[1]);
    hallTank[2].pushFast(0.5f * (mono - 0.25f * input.left)  + (d[2] - halfSum) * hallGain[2]);
    hallTank[3].pushFast(0.5f * (mono - 0.25f * input.right) + (d[3] - halfSum) * hallGain[3]);

    const float wetL = (d[0] - d[2]) * 0.58f;
    const float wetR = (d[1] - d[3]) * 0.58f;
    const float mix = std::clamp(fx.reverbMix, 0.0f, 0.8f);
    return {
        input.left + wetL * mix,
        input.right + wetR * mix
    };
}

Stereo Effects::processLimiter(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.limiterEnabled)
    {
        limiterEnv += 0.01f * (1.0f - limiterEnv);
        lastGainReductionDb = 0.0f;
        return {
            std::clamp(sanitizeSample(input.left), -1.0f, 1.0f),
            std::clamp(sanitizeSample(input.right), -1.0f, 1.0f)
        };
    }

    updateLimiterThreshold(fx.limiterThresholdDb);
    const float threshold = cachedLimThreshold;
    const float peak = std::max(std::abs(input.left), std::abs(input.right));
    const float targetGain = (peak > threshold && peak > 1e-6f) ? (threshold / peak) : 1.0f;

    const float coeff = targetGain < limiterEnv ? limAttack : limRelease;
    limiterEnv += coeff * (targetGain - limiterEnv);
    limiterEnv = std::clamp(limiterEnv, 0.0f, 1.0f);

    lastGainReductionDb = (limiterEnv < 0.9999f && limiterEnv > 1e-6f)
        ? 20.0f * std::log10(limiterEnv)
        : 0.0f;
    if (lastGainReductionDb > 0.0f)
        lastGainReductionDb = 0.0f;

    constexpr float invLimScale = 1.0f / 1.02f;
    const float outL = softTanh(input.left * limiterEnv * 1.02f) * invLimScale;
    const float outR = softTanh(input.right * limiterEnv * 1.02f) * invLimScale;
    return { sanitizeSample(outL), sanitizeSample(outR) };
}

Stereo Effects::process(Stereo input, const Patch& patch) noexcept
{
    Stereo sig { sanitizeSample(input.left), sanitizeSample(input.right) };

    const float inPeak = std::max(std::abs(sig.left), std::abs(sig.right));
    if (inPeak > 1e-5f)
        remaining = std::max(remaining, tailFrames);
    else if (remaining > 0)
        --remaining;

    // 1. GM 11 kHz Cutout notch filter
    if (patch.cutout.enabled)
        sig = cutoutFilter.process(sig);

    // 2. Analog Saturation
    sig = processSaturation(sig, patch.fx);

    // 3. Stereo Chorus
    sig = processChorus(sig, patch.fx);

    // 4. Tempo Echo Delay
    sig = processDelay(sig, patch.fx);

    // 5. Concert Hall Reverb
    sig = processReverb(sig, patch.fx);

    // 6. Master Gain
    const float gain = std::clamp(patch.fx.masterGain, 0.0f, 1.0f);
    sig.left *= gain;
    sig.right *= gain;

    // 7. Soft Limiter
    sig = processLimiter(sig, patch.fx);

    return sig;
}

void Effects::processBlock(float* left, float* right, int frames, const Patch& patch) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    if (!left || !right || frames <= 0)
        return;

    updateCutout(patch.cutout);
    updateSatTone(patch.fx.satToneHz);
    chorusInc = std::clamp(patch.fx.chorusRateHz, 0.1f, 4.0f) / rate;
    delayLagSamples = std::clamp(patch.fx.delayTimeSec, 0.06f, 0.75f) * rate;

    // Single pass: sanitize non-finite inputs & measure block peak for silent fast-path / tail tracking
    float blockPeak = 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        const float l = sanitizeSample(left[i]);
        const float r = sanitizeSample(right[i]);
        left[i] = l;
        right[i] = r;
        blockPeak = std::max(blockPeak, std::max(std::abs(l), std::abs(r)));
    }

    if (blockPeak > 1e-5f)
    {
        remaining = std::max(remaining, tailFrames);
    }
    else if (remaining == 0 && blockPeak <= 1e-6f)
    {
        std::fill_n(left, frames, 0.0f);
        std::fill_n(right, frames, 0.0f);
        limiterEnv = 1.0f;
        lastGainReductionDb = 0.0f;
        return;
    }
    else if (remaining > 0)
    {
        remaining = std::max(0, remaining - frames);
    }

    // Stage 1: GM 11 kHz Cutout notch filter
    if (patch.cutout.enabled)
    {
        const double b0 = cutoutFilter.coefficients.b0;
        const double b1 = cutoutFilter.coefficients.b1;
        const double b2 = cutoutFilter.coefficients.b2;
        const double a1 = cutoutFilter.coefficients.a1;
        const double a2 = cutoutFilter.coefficients.a2;
        double z1L = cutoutFilter.z1[0];
        double z2L = cutoutFilter.z2[0];
        double z1R = cutoutFilter.z1[1];
        double z2R = cutoutFilter.z2[1];

        for (int i = 0; i < frames; ++i)
        {
            const double inL = static_cast<double>(left[i]);
            const double outL = b0 * inL + z1L;
            z1L = b1 * inL - a1 * outL + z2L;
            z2L = b2 * inL - a2 * outL;
            left[i] = static_cast<float>(outL);

            const double inR = static_cast<double>(right[i]);
            const double outR = b0 * inR + z1R;
            z1R = b1 * inR - a1 * outR + z2R;
            z2R = b2 * inR - a2 * outR;
            right[i] = static_cast<float>(outR);
        }

        cutoutFilter.z1[0] = std::isfinite(z1L) ? z1L : 0.0;
        cutoutFilter.z2[0] = std::isfinite(z2L) ? z2L : 0.0;
        cutoutFilter.z1[1] = std::isfinite(z1R) ? z1R : 0.0;
        cutoutFilter.z2[1] = std::isfinite(z2R) ? z2R : 0.0;
    }

    // Stage 2: Analog Saturation
    if (patch.fx.satEnabled && patch.fx.satDrive > 0.0005f)
    {
        satWasActive = true;
        updateSatDrive(patch.fx.satDrive);
        const float pre = cachedSatPre;
        const float norm = cachedSatNorm;
        const float mix = cachedSatMix;

        const double b0 = satToneFilter.coefficients.b0;
        const double b1 = satToneFilter.coefficients.b1;
        const double b2 = satToneFilter.coefficients.b2;
        const double a1 = satToneFilter.coefficients.a1;
        const double a2 = satToneFilter.coefficients.a2;
        double z1L = satToneFilter.z1[0];
        double z2L = satToneFilter.z2[0];
        double z1R = satToneFilter.z1[1];
        double z2R = satToneFilter.z2[1];

        for (int i = 0; i < frames; ++i)
        {
            const float inL = left[i];
            const float inR = right[i];
            const double satL = static_cast<double>(softTanh(inL * pre) * norm);
            const double satR = static_cast<double>(softTanh(inR * pre) * norm);

            const double filtL = b0 * satL + z1L;
            z1L = b1 * satL - a1 * filtL + z2L;
            z2L = b2 * satL - a2 * filtL;

            const double filtR = b0 * satR + z1R;
            z1R = b1 * satR - a1 * filtR + z2R;
            z2R = b2 * satR - a2 * filtR;

            left[i] = inL + mix * (static_cast<float>(filtL) - inL);
            right[i] = inR + mix * (static_cast<float>(filtR) - inR);
        }

        satToneFilter.z1[0] = std::isfinite(z1L) ? z1L : 0.0;
        satToneFilter.z2[0] = std::isfinite(z2L) ? z2L : 0.0;
        satToneFilter.z1[1] = std::isfinite(z1R) ? z1R : 0.0;
        satToneFilter.z2[1] = std::isfinite(z2R) ? z2R : 0.0;
    }
    else if (satWasActive)
    {
        satToneFilter.reset();
        satWasActive = false;
    }

    // Stage 3: Stereo Chorus
    if (patch.fx.chorusEnabled && patch.fx.chorusMix > 0.0005f)
    {
        const float mix = std::clamp(patch.fx.chorusMix, 0.0f, 0.8f);
        const float inc = chorusInc;
        const float baseLag = chorusBaseLag;
        const float depth = chorusDepthSamples;
        float ph = chorusPhase;

        for (int i = 0; i < frames; ++i)
        {
            ph += inc;
            if (ph >= 1.0f)
                ph -= 1.0f;

            const float lfoL = fastSinUnit(ph);
            const float phR = ph + 0.25f;
            const float lfoR = fastSinUnit(phR >= 1.0f ? phR - 1.0f : phR);

            const float inL = left[i];
            const float inR = right[i];
            const float wetL = chorusLines[0].readPow2(baseLag + depth * lfoL);
            const float wetR = chorusLines[1].readPow2(baseLag + depth * lfoR);
            chorusLines[0].pushPow2(inL);
            chorusLines[1].pushPow2(inR);

            left[i] = inL + mix * (wetL - inL);
            right[i] = inR + mix * (wetR - inR);
        }
        chorusPhase = ph;
    }

    // Stage 4: Tempo Echo Delay
    if (patch.fx.delayEnabled && patch.fx.delayMix > 0.0005f)
    {
        const float lpAlpha = delayLpAlpha;
        const float fb = std::clamp(patch.fx.delayFeedback, 0.0f, 0.75f);
        const float mix = std::clamp(patch.fx.delayMix, 0.0f, 0.6f);
        const float targetLag = delayLagSamples;
        float smoothLag = delaySmoothLag;
        float toneL = delayToneState.left;
        float toneR = delayToneState.right;

        for (int i = 0; i < frames; ++i)
        {
            smoothLag += 0.002f * (targetLag - smoothLag);
            const float lagL = smoothLag;
            const float lagR = std::max(1.0f, smoothLag * 0.992f + 1.0f);
            const float tapL = delayLines[0].readPow2(lagL);
            const float tapR = delayLines[1].readPow2(lagR);
            toneL += lpAlpha * (tapL - toneL);
            toneR += lpAlpha * (tapR - toneR);
            const float inL = left[i];
            const float inR = right[i];
            delayLines[0].pushPow2(inL + fb * (0.72f * toneL + 0.28f * toneR));
            delayLines[1].pushPow2(inR + fb * (0.72f * toneR + 0.28f * toneL));
            left[i] = inL + tapL * mix;
            right[i] = inR + tapR * mix;
        }
        delaySmoothLag = smoothLag;
        delayToneState.left = sanitizeSample(toneL);
        delayToneState.right = sanitizeSample(toneR);
    }

    // Stage 5: Concert Hall Reverb (fixed-lag power-of-2 direct circular access)
    if (patch.fx.reverbEnabled && patch.fx.reverbMix > 0.0005f && hallDiffusers[0].data && hallTank[0].data)
    {
        const float mix = std::clamp(patch.fx.reverbMix, 0.0f, 0.8f);
        const float wetScale = 0.58f * mix;
        const float dampCoeff = hallDampCoeff;

        float* df0 = hallDiffusers[0].data.get();
        float* df1 = hallDiffusers[1].data.get();
        float* df2 = hallDiffusers[2].data.get();
        float* df3 = hallDiffusers[3].data.get();
        const int dm0 = hallDiffusers[0].mask, dl0 = hallDiffLagInt[0];
        const int dm1 = hallDiffusers[1].mask, dl1 = hallDiffLagInt[1];
        const int dm2 = hallDiffusers[2].mask, dl2 = hallDiffLagInt[2];
        const int dm3 = hallDiffusers[3].mask, dl3 = hallDiffLagInt[3];
        int dc0 = hallDiffusers[0].cursor;
        int dc1 = hallDiffusers[1].cursor;
        int dc2 = hallDiffusers[2].cursor;
        int dc3 = hallDiffusers[3].cursor;

        float* tk0 = hallTank[0].data.get();
        float* tk1 = hallTank[1].data.get();
        float* tk2 = hallTank[2].data.get();
        float* tk3 = hallTank[3].data.get();
        const int tm0 = hallTank[0].mask, tl0 = hallTankLagInt[0];
        const int tm1 = hallTank[1].mask, tl1 = hallTankLagInt[1];
        const int tm2 = hallTank[2].mask, tl2 = hallTankLagInt[2];
        const int tm3 = hallTank[3].mask, tl3 = hallTankLagInt[3];
        int tc0 = hallTank[0].cursor;
        int tc1 = hallTank[1].cursor;
        int tc2 = hallTank[2].cursor;
        int tc3 = hallTank[3].cursor;

        const float g0 = hallGain[0], g1 = hallGain[1], g2 = hallGain[2], g3 = hallGain[3];
        float ds0 = hallDampState[0], ds1 = hallDampState[1], ds2 = hallDampState[2], ds3 = hallDampState[3];

        for (int i = 0; i < frames; ++i)
        {
            const float inL = left[i];
            const float inR = right[i];
            float mono = 0.5f * (inL + inR);

            // 4-stage all-pass input diffusion
            {
                const float del = df0[(dc0 - dl0) & dm0];
                const float ap = mono + 0.50f * del;
                df0[dc0] = ap;
                dc0 = (dc0 + 1) & dm0;
                mono = del - 0.50f * ap;
            }
            {
                const float del = df1[(dc1 - dl1) & dm1];
                const float ap = mono + 0.50f * del;
                df1[dc1] = ap;
                dc1 = (dc1 + 1) & dm1;
                mono = del - 0.50f * ap;
            }
            {
                const float del = df2[(dc2 - dl2) & dm2];
                const float ap = mono + 0.50f * del;
                df2[dc2] = ap;
                dc2 = (dc2 + 1) & dm2;
                mono = del - 0.50f * ap;
            }
            {
                const float del = df3[(dc3 - dl3) & dm3];
                const float ap = mono + 0.50f * del;
                df3[dc3] = ap;
                dc3 = (dc3 + 1) & dm3;
                mono = del - 0.50f * ap;
            }

            // 4-line Hadamard FDN tank
            ds0 += dampCoeff * (tk0[(tc0 - tl0) & tm0] - ds0);
            ds1 += dampCoeff * (tk1[(tc1 - tl1) & tm1] - ds1);
            ds2 += dampCoeff * (tk2[(tc2 - tl2) & tm2] - ds2);
            ds3 += dampCoeff * (tk3[(tc3 - tl3) & tm3] - ds3);
            const float halfSum = 0.5f * (ds0 + ds1 + ds2 + ds3);

            const float hMono = 0.5f * mono;
            const float qL = 0.125f * inL;
            const float qR = 0.125f * inR;
            tk0[tc0] = (hMono + qL) + (ds0 - halfSum) * g0;
            tk1[tc1] = (hMono + qR) + (ds1 - halfSum) * g1;
            tk2[tc2] = (hMono - qL) + (ds2 - halfSum) * g2;
            tk3[tc3] = (hMono - qR) + (ds3 - halfSum) * g3;
            tc0 = (tc0 + 1) & tm0;
            tc1 = (tc1 + 1) & tm1;
            tc2 = (tc2 + 1) & tm2;
            tc3 = (tc3 + 1) & tm3;

            left[i] = inL + (ds0 - ds2) * wetScale;
            right[i] = inR + (ds1 - ds3) * wetScale;
        }

        hallDiffusers[0].cursor = dc0;
        hallDiffusers[1].cursor = dc1;
        hallDiffusers[2].cursor = dc2;
        hallDiffusers[3].cursor = dc3;
        hallTank[0].cursor = tc0;
        hallTank[1].cursor = tc1;
        hallTank[2].cursor = tc2;
        hallTank[3].cursor = tc3;
        hallDampState[0] = sanitizeSample(ds0);
        hallDampState[1] = sanitizeSample(ds1);
        hallDampState[2] = sanitizeSample(ds2);
        hallDampState[3] = sanitizeSample(ds3);
    }

    // Stage 6 & 7: Master Gain + Soft Limiter
    const float gain = std::clamp(patch.fx.masterGain, 0.0f, 1.0f);
    if (!patch.fx.limiterEnabled)
    {
        float env = limiterEnv;
        for (int i = 0; i < frames; ++i)
        {
            env += 0.01f * (1.0f - env);
            left[i] = std::clamp(sanitizeSample(left[i] * gain), -1.0f, 1.0f);
            right[i] = std::clamp(sanitizeSample(right[i] * gain), -1.0f, 1.0f);
        }
        limiterEnv = env;
        lastGainReductionDb = 0.0f;
    }
    else
    {
        updateLimiterThreshold(patch.fx.limiterThresholdDb);
        const float limThreshold = cachedLimThreshold;
        const float attack = limAttack;
        const float release = limRelease;
        constexpr float invLimScale = 1.0f / 1.02f;
        float env = limiterEnv;

        for (int i = 0; i < frames; ++i)
        {
            const float l = left[i] * gain;
            const float r = right[i] * gain;
            const float peak = std::max(std::abs(l), std::abs(r));
            const float targetGain = (peak > limThreshold && peak > 1e-6f) ? (limThreshold / peak) : 1.0f;
            const float coeff = targetGain < env ? attack : release;
            env += coeff * (targetGain - env);
            env = std::clamp(env, 0.0f, 1.0f);
            const float driveScale = env * 1.02f;
            left[i] = sanitizeSample(softTanh(l * driveScale) * invLimScale);
            right[i] = sanitizeSample(softTanh(r * driveScale) * invLimScale);
        }

        limiterEnv = env;
        lastGainReductionDb = (limiterEnv < 0.9999f && limiterEnv > 1e-6f)
            ? 20.0f * std::log10(limiterEnv)
            : 0.0f;
        if (lastGainReductionDb > 0.0f)
            lastGainReductionDb = 0.0f;
    }
}

float cutoutMagnitude(const Cutout11kParams& params, float frequencyHz, double sampleRate) noexcept
{
    if (!params.enabled || sampleRate <= 0.0 || frequencyHz <= 0.0f || !std::isfinite(frequencyHz))
        return 1.0f;
    const auto biquad = makeNotchBiquad(params.centerHz, params.qFactor, sampleRate);
    return static_cast<float>(biquad.magnitude(static_cast<double>(frequencyHz), sampleRate));
}
} // namespace musika::octaform
