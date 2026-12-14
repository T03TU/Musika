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
                                              double timeRatio)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || !std::isfinite(timeRatio) || timeRatio <= 0.0)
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

    std::vector<float> hann(static_cast<std::size_t>(windowSize), 0.0f);
    for (int i = 0; i < windowSize; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(windowSize - 1);
        hann[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * (1.0 - std::cos(angle)));
    }

    juce::AudioBuffer<float> output(channels, outFrames);
    output.clear();
    std::vector<float> weightSum(static_cast<std::size_t>(outFrames), 0.0f);

    const auto readMono = [&](int frame) -> float
    {
        if (frame < 0 || frame >= inFrames)
            return 0.0f;
        float sum = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            sum += input.getReadPointer(ch)[frame];
        return sum / static_cast<float>(channels);
    };

    int prevInStart = 0;
    for (int outPos = 0; outPos < outFrames; outPos += hopOut)
    {
        const int targetIn = std::clamp(
            static_cast<int>(std::llround(static_cast<double>(outPos) / clampedRatio)),
            0, std::max(0, inFrames - 1));

        int bestInStart = targetIn;
        if (outPos > 0 && outPos + hopOut < outFrames)
        {
            const int expectedNatural = prevInStart + hopOut;
            const int minSearch = std::max(0, targetIn - searchRadius);
            const int maxSearch = std::min(std::max(0, inFrames - windowSize), targetIn + searchRadius);
            double bestCorr = -1.0e30;
            const int matchLen = std::min({ windowSize / 2, inFrames - expectedNatural, 256 });
            if (matchLen > 8 && expectedNatural >= 0 && maxSearch >= minSearch)
            {
                for (int cand = minSearch; cand <= maxSearch; cand += 2)
                {
                    double dot = 0.0;
                    double normA = 0.0;
                    double normB = 0.0;
                    for (int k = 0; k < matchLen; ++k)
                    {
                        const double a = readMono(expectedNatural + k);
                        const double b = readMono(cand + k);
                        dot += a * b;
                        normA += a * a;
                        normB += b * b;
                    }
                    const double denom = std::sqrt(normA * normB) + 1.0e-12;
                    const double score = dot / denom;
                    if (score > bestCorr)
                    {
                        bestCorr = score;
                        bestInStart = cand;
                    }
                }
            }
        }

        for (int i = 0; i < windowSize; ++i)
        {
            const int dstIdx = outPos + i;
            if (dstIdx >= outFrames)
                break;
            const int srcIdx = bestInStart + i;
            const float w = hann[static_cast<std::size_t>(i)];
            weightSum[static_cast<std::size_t>(dstIdx)] += w;
            if (srcIdx >= 0 && srcIdx < inFrames)
            {
                for (int ch = 0; ch < channels; ++ch)
                    output.getWritePointer(ch)[dstIdx] += input.getReadPointer(ch)[srcIdx] * w;
            }
        }
        prevInStart = bestInStart;
    }

    for (int i = 0; i < outFrames; ++i)
    {
        const float w = weightSum[static_cast<std::size_t>(i)];
        if (w > 1.0e-5f)
        {
            const float inv = 1.0f / w;
            for (int ch = 0; ch < channels; ++ch)
                output.getWritePointer(ch)[i] *= inv;
        }
    }
    return output;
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
                                              double targetRate)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0 || sourceRate <= 0.0 || targetRate <= 0.0)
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
            dst[i] = hermiteReadSample(src, inFrames, static_cast<double>(i) * step);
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
                                             bool monoOptimized)
{
    juce::ignoreUnused(monoOptimized);
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0)
        return {};

    const double clampedTime = std::clamp(timeRatio, 0.125, 8.0);
    const double clampedPitch = std::clamp(pitchRatio, 0.25, 4.0);

    // To shift pitch by P while keeping duration at T:
    // 1. Time-stretch by (T * P) so resampling at rate P yields duration T and pitch P.
    const double combinedTime = clampedTime * clampedPitch;
    auto stretched = timeStretchWsolaCore(input, sampleRate, combinedTime);
    if (std::abs(clampedPitch - 1.0) <= 1.0e-4)
        return stretched;

    const int targetFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(inFrames) * clampedTime)));
    juce::AudioBuffer<float> output(channels, targetFrames);
    const int stretchedFrames = stretched.getNumSamples();
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* src = stretched.getReadPointer(ch);
        float* dst = output.getWritePointer(ch);
        for (int i = 0; i < targetFrames; ++i)
            dst[i] = hermiteReadSample(src, stretchedFrames, static_cast<double>(i) * clampedPitch);
    }
    return output;
}

juce::AudioBuffer<float> stretchOfflineSlices(const juce::AudioBuffer<float>& input,
                                              double sampleRate,
                                              const std::vector<int>& markers,
                                              double timeRatio,
                                              double pitchRatio,
                                              bool stretchSlices)
{
    const int channels = input.getNumChannels();
    const int inFrames = input.getNumSamples();
    if (channels <= 0 || inFrames <= 0)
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
            processed = stretchOfflineWsola(sliceBuf, sampleRate, sliceRatio, clampedPitch, false);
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
