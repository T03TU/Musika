// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Effects.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::hexion
{
namespace
{
constexpr float tau = 2 * std::numbers::pi_v<float>;
float pole(float hz, float rate) noexcept { return 1 - std::exp(-tau * std::min(hz, .45f * rate) / rate); }
void approach(Stereo& state, Stereo next, float alpha) noexcept
{
    state.left += alpha * (next.left - state.left);
    state.right += alpha * (next.right - state.right);
}
}

void Effects::Line::prepare(int size)
{
    if (size != capacity)
    {
        data = std::make_unique_for_overwrite<float[]>(static_cast<std::size_t>(size));
        capacity = size;
    }
    clear();
}

float Effects::Line::read(float lag) const noexcept
{
    lag = std::clamp(lag, 1.f, static_cast<float>(capacity - 2));
    const auto n = static_cast<int>(lag);
    if (n > valid) return 0;
    const auto at = [&](int offset)
    {
        const auto index = cursor - offset;
        return data[static_cast<std::size_t>(index < 0 ? index + capacity : index)];
    };
    return std::lerp(at(n), n < valid ? at(n + 1) : 0.f, lag - static_cast<float>(n));
}

void Effects::Line::push(float sample) noexcept
{
    data[static_cast<std::size_t>(cursor)] = sample;
    if (++cursor == capacity) cursor = 0;
    valid = std::min(valid + 1, capacity);
}

Stereo Effects::Section::process(Stereo input) noexcept
{
    const auto run = [&](float value, std::size_t channel)
    {
        const auto out = coefficients.b0 * value + a[channel];
        a[channel] = coefficients.b1 * value - coefficients.a1 * out + b[channel];
        b[channel] = coefficients.b2 * value - coefficients.a2 * out;
        return static_cast<float>(out);
    };
    return { run(input.left, 0), run(input.right, 1) };
}

void Effects::prepare(double sampleRate)
{
    rate = static_cast<float>(sampleRate);
    const auto size = [&](float seconds) { return 4 + static_cast<int>(std::ceil(rate * seconds)); };
    for (auto& line : chorusLines) line.prepare(size(.065f));
    for (auto& line : preDelay) line.prepare(size(.201f));
    for (auto& delay : echo)
        for (auto& line : delay.lines) line.prepare(size(12.11f));
    for (auto& line : diffusers) line.prepare(size(.02f));
    for (auto& line : tank) line.prepare(size(.17f));
    reset();
}

void Effects::clearReverb() noexcept
{
    for (auto& line : preDelay) line.clear();
    for (auto& line : diffusers) line.clear();
    for (auto& line : tank) line.clear();
    dampState = {};
    roomLow = roomHigh = {};
}

void Effects::reset() noexcept
{
    for (auto& line : chorusLines) line.clear();
    for (auto& delay : echo)
    {
        for (auto& line : delay.lines) line.clear();
        delay.tone = {};
    }
    clearReverb();
    directEq = returnEq = {};
    previousRevision = 0;
    previousBpm = 0;
    chorusPhase = 0;
    remaining = 0;
}

void Effects::configure(const Patch& patch, double bpm) noexcept
{
    if (previousRevision == patch.revision && previousBpm == bpm) return;
    const auto newChorus = patch.chorus[chorus::wet] > 0;
    const auto newReverb = patch.room[room::wet] > 0;
    if (chorusOn && !newChorus)
        for (auto& line : chorusLines) line.clear();
    if (reverbOn && !newReverb) clearReverb();
    chorusOn = newChorus;
    reverbOn = newReverb;
    chorusLag = patch.chorus[chorus::time] * .001f * rate;
    chorusDepth = patch.chorus[chorus::depth] * .001f * rate;
    chorusIncrement = patch.chorus[chorus::speed] / rate;

    float echoTail = 0;
    for (std::size_t i = 0; i < echo.size(); ++i)
    {
        auto& stage = echo[i];
        const auto& values = patch.delay[i];
        if (delayOn[i] && values[delay::wet] == 0)
        {
            for (auto& line : stage.lines) line.clear();
            stage.tone = {};
        }
        delayOn[i] = values[delay::wet] > 0;
        const auto seconds = values[delay::sync] != 0
            ? values[delay::beats] * 60.f / static_cast<float>(std::clamp(bpm, 20., 999.)) : values[delay::time] * .001f;
        stage.time = seconds * rate;
        stage.offset = values[delay::offset] * .001f * rate;
        stage.alpha = pole(values[delay::tone], rate);
        if (delayOn[i])
        {
            const auto repeats = values[delay::feedback] > .01f
                ? std::max(1.f, std::ceil(std::log(.0001f) / std::log(values[delay::feedback]))) : 1.f;
            const auto tail = (seconds + std::abs(values[delay::offset]) * .001f) * repeats;
            echoTail = patch.serialDelay ? echoTail + tail : std::max(echoTail, tail);
        }
    }
    preLag = patch.room[room::pre] * .001f * rate;
    lowCut = pole(patch.room[room::low], rate);
    highCut = pole(patch.room[room::high], rate);
    damping = pole(patch.room[room::damping] * std::exp2(patch.room[room::color]), rate);
    constexpr std::array lengths { .0297f, .0371f, .0411f, .0533f };
    for (std::size_t i = 0; i < tank.size(); ++i)
    {
        const auto seconds = lengths[i] * (.48f + 2.4f * patch.room[room::size]);
        roomLag[i] = rate * seconds;
        roomGain[i] = std::pow(.001f, seconds / patch.room[room::decay]);
    }
    const auto eqMode = static_cast<int>(patch.global[main::eqRoute]);
    if (eqMode != eqRoute)
        directEq = returnEq = {};
    if (previousRevision == 0 || previousEq != patch.eq || eqMode != eqRoute)
        for (int band = 0; band < 3; ++band)
        {
            const auto coefficients = engine::trackEqualizerBand(patch.eq, band, rate);
            directEq[static_cast<std::size_t>(band)].coefficients = coefficients;
            returnEq[static_cast<std::size_t>(band)].coefficients = coefficients;
        }
    eqRoute = eqMode;
    previousEq = patch.eq;
    const auto reverbTail = reverbOn ? patch.room[room::decay] * 1.5f + preLag / rate : 0;
    tailFrames = static_cast<int>(rate * std::max(.02f, echoTail + reverbTail + (chorusOn ? .065f : 0)));
    previousRevision = patch.revision;
    previousBpm = bpm;
}

Stereo Effects::chorus(Stereo input, const Patch& patch) noexcept
{
    if (!chorusOn) return {};
    const auto& p = patch.chorus;
    const auto taps = static_cast<int>(p[chorus::order]);
    Stereo result;
    for (int tap = 0; tap < taps; ++tap)
    {
        const auto offset = static_cast<float>(tap) / static_cast<float>(taps);
        const auto angle = tau * (chorusPhase + offset);
        const auto left = chorusLines[0].read(chorusLag + chorusDepth * std::sin(angle));
        const auto right = chorusLines[1].read(chorusLag + chorusDepth * std::sin(angle + p[chorus::spread] * .5f * tau));
        result += { std::lerp(left, right, p[chorus::cross]), std::lerp(right, left, p[chorus::cross]) };
    }
    chorusLines[0].push(input.left);
    chorusLines[1].push(input.right);
    chorusPhase += chorusIncrement;
    if (chorusPhase >= 1) chorusPhase -= 1;
    return result * (p[chorus::wet] / static_cast<float>(taps));
}

Stereo Effects::delays(Stereo input, const Patch& patch) noexcept
{
    Stereo result;
    Stereo chain = input;
    for (std::size_t i = 0; i < echo.size(); ++i)
    {
        if (!delayOn[i]) continue;
        auto& d = echo[i];
        const auto& p = patch.delay[i];
        const Stereo dry = patch.serialDelay ? chain : input;
        const Stereo tapped { d.lines[0].read(d.time - d.offset * .5f), d.lines[1].read(d.time + d.offset * .5f) };
        approach(d.tone, tapped, d.alpha);
        auto feedback = d.tone;
        if (p[delay::mode] == 1) feedback = feedback * -1;
        if (p[delay::mode] == 2) std::swap(feedback.left, feedback.right);
        d.lines[0].push(dry.left + feedback.left * p[delay::feedback]);
        const auto right = p[delay::mode] == 2 ? dry.right - dry.left : dry.right;
        d.lines[1].push(right + feedback.right * p[delay::feedback]);
        chain = tapped * p[delay::wet];
        if (patch.serialDelay) result = chain; else result += chain;
    }
    return result;
}

Stereo Effects::reverb(Stereo input, const Patch& patch) noexcept
{
    if (!reverbOn) return {};
    auto signal = preLag >= 1 ? Stereo { preDelay[0].read(preLag), preDelay[1].read(preLag) } : input;
    preDelay[0].push(input.left);
    preDelay[1].push(input.right);
    approach(roomLow, signal, lowCut);
    signal += roomLow * -1;
    approach(roomHigh, signal, highCut);
    signal = roomHigh;

    const auto diffuse = [&](float value, std::size_t i)
    {
        const auto g = .72f * patch.room[room::diffusion];
        const auto delayed = diffusers[i].read(rate * (.0031f + .0021f * static_cast<float>(i)));
        const auto filtered = delayed - g * value;
        diffusers[i].push(value + g * filtered);
        return std::lerp(value, filtered, patch.room[room::diffusion]);
    };
    const auto inLeft = diffuse(diffuse(signal.left, 0), 2);
    const auto inRight = diffuse(diffuse(signal.right, 1), 3);
    for (std::size_t i = 0; i < tank.size(); ++i)
        dampState[i] += damping * (tank[i].read(roomLag[i]) - dampState[i]);
    const auto halfSum = .5f * (dampState[0] + dampState[1] + dampState[2] + dampState[3]);
    const std::array injection { inLeft, inRight, -inRight, -inLeft };
    for (std::size_t i = 0; i < tank.size(); ++i)
        tank[i].push(.5f * injection[i] + (dampState[i] - halfSum) * roomGain[i]);
    return Stereo { dampState[0] - dampState[2], dampState[1] - dampState[3] } * (.65f * patch.room[room::wet]);
}

Stereo Effects::filterEq(Stereo signal, std::array<Section, 3>& sections) noexcept
{
    for (auto& section : sections) signal = section.process(signal);
    return signal;
}

Stereo Effects::process(Stereo direct, Stereo send, const Patch& patch) noexcept
{
    if (std::max(std::abs(send.left), std::abs(send.right)) > .00001f)
        remaining = tailFrames;
    else if (remaining > 0)
        --remaining;
    auto wet = chorus(send, patch);
    wet += delays(send, patch);
    auto space = send;
    space += wet;
    wet += reverb(space, patch);
    if (eqRoute == 1 || eqRoute == 2) direct = filterEq(direct, directEq);
    if (eqRoute == 1 || eqRoute == 3) wet = filterEq(wet, returnEq);
    direct += wet;
    return direct;
}
}
