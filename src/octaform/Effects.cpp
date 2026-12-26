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

    // Precompute concert hall FDN lengths & gains (prime ratios for smooth stereo decay)
    constexpr std::array<float, 4> tankSec { 0.0317f, 0.0439f, 0.0563f, 0.0691f };
    constexpr float hallDecaySec = 2.35f;
    for (std::size_t i = 0; i < hallTank.size(); ++i)
    {
        hallLag[i] = rate * tankSec[i];
        hallGain[i] = std::pow(0.001f, tankSec[i] / hallDecaySec);
    }
    hallDampCoeff = poleAlpha(5200.0f, rate);

    chorusBaseLag = rate * 0.014f;
    chorusDepthSamples = rate * 0.0045f;
    chorusInc = 0.8f / rate;

    delayLagSamples = rate * 0.28f;
    delaySmoothLag = delayLagSamples;

    drumRoomTap1 = rate * 0.0113f;
    drumRoomTap2 = rate * 0.0197f;
    drumRoomTail = rate * 0.0467f;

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
        line.clear();
    for (auto& line : hallTank)
        line.clear();
    for (auto& line : drumRoomLines)
        line.clear();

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
    remaining = 0;
    tailFrames = 0;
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

void Effects::configure(const Patch& patch, double bpm) noexcept
{
    if (previousRevision != 0 && previousRevision == patch.revision && previousBpm == bpm)
        return;

    updateCutout(patch.cutout);
    updateSatTone(patch.fx.satToneHz);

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
    const float dampAlpha = poleAlpha(4200.0f, rate);
    const float envAttack = poleAlpha(180.0f, rate);
    const float envRelease = poleAlpha(12.0f, rate);
    const float feedback = 0.34f + 0.30f * roomMix;

    bool active = false;
    for (int i = 0; i < frames; ++i)
    {
        float l = sanitizeSample(left[i]);
        float r = sanitizeSample(right[i]);

        if (std::max(std::abs(l), std::abs(r)) > 1e-5f)
            active = true;

        // Compact stereo early-reflection + cross-fed damped room bus
        if (roomMix > 0.0005f)
        {
            const float erL = 0.55f * drumRoomLines[0].readPow2(drumRoomTap1)
                            + 0.35f * drumRoomLines[1].readPow2(drumRoomTap2);
            const float erR = 0.55f * drumRoomLines[1].readPow2(drumRoomTap1 * 1.07f)
                            + 0.35f * drumRoomLines[0].readPow2(drumRoomTap2 * 0.94f);
            const float tailL = drumRoomLines[0].readPow2(drumRoomTail);
            const float tailR = drumRoomLines[1].readPow2(drumRoomTail * 1.13f);

            drumRoomDamp[0] += dampAlpha * (tailL - drumRoomDamp[0]);
            drumRoomDamp[1] += dampAlpha * (tailR - drumRoomDamp[1]);

            drumRoomLines[0].pushPow2(l + feedback * drumRoomDamp[1]);
            drumRoomLines[1].pushPow2(r + feedback * drumRoomDamp[0]);

            const float wetL = 0.45f * erL + 0.55f * drumRoomDamp[0];
            const float wetR = 0.45f * erR + 0.55f * drumRoomDamp[1];
            l += wetL * roomMix;
            r += wetR * roomMix;
        }

        // Parallel analog tape glue compressor + soft saturator
        if (tapeGlue > 0.0005f)
        {
            const float peak = std::max(std::abs(l), std::abs(r));
            const float coeff = peak > drumGlueEnv ? envAttack : envRelease;
            drumGlueEnv += coeff * (peak - drumGlueEnv);

            const float threshold = 0.36f;
            float compGain = 1.0f;
            if (drumGlueEnv > threshold)
            {
                const float ratio = 0.32f;
                const float target = threshold + (drumGlueEnv - threshold) * ratio;
                compGain = target / (drumGlueEnv + 1e-6f);
            }
            const float drive = 1.0f + 1.85f * tapeGlue;
            const float makeup = 1.0f + 0.38f * tapeGlue;
            const float gluedL = softTanh(l * compGain * drive) * (makeup / softTanh(drive));
            const float gluedR = softTanh(r * compGain * drive) * (makeup / softTanh(drive));

            l += tapeGlue * (gluedL - l);
            r += tapeGlue * (gluedR - r);
        }

        left[i] = sanitizeSample(l);
        right[i] = sanitizeSample(r);
    }

    if (active && roomMix > 0.001f)
        remaining = std::max(remaining, static_cast<int>(rate * 0.45f));
}

Stereo Effects::processSaturation(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.satEnabled)
    {
        satToneFilter.reset();
        return input;
    }
    const float drive = std::clamp(fx.satDrive, 0.0f, 1.0f);
    if (drive <= 0.0005f)
    {
        satToneFilter.reset();
        return input;
    }

    const float pre = 1.0f + 3.2f * drive;
    const float norm = 1.0f / softTanh(pre);
    Stereo sat { softTanh(input.left * pre) * norm, softTanh(input.right * pre) * norm };
    sat = satToneFilter.process(sat);
    const float mix = std::clamp(0.35f + 0.65f * drive, 0.0f, 1.0f);
    return {
        input.left + mix * (sat.left - input.left),
        input.right + mix * (sat.right - input.right)
    };
}

Stereo Effects::processChorus(Stereo input, const FxParams& fx) noexcept
{
    if (!fx.chorusEnabled || fx.chorusMix <= 0.0005f)
        return input;

    chorusPhase += chorusInc;
    if (chorusPhase >= 1.0f)
        chorusPhase -= 1.0f;

    const float lfoL = std::sin(tau * chorusPhase);
    const float lfoR = std::cos(tau * chorusPhase);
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

    const float lpAlpha = poleAlpha(4200.0f, rate);
    delayToneState.left += lpAlpha * (tapL - delayToneState.left);
    delayToneState.right += lpAlpha * (tapR - delayToneState.right);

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
    if (!fx.reverbEnabled || fx.reverbMix <= 0.0005f)
        return input;

    // 4-stage short all-pass input diffusion
    constexpr std::array<float, 4> diffSec { 0.0047f, 0.0069f, 0.0103f, 0.0137f };
    float mono = 0.5f * (input.left + input.right);
    for (std::size_t i = 0; i < hallDiffusers.size(); ++i)
    {
        const float delayed = hallDiffusers[i].readPow2(diffSec[i] * rate);
        const float in = mono + 0.50f * delayed;
        hallDiffusers[i].pushPow2(in);
        mono = delayed - 0.50f * in;
    }

    // 4-line Hadamard FDN concert hall tank with high-frequency damping
    std::array<float, 4> d {};
    float sum = 0.0f;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const float read = hallTank[i].readPow2(hallLag[i]);
        hallDampState[i] += hallDampCoeff * (read - hallDampState[i]);
        d[i] = hallDampState[i];
        sum += d[i];
    }
    const float halfSum = 0.5f * sum;

    const std::array<float, 4> inj {
        mono + 0.25f * input.left,
        mono + 0.25f * input.right,
        mono - 0.25f * input.left,
        mono - 0.25f * input.right
    };

    for (std::size_t i = 0; i < 4; ++i)
        hallTank[i].pushPow2(0.5f * inj[i] + (d[i] - halfSum) * hallGain[i]);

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

    const float threshDb = std::clamp(fx.limiterThresholdDb, -24.0f, 0.0f);
    const float threshold = std::pow(10.0f, threshDb / 20.0f);
    const float peak = std::max(std::abs(input.left), std::abs(input.right));
    const float targetGain = (peak > threshold && peak > 1e-6f) ? (threshold / peak) : 1.0f;

    const float attack = poleAlpha(450.0f, rate);
    const float release = poleAlpha(18.0f, rate);
    const float coeff = targetGain < limiterEnv ? attack : release;
    limiterEnv += coeff * (targetGain - limiterEnv);
    limiterEnv = std::clamp(limiterEnv, 0.0f, 1.0f);

    lastGainReductionDb = (limiterEnv < 0.9999f && limiterEnv > 1e-6f)
        ? 20.0f * std::log10(limiterEnv)
        : 0.0f;
    if (lastGainReductionDb > 0.0f)
        lastGainReductionDb = 0.0f;

    const float outL = softTanh(input.left * limiterEnv * 1.02f) / 1.02f;
    const float outR = softTanh(input.right * limiterEnv * 1.02f) / 1.02f;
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

    // Fast-path completely silent blocks when no FX tail is active
    if (remaining == 0)
    {
        bool anyInput = false;
        for (int i = 0; i < frames; ++i)
        {
            if (std::abs(left[i]) > 1e-6f || std::abs(right[i]) > 1e-6f)
            {
                anyInput = true;
                break;
            }
        }
        if (!anyInput)
        {
            std::fill_n(left, frames, 0.0f);
            std::fill_n(right, frames, 0.0f);
            limiterEnv = 1.0f;
            lastGainReductionDb = 0.0f;
            return;
        }
    }

    // Hoist block-constant filter/limiter coefficients out of per-sample loop
    const float delayLpAlpha = poleAlpha(4200.0f, rate);
    const float limThreshDb = std::clamp(patch.fx.limiterThresholdDb, -24.0f, 0.0f);
    const float limThreshold = std::pow(10.0f, limThreshDb / 20.0f);
    const float limAttack = poleAlpha(450.0f, rate);
    const float limRelease = poleAlpha(18.0f, rate);
    const float gain = std::clamp(patch.fx.masterGain, 0.0f, 1.0f);

    for (int i = 0; i < frames; ++i)
    {
        Stereo sig { sanitizeSample(left[i]), sanitizeSample(right[i]) };

        const float inPeak = std::max(std::abs(sig.left), std::abs(sig.right));
        if (inPeak > 1e-5f)
            remaining = std::max(remaining, tailFrames);
        else if (remaining > 0)
            --remaining;

        if (patch.cutout.enabled)
            sig = cutoutFilter.process(sig);

        sig = processSaturation(sig, patch.fx);
        sig = processChorus(sig, patch.fx);

        if (patch.fx.delayEnabled && patch.fx.delayMix > 0.0005f)
        {
            delaySmoothLag += 0.002f * (delayLagSamples - delaySmoothLag);
            const float lagL = delaySmoothLag;
            const float lagR = std::max(1.0f, delaySmoothLag * 0.992f + 1.0f);
            const float tapL = delayLines[0].readPow2(lagL);
            const float tapR = delayLines[1].readPow2(lagR);
            delayToneState.left += delayLpAlpha * (tapL - delayToneState.left);
            delayToneState.right += delayLpAlpha * (tapR - delayToneState.right);
            const float fb = std::clamp(patch.fx.delayFeedback, 0.0f, 0.75f);
            delayLines[0].pushPow2(sig.left + fb * (0.72f * delayToneState.left + 0.28f * delayToneState.right));
            delayLines[1].pushPow2(sig.right + fb * (0.72f * delayToneState.right + 0.28f * delayToneState.left));
            const float mix = std::clamp(patch.fx.delayMix, 0.0f, 0.6f);
            sig.left += tapL * mix;
            sig.right += tapR * mix;
        }

        sig = processReverb(sig, patch.fx);

        sig.left *= gain;
        sig.right *= gain;

        if (!patch.fx.limiterEnabled)
        {
            limiterEnv += 0.01f * (1.0f - limiterEnv);
            left[i] = std::clamp(sanitizeSample(sig.left), -1.0f, 1.0f);
            right[i] = std::clamp(sanitizeSample(sig.right), -1.0f, 1.0f);
        }
        else
        {
            const float peak = std::max(std::abs(sig.left), std::abs(sig.right));
            const float targetGain = (peak > limThreshold && peak > 1e-6f) ? (limThreshold / peak) : 1.0f;
            const float coeff = targetGain < limiterEnv ? limAttack : limRelease;
            limiterEnv += coeff * (targetGain - limiterEnv);
            limiterEnv = std::clamp(limiterEnv, 0.0f, 1.0f);
            left[i] = sanitizeSample(softTanh(sig.left * limiterEnv * 1.02f) / 1.02f);
            right[i] = sanitizeSample(softTanh(sig.right * limiterEnv * 1.02f) / 1.02f);
        }
    }

    if (!patch.fx.limiterEnabled)
    {
        lastGainReductionDb = 0.0f;
    }
    else
    {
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
