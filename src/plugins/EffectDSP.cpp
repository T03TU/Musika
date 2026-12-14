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
float dbToGain(float db) noexcept { return juce::Decibels::decibelsToGain(db, -120.0f); }
float gainToDb(float gain) noexcept { return juce::Decibels::gainToDecibels(gain, -120.0f); }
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
    data.assign(static_cast<std::size_t>(size), 0.0f);
    write = 0;
}

float EffectDSP::DelayLine::read(double lag) const noexcept
{
    const auto size = static_cast<int>(data.size());
    const auto whole = static_cast<int>(lag);
    const auto newer = (write + size - whole) % size;
    const auto older = (newer + size - 1) % size;
    return std::lerp(data[static_cast<std::size_t>(newer)], data[static_cast<std::size_t>(older)], static_cast<float>(lag - whole));
}

void EffectDSP::DelayLine::push(float sample) noexcept
{
    data[static_cast<std::size_t>(write)] = sample;
    if (++write == static_cast<int>(data.size()))
        write = 0;
}

void EffectDSP::prepare(double sampleRate, int maxBlockFrames)
{
    rate = sampleRate;
    smoothing = 1.0 - std::exp(-1.0 / (rate * 0.012));
    envelope = gainDb = extraSection = 0.0f;
    firstBlock = true;
    sections = {};
    legacyFilter = {};
    echoDamping = {};
    roomDamping = {};
    reduction.store(0.0f, std::memory_order_relaxed);
    wetMix.reset(rate, 0.012);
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
    std::array<Biquad, 3> target;
    if (eq)
        for (int band = 0; band < 3; ++band)
            target[band] = equalizerBand(p, band, rate);
    else
        target[0] = target[1] = lowpassSection(p, rate);

    const int stages = eq ? 3 : 2;
    const auto extra = !eq && lowpassSections(p) == 2 ? 1.0f : 0.0f;
    const auto drive = eq ? 0.0f : p[lowpass::drive];
    const auto boost = dbToGain(drive);
    const auto driveMix = drive / 24.0f;
    const auto smoothingStep = static_cast<float>(smoothing);
    if (firstBlock)
    {
        for (int stage = 0; stage < stages; ++stage)
            sections[stage].coefficients = target[stage];
        extraSection = extra;
        driveGain = boost;
        driveBlend = driveMix;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);
    for (int sample = 0; sample < frames; ++sample)
    {
        for (int stage = 0; stage < stages; ++stage)
            sections[stage].approach(target[stage], smoothing);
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
}

void EffectDSP::processCompressor(float* left, float* right, int frames, const EffectParameters& p, float mix,
                                  DetectorInput detector) noexcept
{
    const float attack = static_cast<float>(std::exp(-1000.0 / (rate * p[compressor::attack])));
    const float release = static_cast<float>(std::exp(-1000.0 / (rate * p[compressor::release])));
    const auto makeup = dbToGain(p[compressor::makeup]);
    if (firstBlock)
    {
        gainDb = 0.0f;
        makeupGain = makeup;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);
    auto minimumGain = 1.0f;
    for (int i = 0; i < frames; ++i)
    {
        const auto peak = detector.peak(i, left[i], right[i]);
        const auto target = compressorGainDb(gainToDb(peak), p);
        gainDb = std::lerp(target, gainDb, target < gainDb ? attack : release);
        makeupGain = std::lerp(makeupGain, makeup, static_cast<float>(smoothing));
        const auto blend = wetMix.getNextValue();
        const auto compressionGain = dbToGain(gainDb);
        const auto gain = std::lerp(1.0f, compressionGain * makeupGain, blend);
        left[i] *= gain;
        right[i] *= gain;
        minimumGain = std::min(minimumGain, std::lerp(1.0f, compressionGain, blend));
    }
    reduction.store(-gainToDb(minimumGain), std::memory_order_relaxed);
}

void EffectDSP::processDelay(float* left, float* right, int frames, const EffectParameters& p, float mix, double bpm) noexcept
{
    const auto time = delaySeconds(p, bpm) * rate;
    const auto stretch = 1.0 + p[delay::spread] * (maxDelaySpread / 100.0);
    const std::array target { std::max(1.0, time), std::max(1.0, time * stretch) };
    const auto feedback = p[delay::feedback] * 0.01f;
    const auto tone = static_cast<float>(1.0 - std::exp(-twoPi * std::min<double>(p[delay::tone], rate * 0.45) / rate));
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
            echoLengths[ch] = std::lerp(echoLengths[ch], target[ch], smoothing);
            auto& line = delayLines[ch];
            auto& filtered = echoDamping[ch];
            filtered = std::lerp(filtered, line.read(echoLengths[ch]), tone);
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
    const auto scale = 0.6 + 0.012 * p[reverb::room];
    const auto targetPreDelay = rate * 0.001 * p[reverb::preDelay];
    const auto corner = 17000.0 * std::pow(0.055, p[reverb::damping] * 0.01);
    const auto tone = static_cast<float>(1.0 - std::exp(-twoPi * std::min(corner, rate * 0.45) / rate));
    std::array<double, 4> targets;
    std::array<float, 4> feedback;
    for (std::size_t i = 0; i < seconds.size(); ++i)
    {
        targets[i] = std::max(1.0, rate * seconds[i] * scale);
        feedback[i] = static_cast<float>(std::pow(10.0, -3.0 * seconds[i] * scale / p[reverb::decay]));
    }
    if (firstBlock)
    {
        roomLengths = targets;
        preDelay = targetPreDelay;
        wetMix.setCurrentAndTargetValue(mix);
    }
    wetMix.setTargetValue(mix);
    for (int i = 0; i < frames; ++i)
    {
        preDelay = std::lerp(preDelay, targetPreDelay, smoothing);
        const auto input = [this](float dry, int channel)
        {
            auto& line = delayLines[channel];
            const auto delayed = preDelay < 1.0 ? std::lerp(dry, line.read(1.0), static_cast<float>(preDelay))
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
