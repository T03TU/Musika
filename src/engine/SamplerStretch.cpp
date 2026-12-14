// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "SamplerStretch.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::engine
{
namespace
{
juce::AudioBuffer<float> timeStretchWsolaCore(const juce::AudioBuffer<float>& input,
                                              double sampleRate,
                                              double timeRatio,
                                              std::stop_token stop)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || !std::isfinite(timeRatio) || timeRatio <= 0.0)
        return {};
    if (stop.stop_requested())
        return {};

    const double clampedRatio = std::clamp(timeRatio, 0.125, 8.0);
    const int outFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * clampedRatio)));
    if (std::abs(clampedRatio - 1.0) < 1.0e-4 || inFrames < 64)
    {
        juce::AudioBuffer<float> copy(channels, outFrames);
        copy.clear();
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* src = input.getReadPointer(ch);
            float* dst = copy.getWritePointer(ch);
            for (int i = 0; i < outFrames; ++i)
            {
                if ((i & 0xffff) == 0 && stop.stop_requested())
                    return {};
                const double pos = static_cast<double>(i) * static_cast<double>(inFrames - 1)
                    / static_cast<double>(std::max(1, outFrames - 1));
                dst[i] = hermiteReadSample(src, inFrames, pos);
            }
        }
        return copy;
    }

    const int windowSize = std::clamp(static_cast<int>(std::llround(0.040 * std::max(8000.0, sampleRate))), 128, std::max(128, inFrames / 2));
    const int hopOut = std::max(16, windowSize / 2);
    const int searchRadius = std::max(8, windowSize / 4);

    // Flatten mono buffer once upfront so correlation avoids per-sample channel loops and bounds checks.
    std::vector<float> mono(static_cast<std::size_t>(inFrames), 0.0f);
    if (channels == 1)
    {
        std::copy_n(input.getReadPointer(0), inFrames, mono.data());
    }
    else
    {
        const float invCh = 1.0f / static_cast<float>(channels);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* src = input.getReadPointer(ch);
            for (int i = 0; i < inFrames; ++i)
                mono[static_cast<std::size_t>(i)] += src[i] * invCh;
        }
    }

    std::vector<float> hann(static_cast<std::size_t>(windowSize), 0.0f);
    for (int i = 0; i < windowSize; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(windowSize - 1);
        hann[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * (1.0 - std::cos(angle)));
    }

    juce::AudioBuffer<float> output(channels, outFrames);
    output.clear();
    std::vector<float> weightSum(static_cast<std::size_t>(outFrames), 0.0f);

    const auto evalCorr = [&](int naturalStart, int candStart, int matchLen, int stride) noexcept -> double
    {
        const float* a = mono.data() + naturalStart;
        const float* b = mono.data() + candStart;
        double dot = 0.0;
        double normA = 0.0;
        double normB = 0.0;
        for (int k = 0; k < matchLen; k += stride)
        {
            const double av = static_cast<double>(a[k]);
            const double bv = static_cast<double>(b[k]);
            dot += av * bv;
            normA += av * av;
            normB += bv * bv;
        }
        return dot / (std::sqrt(normA * normB) + 1.0e-12);
    };

    int prevInStart = 0;
    int hopCounter = 0;
    for (int outPos = 0; outPos < outFrames; outPos += hopOut)
    {
        if ((++hopCounter & 15) == 0 && stop.stop_requested())
            return {};

        const int targetIn = std::clamp(
            static_cast<int>(std::llround(static_cast<double>(outPos) / clampedRatio)),
            0, std::max(0, inFrames - 1));

        int bestInStart = targetIn;
        if (outPos > 0 && outPos + hopOut < outFrames)
        {
            const int expectedNatural = std::clamp(prevInStart + hopOut, 0, std::max(0, inFrames - 1));
            const int minSearch = std::max(0, targetIn - searchRadius);
            const int maxSearch = std::min(std::max(0, inFrames - windowSize), targetIn + searchRadius);
            const int matchLen = std::min({ windowSize / 2, inFrames - expectedNatural, inFrames - maxSearch, 192 });
            if (matchLen > 8 && expectedNatural >= 0 && maxSearch >= minSearch)
            {
                // Stage 1: Coarse scan (step 16, stride 4)
                int coarseBest = targetIn;
                double bestCorr = -1.0e30;
                for (int cand = minSearch; cand <= maxSearch; cand += 16)
                {
                    const double score = evalCorr(expectedNatural, cand, matchLen, 4);
                    if (score > bestCorr)
                    {
                        bestCorr = score;
                        coarseBest = cand;
                    }
                }
                // Stage 2: Fine refinement around coarseBest (step 2, stride 2)
                const int fineMin = std::max(minSearch, coarseBest - 14);
                const int fineMax = std::min(maxSearch, coarseBest + 14);
                bestInStart = coarseBest;
                bestCorr = -1.0e30;
                for (int cand = fineMin; cand <= fineMax; cand += 2)
                {
                    const double score = evalCorr(expectedNatural, cand, matchLen, 2);
                    if (score > bestCorr)
                    {
                        bestCorr = score;
                        bestInStart = cand;
                    }
                }
            }
        }

        const int overlap = std::min(windowSize, outFrames - outPos);
        const int srcOverlap = (bestInStart < inFrames) ? std::min(overlap, inFrames - bestInStart) : 0;
        for (int i = 0; i < overlap; ++i)
            weightSum[static_cast<std::size_t>(outPos + i)] += hann[static_cast<std::size_t>(i)];

        if (srcOverlap > 0)
        {
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* src = input.getReadPointer(ch) + bestInStart;
                float* dst = output.getWritePointer(ch) + outPos;
                for (int i = 0; i < srcOverlap; ++i)
                    dst[i] += src[i] * hann[static_cast<std::size_t>(i)];
            }
        }
        prevInStart = bestInStart;
    }

    for (int ch = 0; ch < channels; ++ch)
    {
        float* dst = output.getWritePointer(ch);
        for (int i = 0; i < outFrames; ++i)
        {
            const float w = weightSum[static_cast<std::size_t>(i)];
            if (w > 1.0e-5f)
                dst[i] /= w;
        }
    }
    return output;
}

void applyFormantTilt(juce::AudioBuffer<float>& buf, double sampleRate, float formantShift)
{
    if (std::abs(formantShift) <= 1.0e-4f || buf.getNumSamples() <= 0)
        return;
    const float clamped = std::clamp(formantShift, -1.0f, 1.0f);
    const float cutoff = 1200.0f;
    const float coeff = static_cast<float>(std::exp(-2.0 * std::numbers::pi * cutoff / std::max(1000.0, sampleRate)));
    const float lowGain = std::pow(10.0f, -clamped * 6.0f / 20.0f);
    const float highGain = std::pow(10.0f, clamped * 6.0f / 20.0f);
    const int frames = buf.getNumSamples();
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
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
} // namespace

float hermiteReadSample(const float* data, int length, double position) noexcept
{
    if (data == nullptr || length <= 0)
        return 0.0f;
    if (length == 1)
        return data[0];

    const double clamped = std::clamp(position, 0.0, static_cast<double>(length - 1));
    const int i1 = static_cast<int>(clamped);
    const float t = static_cast<float>(clamped - static_cast<double>(i1));
    const int i0 = std::max(0, i1 - 1);
    const int i2 = std::min(length - 1, i1 + 1);
    const int i3 = std::min(length - 1, i1 + 2);

    const float y0 = data[i0];
    const float y1 = data[i1];
    const float y2 = data[i2];
    const float y3 = data[i3];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

juce::AudioBuffer<float> resampleCubicHermite(const juce::AudioBuffer<float>& input,
                                              double sourceRate,
                                              double targetRate,
                                              std::stop_token stop)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || sourceRate <= 0.0 || targetRate <= 0.0 || stop.stop_requested())
        return {};
    if (std::abs(sourceRate - targetRate) <= 1.0e-3)
        return input;

    const double ratio = targetRate / sourceRate;
    const int outFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * ratio)));
    juce::AudioBuffer<float> output(channels, outFrames);
    const double step = sourceRate / targetRate;
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* src = input.getReadPointer(ch);
        float* dst = output.getWritePointer(ch);
        for (int i = 0; i < outFrames; ++i)
        {
            if ((i & 0xffff) == 0 && stop.stop_requested())
                return {};
            dst[i] = hermiteReadSample(src, inFrames, static_cast<double>(i) * step);
        }
    }
    return output;
}

std::vector<int> detectTransientMarkers(const juce::AudioBuffer<float>& input, double sampleRate)
{
    std::vector<int> markers { 0 };
    const int inFrames = input.getNumSamples();
    const int channels = input.getNumChannels();
    if (channels <= 0 || inFrames < 64)
        return markers;

    const int hop = std::max(32, static_cast<int>(std::llround(0.010 * std::max(8000.0, sampleRate))));
    const int minSpacing = std::max(hop * 4, static_cast<int>(std::llround(0.050 * std::max(8000.0, sampleRate))));
    double prevEnergy = 0.0;
    int lastMarker = 0;

    for (int pos = 0; pos + hop <= inFrames; pos += hop)
    {
        double energy = 0.0;
        for (int i = 0; i < hop; ++i)
        {
            float sample = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                sample += input.getReadPointer(ch)[pos + i];
            sample /= static_cast<float>(channels);
            energy += static_cast<double>(sample * sample);
        }
        energy /= static_cast<double>(hop);

        if (pos > 0 && (pos - lastMarker) >= minSpacing && energy > 0.0025 && energy > prevEnergy * 3.0)
        {
            markers.push_back(pos);
            lastMarker = pos;
        }
        prevEnergy = prevEnergy * 0.6 + energy * 0.4;
    }
    return markers;
}

juce::AudioBuffer<float> stretchOfflineWsola(const juce::AudioBuffer<float>& input,
                                             double sampleRate,
                                             double timeRatio,
                                             double pitchRatio,
                                             bool monoOptimized,
                                             float formantShift,
                                             std::stop_token stop)
{
    juce::ignoreUnused(monoOptimized);
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || stop.stop_requested())
        return {};

    const double clampedTime = std::clamp(timeRatio, 0.125, 8.0);
    const double clampedPitch = std::clamp(pitchRatio, 0.25, 4.0);

    // To shift pitch by P while keeping duration at T:
    // 1. Time-stretch by (T * P) so resampling at rate P yields duration T and pitch P.
    const double combinedTime = clampedTime * clampedPitch;
    auto stretched = timeStretchWsolaCore(input, sampleRate, combinedTime, stop);
    if (stretched.getNumSamples() <= 0 || stop.stop_requested())
        return {};

    if (std::abs(clampedPitch - 1.0) <= 1.0e-4)
    {
        applyFormantTilt(stretched, sampleRate, formantShift);
        return stretched;
    }

    const int targetFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * clampedTime)));
    juce::AudioBuffer<float> output(channels, targetFrames);
    const int stretchedFrames = stretched.getNumSamples();
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* src = stretched.getReadPointer(ch);
        float* dst = output.getWritePointer(ch);
        for (int i = 0; i < targetFrames; ++i)
        {
            if ((i & 0xffff) == 0 && stop.stop_requested())
                return {};
            dst[i] = hermiteReadSample(src, stretchedFrames, static_cast<double>(i) * clampedPitch);
        }
    }
    applyFormantTilt(output, sampleRate, formantShift);
    return output;
}

juce::AudioBuffer<float> stretchOfflineSlices(const juce::AudioBuffer<float>& input,
                                              double sampleRate,
                                              const std::vector<int>& markers,
                                              double timeRatio,
                                              double pitchRatio,
                                              bool stretchSlices,
                                              std::stop_token stop)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || stop.stop_requested())
        return {};

    std::vector<int> bounds = markers;
    if (bounds.empty())
        bounds = detectTransientMarkers(input, sampleRate);
    std::sort(bounds.begin(), bounds.end());
    bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());
    bounds.erase(std::remove_if(bounds.begin(), bounds.end(), [inFrames](int p) { return p < 0 || p >= inFrames; }), bounds.end());
    if (bounds.empty() || bounds.front() != 0)
        bounds.insert(bounds.begin(), 0);
    bounds.push_back(inFrames);

    const double clampedTime = std::clamp(timeRatio, 0.125, 8.0);
    const double clampedPitch = std::clamp(pitchRatio, 0.25, 4.0);
    const int outFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * clampedTime)));
    juce::AudioBuffer<float> output(channels, outFrames);
    output.clear();

    const int fadeFrames = std::min(32, std::max(1, static_cast<int>(std::llround(0.002 * std::max(8000.0, sampleRate)))));

    for (std::size_t s = 0; s + 1 < bounds.size(); ++s)
    {
        if (stop.stop_requested())
            return {};
        const int sliceInStart = bounds[s];
        const int sliceInEnd = bounds[s + 1];
        const int sliceInLen = sliceInEnd - sliceInStart;
        if (sliceInLen <= 0)
            continue;

        const int sliceOutStart = std::clamp(static_cast<int>(std::llround(static_cast<double>(sliceInStart) * clampedTime)), 0, outFrames - 1);
        const int sliceOutEnd = std::clamp(static_cast<int>(std::llround(static_cast<double>(sliceInEnd) * clampedTime)), sliceOutStart + 1, outFrames);
        const int sliceOutLen = sliceOutEnd - sliceOutStart;

        juce::AudioBuffer<float> sliceBuf(channels, sliceInLen);
        for (int ch = 0; ch < channels; ++ch)
            sliceBuf.copyFrom(ch, 0, input, ch, sliceInStart, sliceInLen);

        juce::AudioBuffer<float> processed;
        if (stretchSlices)
        {
            const double sliceRatio = static_cast<double>(sliceOutLen) / static_cast<double>(sliceInLen);
            processed = stretchOfflineWsola(sliceBuf, sampleRate, sliceRatio, clampedPitch, false, 0.0f, stop);
            if (processed.getNumSamples() <= 0 && stop.stop_requested())
                return {};
        }
        else
        {
            processed.setSize(channels, sliceOutLen);
            processed.clear();
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* src = sliceBuf.getReadPointer(ch);
                float* dst = processed.getWritePointer(ch);
                const int copyLen = std::min(sliceOutLen, static_cast<int>(std::floor(static_cast<double>(sliceInLen) / clampedPitch)));
                for (int i = 0; i < copyLen; ++i)
                    dst[i] = hermiteReadSample(src, sliceInLen, static_cast<double>(i) * clampedPitch);
            }
        }

        const int writeLen = std::min(sliceOutLen, processed.getNumSamples());
        for (int i = 0; i < writeLen; ++i)
        {
            float env = 1.0f;
            if (s > 0 && i < fadeFrames)
                env *= static_cast<float>(i) / static_cast<float>(fadeFrames);
            if (writeLen - 1 - i < fadeFrames)
                env *= static_cast<float>(writeLen - 1 - i) / static_cast<float>(fadeFrames);
            for (int ch = 0; ch < channels; ++ch)
                output.getWritePointer(ch)[sliceOutStart + i] += processed.getReadPointer(ch)[i] * env;
        }
    }
    return output;
}
} // namespace musika::engine
