// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Effects.h"
#include <algorithm>
#include <bit>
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

void Effects::Line::preparePow2(int minSize)
{
    const auto size = static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::max(4, minSize))));
    if (size != capacity)
    {
        data = std::make_unique_for_overwrite<float[]>(static_cast<std::size_t>(size));
        capacity = size;
    }
    mask = capacity - 1;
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

float Effects::Line::readPow2(float lag) const noexcept
{
    const float maxLag = static_cast<float>(capacity - 2);
    lag = lag < 1.f ? 1.f : (lag > maxLag ? maxLag : lag);
    const auto n = static_cast<int>(lag);
    if (n > valid) return 0.f;
    const auto* d = data.get();
    const float a = d[(cursor - n) & mask];
    const float b = n < valid ? d[(cursor - n - 1) & mask] : 0.f;
    return a + (lag - static_cast<float>(n)) * (b - a);
}

void Effects::Line::pushPow2(float sample) noexcept
{
    data[static_cast<std::size_t>(cursor)] = sample;
    cursor = (cursor + 1) & mask;
    if (valid < capacity) ++valid;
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
    for (auto& line : chorusLines) line.preparePow2(size(.065f));
    for (auto& line : preDelay) line.preparePow2(size(.201f));
    for (auto& delay : echo)
        for (auto& line : delay.lines) line.prepare(size(12.11f));
    for (auto& line : diffusers) line.preparePow2(size(.02f));
    for (auto& line : tank) line.preparePow2(size(.17f));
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
    chorusCos = 1.f;
    chorusSin = 0.f;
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
    chorusTaps = std::max(1, static_cast<int>(patch.chorus[chorus::order]));
    const auto stepAngle = tau * chorusIncrement;
    chorusStepCos = std::cos(stepAngle);
    chorusStepSin = std::sin(stepAngle);
    const auto tapAngle = tau / static_cast<float>(chorusTaps);
    chorusTapCos = std::cos(tapAngle);
    chorusTapSin = std::sin(tapAngle);
    const auto spreadAngle = patch.chorus[chorus::spread] * .5f * tau;
    chorusSpreadCos = std::cos(spreadAngle);
    chorusSpreadSin = std::sin(spreadAngle);
    if (previousRevision == 0)
    {
        chorusCos = std::cos(tau * chorusPhase);
        chorusSin = std::sin(tau * chorusPhase);
    }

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
    const auto taps = chorusTaps;
    const float cross = p[chorus::cross];
    Stereo result;
    float c = chorusCos;
    float s = chorusSin;
    for (int tap = 0; tap < taps; ++tap)
    {
        const float sLeft = s;
        const float sRight = s * chorusSpreadCos + c * chorusSpreadSin;
        const float left = chorusLines[0].readPow2(chorusLag + chorusDepth * sLeft);
        const float right = chorusLines[1].readPow2(chorusLag + chorusDepth * sRight);
        result.left += left + cross * (right - left);
        result.right += right + cross * (left - right);
        const float nc = c * chorusTapCos - s * chorusTapSin;
        const float ns = s * chorusTapCos + c * chorusTapSin;
        c = nc;
        s = ns;
    }
    chorusLines[0].pushPow2(input.left);
    chorusLines[1].pushPow2(input.right);
    const float nextCos = chorusCos * chorusStepCos - chorusSin * chorusStepSin;
    const float nextSin = chorusSin * chorusStepCos + chorusCos * chorusStepSin;
    chorusCos = nextCos;
    chorusSin = nextSin;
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
    auto signal = preLag >= 1 ? Stereo { preDelay[0].readPow2(preLag), preDelay[1].readPow2(preLag) } : input;
    preDelay[0].pushPow2(input.left);
    preDelay[1].pushPow2(input.right);
    approach(roomLow, signal, lowCut);
    signal += roomLow * -1;
    approach(roomHigh, signal, highCut);
    signal = roomHigh;

    const float diffusion = patch.room[room::diffusion];
    const float g = .72f * diffusion;
    const auto diffuse = [&](float value, std::size_t i)
    {
        const auto delayed = diffusers[i].readPow2(rate * (.0031f + .0021f * static_cast<float>(i)));
        const auto filtered = delayed - g * value;
        diffusers[i].pushPow2(value + g * filtered);
        return value + diffusion * (filtered - value);
    };
    const auto inLeft = diffuse(diffuse(signal.left, 0), 2);
    const auto inRight = diffuse(diffuse(signal.right, 1), 3);
    for (std::size_t i = 0; i < tank.size(); ++i)
        dampState[i] += damping * (tank[i].readPow2(roomLag[i]) - dampState[i]);
    const auto halfSum = .5f * (dampState[0] + dampState[1] + dampState[2] + dampState[3]);
    const std::array injection { inLeft, inRight, -inRight, -inLeft };
    for (std::size_t i = 0; i < tank.size(); ++i)
        tank[i].pushPow2(.5f * injection[i] + (dampState[i] - halfSum) * roomGain[i]);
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

void Effects::processBlock(float* outL, float* outR, const float* directL, const float* directR,
                           const float* fxL, const float* fxR, const float* master, int frames, const Patch& patch) noexcept
{
    if (!needsFxBus() && eqRoute == 0)
    {
        for (int i = 0; i < frames; ++i)
        {
            const float m = master[i];
            const float l = directL[i] * m;
            const float r = directR[i] * m;
            if (std::isfinite(l) && std::isfinite(r))
            {
                outL[i] += l;
                outR[i] += r;
            }
        }
        remaining = 0;
        return;
    }

    bool fxInputActive = false;
    if (chorusOn || reverbOn || delayOn[0] || delayOn[1] || delayOn[2])
    {
        for (int i = 0; i < frames; ++i)
        {
            if (std::abs(fxL[i]) > .00001f || std::abs(fxR[i]) > .00001f)
            {
                fxInputActive = true;
                break;
            }
        }
    }

    if (!fxInputActive && remaining == 0)
    {
        const bool directEqOn = (eqRoute == 1 || eqRoute == 2);
        for (int i = 0; i < frames; ++i)
        {
            Stereo d { directL[i], directR[i] };
            if (directEqOn) d = filterEq(d, directEq);
            const float m = master[i];
            const float l = d.left * m;
            const float r = d.right * m;
            if (std::isfinite(l) && std::isfinite(r))
            {
                outL[i] += l;
                outR[i] += r;
            }
        }
        return;
    }

    const bool anyDelay = delayOn[0] || delayOn[1] || delayOn[2];
    const bool directEqOn = (eqRoute == 1 || eqRoute == 2);
    const bool returnEqOn = (eqRoute == 1 || eqRoute == 3);

    for (int i = 0; i < frames; ++i)
    {
        const Stereo send { fxL[i], fxR[i] };
        if (std::max(std::abs(send.left), std::abs(send.right)) > .00001f)
            remaining = tailFrames;
        else if (remaining > 0)
            --remaining;

        Stereo wet {};
        if (chorusOn) wet += chorus(send, patch);
        if (anyDelay) wet += delays(send, patch);
        if (reverbOn)
        {
            Stereo space = send;
            space += wet;
            wet += reverb(space, patch);
        }

        Stereo direct { directL[i], directR[i] };
        if (directEqOn) direct = filterEq(direct, directEq);
        if (returnEqOn) wet = filterEq(wet, returnEq);
        direct += wet;

        const float m = master[i];
        const float l = direct.left * m;
        const float r = direct.right * m;
        if (std::isfinite(l) && std::isfinite(r))
        {
            outL[i] += l;
            outR[i] += r;
        }
    }

    if (chorusOn)
    {
        const float magSq = chorusCos * chorusCos + chorusSin * chorusSin;
        if (magSq > 0.f)
        {
            const float inv = 0.5f * (3.f - magSq);
            chorusCos *= inv;
            chorusSin *= inv;
        }
    }
}
}
