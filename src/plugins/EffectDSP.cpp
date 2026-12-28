// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "EffectDSP.h"
#include <cmath>
#include <numbers>

namespace musika::plugins
{
using namespace engine;

namespace
{
constexpr double twoPi = 2.0 * std::numbers::pi;
constexpr float ln10Over20 = 0.11512925464970229f;
float dbToGain(float db) noexcept { return juce::Decibels::decibelsToGain(db, -120.0f); }
float gainToDb(float gain) noexcept { return juce::Decibels::gainToDecibels(gain, -120.0f); }
float fastDbToGain(float db) noexcept { return db <= -120.0f ? 0.0f : std::exp(db * ln10Over20); }
}

void EffectDSP::Section::approach(const Biquad& target, double step) noexcept
{
    coefficients.b0 = std::lerp(coefficients.b0, target.b0, step);
    coefficients.b1 = std::lerp(coefficients.b1, target.b1, step);
    coefficients.b2 = std::lerp(coefficients.b2, target.b2, step);
    coefficients.a1 = std::lerp(coefficients.a1, target.a1, step);
    coefficients.a2 = std::lerp(coefficients.a2, target.a2, step);
}

float EffectDSP::Section::process(float input, int channel) noexcept
{
    const auto c = static_cast<std::size_t>(channel);
    const auto out = coefficients.b0 * input + z1[c];
    z1[c] = coefficients.b1 * input - coefficients.a1 * out + z2[c];
    z2[c] = coefficients.b2 * input - coefficients.a2 * out;
    return static_cast<float>(out);
}

void EffectDSP::DelayLine::prepare(int size)
{
    std::size_t cap = 4;
    const auto needed = static_cast<std::size_t>(std::max(4, size));
    while (cap < needed)
        cap <<= 1;
    data.assign(cap, 0.0f);
    mask = static_cast<int>(cap - 1);
    clear();
}

float EffectDSP::DelayLine::read(double lag) const noexcept
{
    const auto whole = static_cast<int>(lag);
    return readAt(whole, static_cast<float>(lag - whole));
}

float EffectDSP::DelayLine::readAt(int whole, float frac) const noexcept
{
    if (whole <= 0 || whole > valid)
        return 0.0f;
    const auto newerIdx = (write - whole) & mask;
    const float newer = data[static_cast<std::size_t>(newerIdx)];
    const float older = whole < valid ? data[static_cast<std::size_t>((newerIdx - 1) & mask)] : 0.0f;
    return std::lerp(newer, older, frac);
}

void EffectDSP::DelayLine::push(float sample) noexcept
{
    data[static_cast<std::size_t>(write)] = sample;
    write = (write + 1) & mask;
    valid = std::min(valid + 1, static_cast<int>(data.size()));
}

void EffectDSP::reset() noexcept
{
    firstBlock = true;
    sections = {};
    for (auto& line : delayLines)
        line.clear();
    for (auto& line : roomLines)
        line.clear();
    roomLengths = {};
    echoLengths = {};
    roomDamping = {};
    echoDamping = {};
    preDelay = 0.0;
    envelope = gainDb = extraSection = 0.0f;
    driveGain = 1.0f;
    driveBlend = 0.0f;
    makeupGain = 1.0f;
    wetMix.setCurrentAndTargetValue(0.0f);
    reduction.store(0.0f, std::memory_order_relaxed);
    if (kind == ProcessorKind::reverb)
        legacyReverb.reset();
    legacyFilter = {};
    compCacheValid = false;
    reverbCacheValid = false;
    delayCacheValid = false;
    filterCacheValid = false;
    filterConverged = false;
}

void EffectDSP::prepare(double sampleRate, int maxBlockFrames)
{
    rate = sampleRate;
    smoothing = 1.0 - std::exp(-1.0 / (rate * 0.012));
    wetMix.reset(rate, 0.012);
    reset();
    if (kind == ProcessorKind::delay || kind == ProcessorKind::reverb)
    {
        const auto longest = kind == ProcessorKind::delay ? maxSyncDelaySeconds * (1.0 + maxDelaySpread) : 0.12;
        for (auto& line : delayLines)
            line.prepare(static_cast<int>(std::ceil(rate * longest)) + 2);
    }
    if (kind == ProcessorKind::reverb)
    {
        legacyWet.setSize(2, maxBlockFrames);
        for (auto& line : roomLines)
            line.prepare(static_cast<int>(std::ceil(rate * 0.11)) + 2);
        legacyReverb.setSampleRate(rate);
        legacyReverb.reset();
    }
}

void EffectDSP::process(float* left, float* right, int frames, double bpm, const ProcessorSlot& slot, DetectorInput detector) noexcept
{
    const juce::ScopedNoDenormals guard;
    if (!slot.parameters)
    {
        firstBlock = true;
        processLegacy(left, right, frames, slot, detector);
        return;
    }

    const auto& p = *slot.parameters;
    switch (kind)
    {
        case ProcessorKind::equalizer:
        case ProcessorKind::filter: processFilter(left, right, frames, p, slot.mix); break;
        case ProcessorKind::compressor: processCompressor(left, right, frames, p, slot.mix, detector); break;
        case ProcessorKind::delay: processDelay(left, right, frames, p, slot.mix, bpm); break;
        case ProcessorKind::reverb: processReverb(left, right, frames, p, slot.mix); break;
        default: break;
    }
    firstBlock = false;
}

void EffectDSP::processFilter(float* left, float* right, int frames, const EffectParameters& p, float mix) noexcept
{
    const bool eq = kind == ProcessorKind::equalizer;
    const int stages = eq ? 3 : 2;
    if (!filterCacheValid || p != cachedFilterParams)
    {
        cachedFilterParams = p;
        if (eq)
            for (int band = 0; band < 3; ++band)
                cachedFilterTargets[static_cast<std::size_t>(band)] = equalizerBand(p, band, rate);
        else
            cachedFilterTargets[0] = cachedFilterTargets[1] = lowpassSection(p, rate);

        cachedFilterExtra = !eq && lowpassSections(p) == 2 ? 1.0f : 0.0f;
        const auto drive = eq ? 0.0f : p[lowpass::drive];
        cachedFilterBoost = dbToGain(drive);
        cachedFilterDriveMix = drive / 24.0f;
        filterCacheValid = true;
        filterConverged = false;
    }

    const auto& target = cachedFilterTargets;
    const auto extra = cachedFilterExtra;
    const auto boost = cachedFilterBoost;
    const auto driveMix = cachedFilterDriveMix;
    const auto smoothingStep = static_cast<float>(smoothing);
    if (firstBlock)
    {
        for (int stage = 0; stage < stages; ++stage)
            sections[static_cast<std::size_t>(stage)].coefficients = target[static_cast<std::size_t>(stage)];
        extraSection = extra;
        driveGain = boost;
        driveBlend = driveMix;
        wetMix.setCurrentAndTargetValue(mix);
        filterConverged = true;
    }
    wetMix.setTargetValue(mix);

    if (filterConverged && !wetMix.isSmoothing())
    {
        const auto blend = wetMix.getCurrentValue();
        if (blend <= 1.0e-6f)
            return;
        const bool hasDrive = driveBlend > 0.0001f;
        for (int sample = 0; sample < frames; ++sample)
        {
            const auto apply = [&](float input, int channel)
            {
                auto processed = sections[0].process(input, channel);
                const auto second = sections[1].process(processed, channel);
                if (eq)
                    processed = sections[2].process(second, channel);
                else
                    processed = std::lerp(processed, second, extraSection);
                if (hasDrive)
                    processed = std::lerp(processed, std::tanh(processed * driveGain), driveBlend);
                return std::lerp(input, processed, blend);
            };
            left[sample] = apply(left[sample], 0);
            right[sample] = apply(right[sample], 1);
        }
        return;
    }

    for (int sample = 0; sample < frames; ++sample)
    {
        for (int stage = 0; stage < stages; ++stage)
            sections[static_cast<std::size_t>(stage)].approach(target[static_cast<std::size_t>(stage)], smoothing);
        extraSection = std::lerp(extraSection, extra, smoothingStep);
        driveGain = std::lerp(driveGain, boost, smoothingStep);
        driveBlend = std::lerp(driveBlend, driveMix, smoothingStep);
        const auto blend = wetMix.getNextValue();
        const auto apply = [&](float input, int channel)
        {
            auto processed = sections[0].process(input, channel);
            const auto second = sections[1].process(processed, channel);
            if (eq)
                processed = sections[2].process(second, channel);
            else
                processed = std::lerp(processed, second, extraSection);
            if (driveBlend > 0.0001f)
                processed = std::lerp(processed, std::tanh(processed * driveGain), driveBlend);
            return std::lerp(input, processed, blend);
        };
        left[sample] = apply(left[sample], 0);
        right[sample] = apply(right[sample], 1);
    }

    bool converged = std::abs(extraSection - extra) < 1.0e-6f
        && std::abs(driveGain - boost) < 1.0e-6f
        && std::abs(driveBlend - driveMix) < 1.0e-6f;
    for (int stage = 0; converged && stage < stages; ++stage)
    {
        const auto& c = sections[static_cast<std::size_t>(stage)].coefficients;
        const auto& t = target[static_cast<std::size_t>(stage)];
        if (std::abs(c.b0 - t.b0) > 1.0e-7 || std::abs(c.b1 - t.b1) > 1.0e-7 || std::abs(c.b2 - t.b2) > 1.0e-7
            || std::abs(c.a1 - t.a1) > 1.0e-7 || std::abs(c.a2 - t.a2) > 1.0e-7)
            converged = false;
    }
    if (converged)
    {
        for (int stage = 0; stage < stages; ++stage)
            sections[static_cast<std::size_t>(stage)].coefficients = target[static_cast<std::size_t>(stage)];
        extraSection = extra;
        driveGain = boost;
        driveBlend = driveMix;
        filterConverged = true;
    }
}

void EffectDSP::processCompressor(float* left, float* right, int frames, const EffectParameters& p, float mix,
                                  DetectorInput detector) noexcept
{
    if (!compCacheValid || p != cachedCompParams)
    {
        cachedCompParams = p;
        cachedCompAttack = static_cast<float>(std::exp(-1000.0 / (rate * p[compressor::attack])));
        cachedCompRelease = static_cast<float>(std::exp(-1000.0 / (rate * p[compressor::release])));
        cachedCompMakeup = dbToGain(p[compressor::makeup]);
        const float kneeStartDb = p[compressor::threshold] - 0.5f * p[compressor::knee];
        cachedCompKneeStartLin = dbToGain(kneeStartDb);
        compCacheValid = true;
    }

    const float attack = cachedCompAttack;
    const float release = cachedCompRelease;
    const float makeup = cachedCompMakeup;
    const float kneeStartLin = cachedCompKneeStartLin;
    if (firstBlock)
    {
        gainDb = 0.0f;
        makeupGain = makeup;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);
    const bool steadyMakeup = std::abs(makeupGain - makeup) < 1.0e-6f;
    if (steadyMakeup)
        makeupGain = makeup;
    const bool steadyWet = !wetMix.isSmoothing();
    const float steadyBlend = steadyWet ? wetMix.getCurrentValue() : 0.0f;
    const float smoothingStep = static_cast<float>(smoothing);

    auto minimumGain = 1.0f;
    for (int i = 0; i < frames; ++i)
    {
        const auto peak = detector.peak(i, left[i], right[i]);
        const auto target = (peak <= kneeStartLin) ? 0.0f : compressorGainDb(gainToDb(peak), p);
        if (target < gainDb)
            gainDb = std::lerp(target, gainDb, attack);
        else if (gainDb < -1.0e-5f || target < 0.0f)
            gainDb = std::lerp(target, gainDb, release);
        else
            gainDb = 0.0f;

        if (!steadyMakeup)
            makeupGain = std::lerp(makeupGain, makeup, smoothingStep);
        const auto blend = steadyWet ? steadyBlend : wetMix.getNextValue();
        const auto compressionGain = (gainDb >= -1.0e-5f) ? 1.0f : fastDbToGain(gainDb);
        const auto gain = std::lerp(1.0f, compressionGain * makeupGain, blend);
        left[i] *= gain;
        right[i] *= gain;
        minimumGain = std::min(minimumGain, std::lerp(1.0f, compressionGain, blend));
    }
    reduction.store(minimumGain >= 0.99999f ? 0.0f : -gainToDb(minimumGain), std::memory_order_relaxed);
}

void EffectDSP::processDelay(float* left, float* right, int frames, const EffectParameters& p, float mix, double bpm) noexcept
{
    if (!delayCacheValid || p != cachedDelayParams || bpm != cachedDelayBpm)
    {
        cachedDelayParams = p;
        cachedDelayBpm = bpm;
        const auto time = delaySeconds(p, bpm) * rate;
        const auto stretch = 1.0 + p[delay::spread] * (maxDelaySpread / 100.0);
        cachedDelayTargets = { std::max(1.0, time), std::max(1.0, time * stretch) };
        cachedDelayTone = static_cast<float>(1.0 - std::exp(-twoPi * std::min<double>(p[delay::tone], rate * 0.45) / rate));
        delayCacheValid = true;
    }

    const auto& target = cachedDelayTargets;
    const auto feedback = p[delay::feedback] * 0.01f;
    const auto tone = cachedDelayTone;
    if (firstBlock)
    {
        echoLengths = target;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);
    for (int i = 0; i < frames; ++i)
    {
        const auto blend = wetMix.getNextValue();
        const auto apply = [&](float input, int ch)
        {
            echoLengths[static_cast<std::size_t>(ch)] = std::lerp(echoLengths[static_cast<std::size_t>(ch)], target[static_cast<std::size_t>(ch)], smoothing);
            auto& line = delayLines[static_cast<std::size_t>(ch)];
            auto& filtered = echoDamping[static_cast<std::size_t>(ch)];
            filtered = std::lerp(filtered, line.read(echoLengths[static_cast<std::size_t>(ch)]), tone);
            line.push(input + filtered * feedback);
            return std::lerp(input, filtered, blend);
        };
        left[i] = apply(left[i], 0);
        right[i] = apply(right[i], 1);
    }
}

void EffectDSP::processReverb(float* left, float* right, int frames, const EffectParameters& p, float mix) noexcept
{
    constexpr std::array seconds { 0.0297, 0.0371, 0.0411, 0.0531 };
    if (!reverbCacheValid || p != cachedReverbParams)
    {
        cachedReverbParams = p;
        const auto scale = 0.6 + 0.012 * p[reverb::room];
        cachedReverbPreDelay = rate * 0.001 * p[reverb::preDelay];
        const auto corner = 17000.0 * std::pow(0.055, p[reverb::damping] * 0.01);
        cachedReverbTone = static_cast<float>(1.0 - std::exp(-twoPi * std::min(corner, rate * 0.45) / rate));
        for (std::size_t i = 0; i < seconds.size(); ++i)
        {
            cachedReverbTargets[i] = std::max(1.0, rate * seconds[i] * scale);
            cachedReverbFeedback[i] = static_cast<float>(std::pow(10.0, -3.0 * seconds[i] * scale / p[reverb::decay]));
        }
        reverbCacheValid = true;
    }

    const auto targetPreDelay = cachedReverbPreDelay;
    const auto tone = cachedReverbTone;
    const auto& targets = cachedReverbTargets;
    const auto& feedback = cachedReverbFeedback;
    if (firstBlock)
    {
        roomLengths = targets;
        preDelay = targetPreDelay;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);

    if (!wetMix.isSmoothing() && wetMix.getCurrentValue() <= 1.0e-6f && mix <= 1.0e-6f)
        return;

    const bool steadyDelays = std::abs(preDelay - targetPreDelay) < 1.0e-6
        && std::abs(roomLengths[0] - targets[0]) < 1.0e-6
        && std::abs(roomLengths[1] - targets[1]) < 1.0e-6
        && std::abs(roomLengths[2] - targets[2]) < 1.0e-6
        && std::abs(roomLengths[3] - targets[3]) < 1.0e-6;

    if (steadyDelays && !wetMix.isSmoothing())
    {
        preDelay = targetPreDelay;
        roomLengths = targets;
        const bool subSamplePre = preDelay < 1.0;
        const int preWhole = subSamplePre ? 1 : static_cast<int>(preDelay);
        const float preFrac = subSamplePre ? static_cast<float>(preDelay) : static_cast<float>(preDelay - preWhole);
        const std::array<int, 4> rWhole {
            static_cast<int>(targets[0]), static_cast<int>(targets[1]),
            static_cast<int>(targets[2]), static_cast<int>(targets[3])
        };
        const std::array<float, 4> rFrac {
            static_cast<float>(targets[0] - rWhole[0]), static_cast<float>(targets[1] - rWhole[1]),
            static_cast<float>(targets[2] - rWhole[2]), static_cast<float>(targets[3] - rWhole[3])
        };
        const float blend = wetMix.getCurrentValue();
        const float fb0 = 0.5f * feedback[0];
        const float fb1 = 0.5f * feedback[1];
        const float fb2 = 0.5f * feedback[2];
        const float fb3 = 0.5f * feedback[3];

        for (int i = 0; i < frames; ++i)
        {
            const float dryL = left[i];
            const float dryR = right[i];
            const float delL = subSamplePre ? std::lerp(dryL, delayLines[0].readAt(1, 0.0f), preFrac)
                                            : delayLines[0].readAt(preWhole, preFrac);
            const float delR = subSamplePre ? std::lerp(dryR, delayLines[1].readAt(1, 0.0f), preFrac)
                                            : delayLines[1].readAt(preWhole, preFrac);
            delayLines[0].push(dryL);
            delayLines[1].push(dryR);
            const float l = delL * 0.28f;
            const float r = delR * 0.28f;

            roomDamping[0] = std::lerp(roomDamping[0], roomLines[0].readAt(rWhole[0], rFrac[0]), tone);
            roomDamping[1] = std::lerp(roomDamping[1], roomLines[1].readAt(rWhole[1], rFrac[1]), tone);
            roomDamping[2] = std::lerp(roomDamping[2], roomLines[2].readAt(rWhole[2], rFrac[2]), tone);
            roomDamping[3] = std::lerp(roomDamping[3], roomLines[3].readAt(rWhole[3], rFrac[3]), tone);

            const float a = roomDamping[0];
            const float b = roomDamping[1];
            const float c = roomDamping[2];
            const float d = roomDamping[3];
            roomLines[0].push(l + (a + b + c + d) * fb0);
            roomLines[1].push(r + (a - b + c - d) * fb1);
            roomLines[2].push(r + (a + b - c - d) * fb2);
            roomLines[3].push(l + (a - b - c + d) * fb3);
            left[i] = std::lerp(dryL, 0.5f * (a + b - c + d), blend);
            right[i] = std::lerp(dryR, 0.5f * (a - b + c + d), blend);
        }
        return;
    }

    for (int i = 0; i < frames; ++i)
    {
        preDelay = std::lerp(preDelay, targetPreDelay, smoothing);
        const auto input = [this](float dry, int channel)
        {
            auto& line = delayLines[static_cast<std::size_t>(channel)];
            const auto delayed = preDelay < 1.0 ? std::lerp(dry, line.readAt(1, 0.0f), static_cast<float>(preDelay))
                                               : line.read(preDelay);
            line.push(dry);
            return delayed * 0.28f;
        };
        const auto l = input(left[i], 0);
        const auto r = input(right[i], 1);
        std::array<float, 4> tap;
        for (std::size_t channel = 0; channel < tap.size(); ++channel)
        {
            roomLengths[channel] = std::lerp(roomLengths[channel], targets[channel], smoothing);
            roomDamping[channel] = std::lerp(roomDamping[channel], roomLines[channel].read(roomLengths[channel]), tone);
            tap[channel] = roomDamping[channel];
        }
        // The orthogonal feedback matrix diffuses energy without adding loop gain.
        const auto [a, b, c, d] = tap;
        roomLines[0].push(l + 0.5f * (a + b + c + d) * feedback[0]);
        roomLines[1].push(r + 0.5f * (a - b + c - d) * feedback[1]);
        roomLines[2].push(r + 0.5f * (a + b - c - d) * feedback[2]);
        roomLines[3].push(l + 0.5f * (a - b - c + d) * feedback[3]);
        const auto blend = wetMix.getNextValue();
        left[i] = std::lerp(left[i], 0.5f * (a + b - c + d), blend);
        right[i] = std::lerp(right[i], 0.5f * (a - b + c + d), blend);
    }
}

void EffectDSP::processLegacy(float* left, float* right, int frames, const ProcessorSlot& slot, DetectorInput detector) noexcept
{
    const auto amount = slot.amount;
    const auto mix = slot.mix;
    if (kind == ProcessorKind::reverb)
    {
        legacyWet.copyFrom(0, 0, left, frames);
        legacyWet.copyFrom(1, 0, right, frames);
        juce::Reverb::Parameters p;
        p.roomSize = amount;
        p.dryLevel = 0.0f;
        p.wetLevel = 0.5f;
        legacyReverb.setParameters(p);
        legacyReverb.processStereo(legacyWet.getWritePointer(0), legacyWet.getWritePointer(1), frames);
        for (int i = 0; i < frames; ++i)
        {
            left[i] += (legacyWet.getSample(0, i) - left[i]) * mix;
            right[i] += (legacyWet.getSample(1, i) - right[i]) * mix;
        }
    }
    else if (kind == ProcessorKind::filter)
    {
        const auto alpha = static_cast<float>(1.0 - std::exp(-6.2831853 * std::min(rate * 0.45, 80.0 * std::pow(180.0, amount)) / rate));
        for (int i = 0; i < frames; ++i)
        {
            legacyFilter[0] += (left[i] - legacyFilter[0]) * alpha;
            legacyFilter[1] += (right[i] - legacyFilter[1]) * alpha;
            left[i] += (legacyFilter[0] - left[i]) * mix;
            right[i] += (legacyFilter[1] - right[i]) * mix;
        }
    }
    else if (kind == ProcessorKind::compressor)
    {
        const auto attack = static_cast<float>(std::exp(-1.0 / (rate * 0.005)));
        const auto release = static_cast<float>(std::exp(-1.0 / (rate * 0.080)));
        float maximum = 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            const auto peak = detector.peak(i, left[i], right[i]);
            envelope = peak + (peak > envelope ? attack : release) * (envelope - peak);
            const auto gain = 1.0f + (legacyCompressorGain(envelope, amount) - 1.0f) * mix;
            left[i] *= gain;
            right[i] *= gain;
            maximum = std::max(maximum, -gainToDb(gain));
        }
        reduction.store(maximum, std::memory_order_relaxed);
    }
    else if (kind == ProcessorKind::delay)
    {
        const auto lag = std::max(1, static_cast<int>(rate * (0.025 + amount * 0.725)));
        for (int i = 0; i < frames; ++i)
        {
            const auto echoL = delayLines[0].read(lag);
            const auto echoR = delayLines[1].read(lag);
            delayLines[0].push(left[i] + echoL * 0.35f);
            delayLines[1].push(right[i] + echoR * 0.35f);
            left[i] += (echoL - left[i]) * mix;
            right[i] += (echoR - right[i]) * mix;
        }
    }
}
}
