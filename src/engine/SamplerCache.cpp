// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "SamplerCache.h"
#include "SamplerStretch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace musika::engine
{
namespace
{
void promoteToStereo(juce::AudioBuffer<float>& buf)
{
    if (buf.getNumChannels() >= 2)
        return;
    juce::AudioBuffer<float> stereo(2, buf.getNumSamples());
    stereo.copyFrom(0, 0, buf, 0, 0, buf.getNumSamples());
    stereo.copyFrom(1, 0, buf, 0, 0, buf.getNumSamples());
    buf = std::move(stereo);
}

void applyValveDsp(juce::AudioBuffer<float>& buf, double sampleRate, const PrecomputedValve& v)
{
    const int channels = buf.getNumChannels();
    const int frames = buf.getNumSamples();
    if (channels <= 0 || frames <= 0)
        return;

    // 1. Boost + hard Clip
    if (v.boost > 1.0e-5f || v.clip)
    {
        const float gain = 1.0f + v.boost * 3.0f;
        for (int ch = 0; ch < channels; ++ch)
        {
            float* data = buf.getWritePointer(ch);
            for (int i = 0; i < frames; ++i)
            {
                float s = data[i] * gain;
                if (v.clip)
                    s = std::clamp(s, -1.0f, 1.0f);
                data[i] = s;
            }
        }
    }

    // 2. Bipolar Tilt EQ (1-pole low/high shelf balance)
    if (std::abs(v.eqTilt) > 1.0e-4f)
    {
        const float cutoff = 1000.0f;
        const float coeff = static_cast<float>(std::exp(-2.0 * std::numbers::pi * cutoff / std::max(1000.0, sampleRate)));
        const float lowGain = std::pow(10.0f, -v.eqTilt * 6.0f / 20.0f);
        const float highGain = std::pow(10.0f, v.eqTilt * 6.0f / 20.0f);
        for (int ch = 0; ch < channels; ++ch)
        {
            float* data = buf.getWritePointer(ch);
            float lp = 0.0f;
            for (int i = 0; i < frames; ++i)
            {
                lp = coeff * lp + (1.0f - coeff) * data[i];
                const float hp = data[i] - lp;
                data[i] = lp * lowGain + hp * highGain;
            }
        }
    }

    // 3. Ring Modulator
    if (v.rmMix > 1.0e-4f)
    {
        const double freqHz = 20.0 * std::pow(250.0, std::clamp(v.rmFreq, 0.0f, 1.0f));
        const double phaseInc = 2.0 * std::numbers::pi * freqHz / std::max(1000.0, sampleRate);
        const float mix = std::clamp(v.rmMix, 0.0f, 1.0f);
        for (int ch = 0; ch < channels; ++ch)
        {
            float* data = buf.getWritePointer(ch);
            double phase = 0.0;
            for (int i = 0; i < frames; ++i)
            {
                const float mod = static_cast<float>(std::sin(phase));
                data[i] = data[i] * (1.0f - mix) + (data[i] * mod) * mix;
                phase += phaseInc;
            }
        }
    }

    // 4. Resonant Low-Pass SVF (CUT / RES)
    if (v.cut < 0.999f || v.res > 1.0e-4f)
    {
        const double fc = 30.0 * std::pow(650.0, std::clamp(v.cut, 0.0f, 1.0f));
        const double g = std::tan(std::numbers::pi * std::min(fc, sampleRate * 0.45) / std::max(1000.0, sampleRate));
        const double k = 2.0 - 1.9 * std::clamp(v.res, 0.0f, 1.0f);
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        for (int ch = 0; ch < channels; ++ch)
        {
            float* data = buf.getWritePointer(ch);
            double ic1eq = 0.0, ic2eq = 0.0;
            for (int i = 0; i < frames; ++i)
            {
                const double v0 = data[i];
                const double v3 = v0 - ic2eq;
                const double v1 = a1 * ic1eq + a2 * v3;
                const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
                ic1eq = 2.0 * v1 - ic1eq;
                ic2eq = 2.0 * v2 - ic2eq;
                data[i] = static_cast<float>(v2);
            }
        }
    }

    // 5. Schroeder Comb + Allpass Reverb
    if (v.reverbMix > 1.0e-4f)
    {
        const float mix = std::clamp(v.reverbMix, 0.0f, 1.0f);
        const float scale = static_cast<float>(std::max(8000.0, sampleRate) / 44100.0) * (v.reverbHall ? 1.45f : 0.7f);
        const std::array<int, 4> combLens {
            std::max(16, static_cast<int>(1557 * scale)),
            std::max(16, static_cast<int>(1617 * scale)),
            std::max(16, static_cast<int>(1491 * scale)),
            std::max(16, static_cast<int>(1422 * scale))
        };
        const float fb = v.reverbHall ? 0.84f : 0.72f;
        for (int ch = 0; ch < channels; ++ch)
        {
            std::array<std::vector<float>, 4> combs;
            std::array<int, 4> idx {};
            for (int c = 0; c < 4; ++c)
                combs[static_cast<std::size_t>(c)].assign(static_cast<std::size_t>(combLens[static_cast<std::size_t>(c)] + ch * 23), 0.0f);

            float* data = buf.getWritePointer(ch);
            for (int i = 0; i < frames; ++i)
            {
                const float dry = data[i];
                float wet = 0.0f;
                for (int c = 0; c < 4; ++c)
                {
                    auto& line = combs[static_cast<std::size_t>(c)];
                    auto& pos = idx[static_cast<std::size_t>(c)];
                    const float y = line[static_cast<std::size_t>(pos)];
                    line[static_cast<std::size_t>(pos)] = dry + y * fb;
                    pos = (pos + 1) % static_cast<int>(line.size());
                    wet += y;
                }
                wet *= 0.25f;
                data[i] = dry * (1.0f - mix * 0.5f) + wet * mix;
            }
        }
    }

    // 6. Haas Stereo Micro-Delay (±20 ms)
    if (std::abs(v.stereoDelay) > 1.0e-4f && channels >= 2)
    {
        const int shift = std::max(1, static_cast<int>(std::llround(std::abs(v.stereoDelay) * 0.020 * std::max(8000.0, sampleRate))));
        const int delayedCh = v.stereoDelay > 0.0f ? 1 : 0;
        std::vector<float> orig(buf.getReadPointer(delayedCh), buf.getReadPointer(delayedCh) + frames);
        float* dst = buf.getWritePointer(delayedCh);
        for (int i = 0; i < frames; ++i)
            dst[i] = (i >= shift) ? orig[static_cast<std::size_t>(i - shift)] : 0.0f;
    }

    // 7. Pogo (percussive pitch-drop envelope)
    if (std::abs(v.pogo) > 1.0e-4f)
    {
        const double depth = std::clamp(static_cast<double>(v.pogo), -1.0, 1.0);
        const double decaySamples = std::max(16.0, 0.060 * std::max(8000.0, sampleRate));
        for (int ch = 0; ch < channels; ++ch)
        {
            std::vector<float> src(buf.getReadPointer(ch), buf.getReadPointer(ch) + frames);
            float* dst = buf.getWritePointer(ch);
            double readPos = 0.0;
            for (int i = 0; i < frames; ++i)
            {
                float sample = (readPos < frames) ? hermiteReadSample(src.data(), frames, readPos) : 0.0f;
                if (v.clip)
                    sample = std::clamp(sample, -1.0f, 1.0f);
                dst[i] = sample;
                const double env = std::exp(-static_cast<double>(i) / decaySamples);
                const double ratio = std::pow(2.0, depth * 2.0 * env);
                readPos += ratio;
            }
        }
    }
}
} // namespace

std::shared_ptr<const Sample> rebuildPrecomputedCache(const Sample& raw,
                                                      const SamplerSettings& settings,
                                                      double projectBpm,
                                                      double targetSampleRate,
                                                      std::stop_token stop)
{
    if (stop.stop_requested() || settings.keepOnDisk || raw.audio.getNumChannels() <= 0 || raw.audio.getNumSamples() <= 0)
        return nullptr;

    const double effectiveTargetRate = targetSampleRate > 0.0 ? targetSampleRate : raw.sampleRate;
    const bool needsResample = settings.autoResample && raw.sampleRate > 0.0 && effectiveTargetRate > 0.0
        && std::abs(raw.sampleRate - effectiveTargetRate) > 1.0;
    const bool needsPreFx = settings.hasPrecomputedFx();
    const bool needsOfflineStretch = settings.hasOfflineStretch();

    if (!needsResample && !needsPreFx && !needsOfflineStretch)
        return nullptr;

    auto result = std::make_shared<Sample>();
    result->bitDepth = raw.bitDepth;
    result->embeddedLoopStart = raw.embeddedLoopStart;
    result->embeddedLoopEnd = raw.embeddedLoopEnd;

    juce::AudioBuffer<float> buf = needsResample
        ? resampleCubicHermite(raw.audio, raw.sampleRate, effectiveTargetRate, stop)
        : raw.audio;
    if (stop.stop_requested() || buf.getNumSamples() <= 0)
        return nullptr;
    double currentRate = needsResample ? effectiveTargetRate : raw.sampleRate;

    std::vector<int> markers = raw.cueMarkers;
    if (needsResample && raw.sampleRate > 0.0)
    {
        const double rateRatio = effectiveTargetRate / raw.sampleRate;
        for (auto& m : markers)
            m = static_cast<int>(std::llround(static_cast<double>(m) * rateRatio));
    }

    const int rawFrames = buf.getNumSamples();
    if (rawFrames <= 0)
        return nullptr;

    // 1. SMP START / LENGTH slice
    const auto& fx = settings.tools;
    const int startIdx = std::clamp(static_cast<int>(std::llround(fx.smpStart * static_cast<float>(rawFrames))),
                                    0, std::max(0, rawFrames - 1));
    int endIdx = std::clamp(static_cast<int>(std::llround(fx.smpLength * static_cast<float>(rawFrames))),
                            startIdx + 1, rawFrames);
    if (startIdx > 0 || endIdx < rawFrames)
    {
        const int sliceLen = endIdx - startIdx;
        juce::AudioBuffer<float> sliced(buf.getNumChannels(), sliceLen);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            sliced.copyFrom(ch, 0, buf, ch, startIdx, sliceLen);
        buf = std::move(sliced);
        for (auto& m : markers)
            m -= startIdx;
        markers.erase(std::remove_if(markers.begin(), markers.end(),
                                     [sliceLen](int m) { return m < 0 || m >= sliceLen; }),
                      markers.end());
    }

    // 2. TRIM trailing silence
    if (fx.trimThreshold > 1.0e-5f && buf.getNumSamples() > 16)
    {
        const float thresh = fx.trimThreshold * 0.25f;
        int lastLoud = buf.getNumSamples() - 1;
        while (lastLoud > 15)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                peak = std::max(peak, std::abs(buf.getReadPointer(ch)[lastLoud]));
            if (peak >= thresh)
                break;
            --lastLoud;
        }
        const int newLen = lastLoud + 1;
        if (newLen < buf.getNumSamples())
            buf.setSize(buf.getNumChannels(), newLen, true, true, false);
    }

    const int frames = buf.getNumSamples();

    // 3. Remove DC offset
    if (fx.removeDcOffset && frames > 0)
    {
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            double sum = 0.0;
            const float* src = buf.getReadPointer(ch);
            for (int i = 0; i < frames; ++i)
                sum += src[i];
            const float mean = static_cast<float>(sum / static_cast<double>(frames));
            float* dst = buf.getWritePointer(ch);
            for (int i = 0; i < frames; ++i)
                dst[i] -= mean;
        }
    }

    // 4. Reverse polarity
    if (fx.reversePolarity)
        buf.applyGain(-1.0f);

    // 5. Promote mono to stereo if stereo effects are active, then swap stereo
    if (fx.fadeStereo || std::abs(settings.valve.stereoDelay) > 1.0e-4f)
        promoteToStereo(buf);

    if (fx.swapStereo && buf.getNumChannels() >= 2)
    {
        float* l = buf.getWritePointer(0);
        float* r = buf.getWritePointer(1);
        std::swap_ranges(l, l + frames, r);
    }

    // 6. Reverse
    if (fx.reverse && frames > 1)
    {
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            float* data = buf.getWritePointer(ch);
            std::reverse(data, data + frames);
        }
    }

    // 7. Fade stereo (pan ramp L -> R across sample)
    if (fx.fadeStereo && buf.getNumChannels() >= 2 && frames > 1)
    {
        float* l = buf.getWritePointer(0);
        float* r = buf.getWritePointer(1);
        const float denom = static_cast<float>(frames - 1);
        for (int i = 0; i < frames; ++i)
        {
            const float t = static_cast<float>(i) / denom;
            l[i] *= (1.0f - t);
            r[i] *= t;
        }
    }

    if (stop.stop_requested())
        return nullptr;

    // 8. Legacy Valve DSP
    if (!settings.valve.isDefault())
        applyValveDsp(buf, currentRate, settings.valve);

    if (stop.stop_requested())
        return nullptr;

    // 9. Fade In / Fade Out
    if (fx.fadeIn > 1.0e-5f && frames > 1)
    {
        const int fadeLen = std::clamp(static_cast<int>(std::llround(fx.fadeIn * static_cast<float>(frames) * 0.5f)), 1, frames);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            float* data = buf.getWritePointer(ch);
            for (int i = 0; i < fadeLen; ++i)
            {
                const float g = 0.5f * (1.0f - std::cos(std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(fadeLen)));
                data[i] *= g;
            }
        }
    }

    if (fx.fadeOut > 1.0e-5f && frames > 1)
    {
        const int fadeLen = std::clamp(static_cast<int>(std::llround(fx.fadeOut * static_cast<float>(frames) * 0.5f)), 1, frames);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            float* data = buf.getWritePointer(ch);
            for (int i = 0; i < fadeLen; ++i)
            {
                const int idx = frames - 1 - i;
                const float g = 0.5f * (1.0f - std::cos(std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(fadeLen)));
                data[idx] *= g;
            }
        }
    }

    // 10. Crossfade (overlaps tail into head for seamless loops)
    if (fx.crossfade > 1.0e-5f && frames > 8)
    {
        const int xLen = std::clamp(static_cast<int>(std::llround(fx.crossfade * static_cast<float>(frames) * 0.45f)), 1, frames / 2);
        const int keepLen = frames - xLen;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            float* data = buf.getWritePointer(ch);
            for (int i = 0; i < xLen; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(xLen);
                const float headGain = std::sin(t * std::numbers::pi_v<float> * 0.5f);
                const float tailGain = std::cos(t * std::numbers::pi_v<float> * 0.5f);
                data[i] = data[i] * headGain + data[keepLen + i] * tailGain;
            }
        }
        buf.setSize(buf.getNumChannels(), keepLen, true, true, false);
    }

    // 11. Normalize
    if (fx.normalize)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float* data = buf.getReadPointer(ch);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                peak = std::max(peak, std::abs(data[i]));
        }
        if (peak > 1.0e-7f)
            buf.applyGain(1.0f / peak);
    }

    if (stop.stop_requested())
        return nullptr;

    // 12. Offline Time Stretching
    if (needsOfflineStretch && buf.getNumSamples() > 1 && currentRate > 0.0)
    {
        const double pitchRatio = std::exp2(static_cast<double>(settings.stretchPitchCents) / 1200.0);
        double timeRatio = static_cast<double>(settings.stretchMul);
        if (settings.stretchTimeBeats > 0.0 && projectBpm > 0.0)
        {
            const double targetSec = settings.stretchTimeBeats * 60.0 / projectBpm;
            const double curSec = static_cast<double>(buf.getNumSamples()) / currentRate;
            if (curSec > 1.0e-5)
                timeRatio = (targetSec / curSec) * static_cast<double>(settings.stretchMul);
        }

        if (settings.stretchMode == StretchMode::stretch || settings.stretchMode == StretchMode::stretchPro)
        {
            const float formant = settings.stretchMode == StretchMode::stretchPro ? settings.formantShift : 0.0f;
            buf = stretchOfflineWsola(buf, currentRate, timeRatio, pitchRatio, false, formant, stop);
        }
        else if (settings.stretchMode == StretchMode::e3Generic || settings.stretchMode == StretchMode::e3Mono)
        {
            buf = stretchOfflineWsola(buf, currentRate, timeRatio, pitchRatio,
                                      settings.stretchMode == StretchMode::e3Mono, 0.0f, stop);
        }
        else if (settings.stretchMode == StretchMode::sliceStretch || settings.stretchMode == StretchMode::sliceMap)
        {
            buf = stretchOfflineSlices(buf, currentRate, markers, timeRatio, pitchRatio,
                                       settings.stretchMode == StretchMode::sliceStretch, stop);
        }
        if (stop.stop_requested() || buf.getNumSamples() <= 0)
            return nullptr;
    }

    // Sanitize any non-finite samples
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        float* data = buf.getWritePointer(ch);
        for (int i = 0; i < buf.getNumSamples(); ++i)
            if (!std::isfinite(data[i]))
                data[i] = 0.0f;
    }

    result->audio = std::move(buf);
    result->sampleRate = currentRate;
    result->cueMarkers = std::move(markers);
    return result;
}

float computeSamplePeakDb(const Sample& sample) noexcept
{
    float peak = 0.0f;
    for (int ch = 0; ch < sample.audio.getNumChannels(); ++ch)
    {
        const float* data = sample.audio.getReadPointer(ch);
        for (int i = 0; i < sample.audio.getNumSamples(); ++i)
            peak = std::max(peak, std::abs(data[i]));
    }
    if (peak <= 1.58489e-5f) // -96 dB
        return -96.0f;
    return 20.0f * std::log10(peak);
}

int detectStepLength(const Sample& sample, double bpm) noexcept
{
    if (sample.sampleRate <= 0.0 || sample.audio.getNumSamples() <= 0 || bpm <= 0.0)
        return 16;
    const double seconds = static_cast<double>(sample.audio.getNumSamples()) / sample.sampleRate;
    const double steps = seconds * (bpm / 60.0) * 4.0;
    const int rounded = static_cast<int>(std::llround(steps));
    return std::clamp(rounded, 1, 256);
}
} // namespace musika::engine
