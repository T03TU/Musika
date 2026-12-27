// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "SampleBank.h"
#include "KitImporter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <numbers>

namespace musika::kinetik
{
namespace
{
constexpr float kTau = 2.0f * std::numbers::pi_v<float>;
constexpr double kMinSampleRate = 8000.0;
constexpr double kMaxSampleRate = 384000.0;
constexpr int kMaxDecodedChannels = 2;
constexpr std::size_t kMaxDecodedBytes = 32ULL * 1024ULL * 1024ULL; // 32 MiB decoded float ceiling

double clampSampleRate(double sr) noexcept
{
    if (!std::isfinite(sr) || sr < kMinSampleRate)
        return 44100.0;
    return std::min(sr, kMaxSampleRate);
}

inline float nextNoise(std::uint32_t& rng) noexcept
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<float>(rng >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

inline float softTanh(float x) noexcept
{
    return std::tanh(x);
}

void applyEdgeFadesAndNormalize(juce::AudioBuffer<float>& buf, double sr, float targetPeak) noexcept
{
    const int n = buf.getNumSamples();
    const int ch = buf.getNumChannels();
    if (n <= 0 || ch <= 0)
        return;

    const int fadeIn = std::min(n / 8, std::max(4, static_cast<int>(sr * 0.0004)));
    const int fadeOut = std::min(n / 4, std::max(16, static_cast<int>(sr * 0.004)));

    float peak = 0.0f;
    for (int c = 0; c < ch; ++c)
    {
        auto* data = buf.getWritePointer(c);
        for (int i = 0; i < fadeIn; ++i)
            data[i] *= static_cast<float>(i) / static_cast<float>(fadeIn);
        for (int i = 0; i < fadeOut; ++i)
            data[n - 1 - i] *= static_cast<float>(i) / static_cast<float>(fadeOut);
        for (int i = 0; i < n; ++i)
        {
            if (!std::isfinite(data[i]))
                data[i] = 0.0f;
            peak = std::max(peak, std::abs(data[i]));
        }
    }

    if (peak > 1e-6f)
    {
        const float gain = targetPeak / peak;
        for (int c = 0; c < ch; ++c)
            buf.applyGain(c, 0, n, gain);
    }
}

struct OnePole
{
    float y { 0.0f };
    float alpha { 0.2f };

    void setLowPass(float hz, float sr) noexcept
    {
        const float fc = std::clamp(hz, 20.0f, 0.45f * sr);
        alpha = 1.0f - std::exp(-kTau * fc / sr);
    }

    float lp(float x) noexcept
    {
        y += alpha * (x - y);
        return y;
    }

    float hp(float x) noexcept
    {
        return x - lp(x);
    }
};

struct KitVoiceStyle
{
    float pitchMult { 1.0f };
    float decayMult { 1.0f };
    float drive { 1.3f };
    float brightMult { 1.0f };
    std::uint32_t seed { 0x13579BDFu };
};

KitVoiceStyle styleForKit(const juce::String& kitTag)
{
    if (kitTag == "punch")
        return { 1.08f, 0.74f, 1.85f, 1.25f, 0x2468ACE1u };
    if (kitTag == "sub")
        return { 0.88f, 1.28f, 1.65f, 0.82f, 0x9E3779B9u };
    return { 1.00f, 1.00f, 1.35f, 1.00f, 0x13579BDFu }; // analog
}

std::filesystem::path toFsPath(const juce::String& s)
{
#if JUCE_WINDOWS
    return std::filesystem::path(s.toWideCharPointer());
#else
    return std::filesystem::path(s.toStdString());
#endif
}

juce::String fromFsPath(const std::filesystem::path& p)
{
#if JUCE_WINDOWS
    return juce::String(p.c_str());
#else
    return juce::String::fromUTF8(p.c_str());
#endif
}

std::string makeCacheKey(const juce::String& idOrPath, double targetSampleRate)
{
    const auto rateInt = static_cast<std::int64_t>(std::llround(clampSampleRate(targetSampleRate)));
    return idOrPath.toStdString() + "@" + std::to_string(rateInt);
}

std::shared_ptr<const DecodedSample> resampleIfNeeded(juce::AudioBuffer<float>&& src,
                                                      double srcRate,
                                                      double targetRate)
{
    const double safeSrc = clampSampleRate(srcRate);
    const double safeDst = clampSampleRate(targetRate);
    const int srcFrames = src.getNumSamples();
    const int numCh = std::clamp(src.getNumChannels(), 1, kMaxDecodedChannels);

    if (srcFrames <= 0 || std::abs(safeSrc - safeDst) < 1.0)
    {
        auto decoded = std::make_shared<DecodedSample>();
        decoded->sampleRate = safeDst;
        decoded->audio = std::move(src);
        return decoded;
    }

    const double ratio = safeSrc / safeDst;
    const int dstFrames = std::max(1, static_cast<int>(std::llround(static_cast<double>(srcFrames) / ratio)));
    const std::size_t projectedBytes = static_cast<std::size_t>(numCh)
                                     * static_cast<std::size_t>(dstFrames)
                                     * sizeof(float);
    if (projectedBytes > kMaxDecodedBytes)
        return nullptr;

    juce::AudioBuffer<float> dst(numCh, dstFrames);
    dst.clear();

    for (int c = 0; c < numCh; ++c)
    {
        juce::LagrangeInterpolator interp;
        interp.reset();
        interp.process(ratio, src.getReadPointer(c), dst.getWritePointer(c), dstFrames);
    }

    // Sanitize non-finite samples after interpolation
    for (int c = 0; c < numCh; ++c)
    {
        auto* p = dst.getWritePointer(c);
        for (int i = 0; i < dstFrames; ++i)
        {
            if (!std::isfinite(p[i]))
                p[i] = 0.0f;
        }
    }

    auto decoded = std::make_shared<DecodedSample>();
    decoded->sampleRate = safeDst;
    decoded->audio = std::move(dst);
    return decoded;
}

std::shared_ptr<const DecodedSample> decodeFileFromDisk(const juce::String& sourcePath,
                                                        double targetSampleRate,
                                                        std::stop_token stop)
{
    if (sourcePath.isEmpty() || stop.stop_requested())
        return nullptr;

    const juce::File file(sourcePath);
    if (!file.existsAsFile() || !isSupportedAudioFile(file))
        return nullptr;

    const auto fileBytes = file.getSize();
    if (fileBytes <= 0 || fileBytes > maxSampleFileBytes)
        return nullptr;

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
        return nullptr;

    if (stop.stop_requested())
        return nullptr;

    const auto totalSamples = reader->lengthInSamples;
    const int srcChannels = static_cast<int>(reader->numChannels);
    const double srcRate = clampSampleRate(reader->sampleRate);
    if (totalSamples <= 0 || srcChannels <= 0)
        return nullptr;

    // Cap decoded length so malformed compressed files cannot exhaust RAM
    const std::int64_t maxFramesForBudget = static_cast<std::int64_t>(kMaxDecodedBytes / (sizeof(float) * 2ULL));
    const int framesToRead = static_cast<int>(std::min<std::int64_t>(totalSamples, maxFramesForBudget));
    const int readChannels = std::min(srcChannels, 2);

    juce::AudioBuffer<float> buf(2, framesToRead);
    buf.clear();
    if (!reader->read(&buf, 0, framesToRead, 0, true, readChannels >= 2))
        return nullptr;

    if (stop.stop_requested())
        return nullptr;

    // Duplicate mono to stereo for consistent dual-channel playback
    if (readChannels == 1)
        buf.copyFrom(1, 0, buf, 0, 0, framesToRead);

    return resampleIfNeeded(std::move(buf), srcRate, targetSampleRate);
}
} // namespace

std::shared_ptr<const DecodedSample> synthesizeBuiltinSample(const juce::String& builtinId, double sampleRate)
{
    const double srD = clampSampleRate(sampleRate);
    const float sr = static_cast<float>(srD);

    juce::String kitTag = "analog";
    juce::String role = "kick";
    if (builtinId.startsWith("builtin:"))
    {
        const auto rest = builtinId.substring(8);
        const int colon = rest.indexOfChar(':');
        if (colon > 0)
        {
            kitTag = rest.substring(0, colon);
            role = rest.substring(colon + 1);
        }
        else if (rest.isNotEmpty())
        {
            role = rest;
        }
    }

    const auto style = styleForKit(kitTag);
    std::uint32_t rng = style.seed ^ static_cast<std::uint32_t>(role.hashCode());
    if (rng == 0)
        rng = 0x12345678u;

    auto makeBuf = [sr](float durationSec) {
        const int frames = std::max(64, static_cast<int>(std::llround(durationSec * sr)));
        juce::AudioBuffer<float> b(2, frames);
        b.clear();
        return b;
    };

    juce::AudioBuffer<float> buffer;
    float targetPeak = 0.90f;

    if (role == "kick" || role == "kick_alt")
    {
        const bool alt = (role == "kick_alt");
        const float dur = (alt ? 0.36f : 0.44f) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        float phase = 0.0f;
        const float fEnd = (alt ? 58.0f : 48.0f) * style.pitchMult;
        const float fBoost = (alt ? 155.0f : 185.0f) * style.pitchMult;
        OnePole clickLp;
        clickLp.setLowPass(3200.0f * style.brightMult, sr);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float pitchEnv = std::exp(-t / (alt ? 0.022f : 0.032f));
            const float freq = fEnd + fBoost * pitchEnv;
            phase += freq / sr;
            const float amp = std::exp(-t / ((alt ? 0.14f : 0.19f) * style.decayMult));
            const float body = std::sin(kTau * phase) * amp;
            const float click = clickLp.lp(nextNoise(rng)) * std::exp(-t / 0.0045f) * (alt ? 0.48f : 0.32f);
            const float s = softTanh((body + click) * style.drive);
            l[i] = s;
            r[i] = s;
        }
        targetPeak = 0.94f;
    }
    else if (role == "sub808" || role == "sub808_alt")
    {
        const bool alt = (role == "sub808_alt");
        const float dur = (alt ? 1.55f : 1.25f) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        float phase = 0.0f;
        const float baseHz = (kitTag == "sub" ? 41.20f : 43.65f) * (alt ? 0.8909f : 1.0f);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float drop = std::exp(-t / (alt ? 0.042f : 0.026f));
            const float freq = baseHz * (1.0f + (alt ? 2.8f : 2.1f) * drop);
            phase += freq / sr;
            const float env = std::exp(-t / ((alt ? 0.72f : 0.56f) * style.decayMult));
            const float sig = std::sin(kTau * phase) + 0.18f * std::sin(2.0f * kTau * phase) * env;
            const float click = nextNoise(rng) * std::exp(-t / 0.003f) * 0.12f;
            const float s = softTanh((sig * env + click) * (style.drive * (alt ? 1.35f : 1.05f)));
            l[i] = s;
            r[i] = s;
        }
        targetPeak = 0.92f;
    }
    else if (role == "snare" || role == "snare_alt")
    {
        const bool alt = (role == "snare_alt");
        const float dur = (alt ? 0.25f : 0.34f) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        float p1 = 0.0f;
        float p2 = 0.0f;
        OnePole wireHp, wireLp;
        wireHp.setLowPass(1200.0f, sr);
        wireLp.setLowPass((alt ? 9800.0f : 8200.0f) * style.brightMult, sr);
        const float f1 = (alt ? 225.0f : 185.0f) * style.pitchMult;
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float drop = std::exp(-t / 0.018f);
            p1 += (f1 * (1.0f + 0.65f * drop)) / sr;
            p2 += (f1 * 1.54f * (1.0f + 0.5f * drop)) / sr;
            const float bodyEnv = std::exp(-t / ((alt ? 0.055f : 0.075f) * style.decayMult));
            const float body = (std::sin(kTau * p1) * 0.72f + std::sin(kTau * p2) * 0.28f) * bodyEnv;
            const float noiseL = nextNoise(rng);
            const float noiseR = nextNoise(rng);
            const float wireEnv = std::exp(-t / ((alt ? 0.095f : 0.135f) * style.decayMult));
            const float wMono = wireLp.lp(wireHp.hp(0.5f * (noiseL + noiseR))) * wireEnv * 0.78f;
            const float wWidth = (noiseL - noiseR) * 0.06f * wireEnv;
            l[i] = softTanh((body + wMono + wWidth) * style.drive * 0.9f);
            r[i] = softTanh((body + wMono - wWidth) * style.drive * 0.9f);
        }
        targetPeak = 0.88f;
    }
    else if (role == "clap" || role == "clap_alt")
    {
        const bool alt = (role == "clap_alt");
        const float dur = (alt ? 0.36f : 0.30f) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        const std::array<float, 4> bursts { 0.000f, alt ? 0.011f : 0.009f, alt ? 0.023f : 0.019f, alt ? 0.036f : 0.031f };
        OnePole hp, lp;
        hp.setLowPass(850.0f, sr);
        lp.setLowPass(4200.0f * style.brightMult, sr);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            float env = 0.0f;
            for (std::size_t b = 0; b < bursts.size(); ++b)
            {
                const float dt = t - bursts[b];
                if (dt >= 0.0f)
                {
                    const float tauDec = (b == bursts.size() - 1) ? ((alt ? 0.13f : 0.095f) * style.decayMult) : 0.0085f;
                    env += (b == bursts.size() - 1 ? 0.9f : 0.55f) * std::exp(-dt / tauDec);
                }
            }
            const float nL = nextNoise(rng);
            const float nR = nextNoise(rng);
            const float mid = lp.lp(hp.hp(0.5f * (nL + nR)));
            const float side = (nL - nR) * 0.14f;
            l[i] = softTanh((mid + side) * env * 0.9f);
            r[i] = softTanh((mid - side) * env * 0.9f);
        }
        targetPeak = 0.85f;
    }
    else if (role.startsWith("closed_hat") || role.startsWith("open_hat"))
    {
        const bool isOpen = role.startsWith("open_hat");
        const bool alt = role.endsWith("_alt");
        const float baseDur = isOpen ? (alt ? 0.78f : 0.62f) : (alt ? 0.075f : 0.095f);
        buffer = makeBuf(baseDur * style.decayMult);
        const int n = buffer.getNumSamples();
        constexpr std::array<float, 6> ratios { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
        std::array<float, 6> phases {};
        OnePole hp;
        hp.setLowPass((isOpen ? 5400.0f : 6800.0f) * style.brightMult, sr);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float env = std::exp(-t / ((isOpen ? (alt ? 0.28f : 0.22f) : (alt ? 0.022f : 0.032f)) * style.decayMult));
            float metal = 0.0f;
            for (std::size_t k = 0; k < ratios.size(); ++k)
            {
                phases[k] += (ratios[k] * (alt ? 1.13f : 1.0f) * style.pitchMult) / sr;
                const float sq = std::sin(kTau * phases[k]) >= 0.0f ? 1.0f : -1.0f;
                metal += sq;
            }
            metal *= (1.0f / 6.0f);
            const float nL = nextNoise(rng);
            const float nR = nextNoise(rng);
            const float sigL = hp.hp(metal * 0.65f + nL * 0.55f) * env;
            const float sigR = (metal * 0.65f + nR * 0.55f) * env * 0.85f;
            l[i] = softTanh(sigL * 1.1f);
            r[i] = softTanh((sigL * 0.6f + sigR * 0.4f) * 1.1f);
        }
        targetPeak = isOpen ? 0.72f : 0.68f;
    }
    else if (role.startsWith("crash") || role.startsWith("ride"))
    {
        const bool isCrash = role.startsWith("crash");
        const bool alt = role.endsWith("_alt");
        const float dur = (isCrash ? (alt ? 1.85f : 1.55f) : (alt ? 1.25f : 1.05f)) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        constexpr std::array<float, 6> cRatios { 312.0f, 449.0f, 619.0f, 821.0f, 1143.0f, 1528.0f };
        std::array<float, 6> phases {};
        OnePole hp;
        hp.setLowPass(isCrash ? 3600.0f : 4200.0f, sr);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        float bellPhase = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float env = std::exp(-t / ((isCrash ? 0.58f : 0.34f) * style.decayMult));
            float metal = 0.0f;
            for (std::size_t k = 0; k < cRatios.size(); ++k)
            {
                phases[k] += (cRatios[k] * (alt ? 1.12f : 1.0f) * style.pitchMult) / sr;
                metal += std::sin(kTau * phases[k] + 0.7f * std::sin(kTau * phases[(k + 1) % 6]));
            }
            metal *= (1.0f / 6.0f);
            float bell = 0.0f;
            if (!isCrash)
            {
                bellPhase += (alt ? 980.0f : 835.0f) * style.pitchMult / sr;
                bell = std::sin(kTau * bellPhase) * std::exp(-t / 0.14f) * 0.45f;
            }
            const float nL = nextNoise(rng);
            const float nR = nextNoise(rng);
            const float hL = hp.hp(nL * (isCrash ? 0.75f : 0.40f) + metal * 0.55f);
            const float hR = nR * (isCrash ? 0.55f : 0.25f) + metal * 0.45f;
            l[i] = softTanh((hL + bell) * env);
            r[i] = softTanh((hR + bell) * env);
        }
        targetPeak = isCrash ? 0.74f : 0.68f;
    }
    else if (role.startsWith("tom_"))
    {
        float fBase = 110.0f;
        float dec = 0.24f;
        if (role == "tom_mid")  { fBase = 152.0f; dec = 0.20f; }
        if (role == "tom_high") { fBase = 212.0f; dec = 0.16f; }
        buffer = makeBuf(dec * 2.2f * style.decayMult);
        const int n = buffer.getNumSamples();
        float phase = 0.0f;
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float drop = std::exp(-t / 0.024f);
            phase += (fBase * style.pitchMult * (1.0f + 0.95f * drop)) / sr;
            const float env = std::exp(-t / (dec * style.decayMult));
            const float body = (std::sin(kTau * phase) + 0.18f * std::sin(1.59f * kTau * phase)) * env;
            const float stick = nextNoise(rng) * std::exp(-t / 0.004f) * 0.25f;
            const float s = softTanh((body + stick) * style.drive * 0.85f);
            l[i] = s;
            r[i] = s;
        }
        targetPeak = 0.86f;
    }
    else if (role.startsWith("rim"))
    {
        const bool alt = role.endsWith("_alt");
        buffer = makeBuf(0.14f * style.decayMult);
        const int n = buffer.getNumSamples();
        float p1 = 0.0f;
        float p2 = 0.0f;
        const float f1 = (alt ? 520.0f : 465.0f) * style.pitchMult;
        const float f2 = (alt ? 1820.0f : 1580.0f) * style.pitchMult;
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            p1 += f1 / sr;
            p2 += f2 / sr;
            const float body = (std::sin(kTau * p1) * 0.6f + std::sin(kTau * p2) * 0.55f) * std::exp(-t / 0.014f);
            const float snap = nextNoise(rng) * std::exp(-t / 0.003f) * 0.45f;
            const float s = softTanh((body + snap) * 1.4f);
            l[i] = s;
            r[i] = s;
        }
        targetPeak = 0.84f;
    }
    else if (role.startsWith("perc_"))
    {
        int idx = 1;
        if (role == "perc_2") idx = 2;
        else if (role == "perc_3") idx = 3;
        else if (role == "perc_4") idx = 4;

        buffer = makeBuf((idx == 4 ? 0.30f : 0.22f) * style.decayMult);
        const int n = buffer.getNumSamples();
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        float p1 = 0.0f;
        float p2 = 0.0f;
        OnePole hp;
        hp.setLowPass(4600.0f, sr);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            float s = 0.0f;
            if (idx == 1) // conga-like tuned perc
            {
                p1 += (310.0f * style.pitchMult * (1.0f + 0.35f * std::exp(-t / 0.015f))) / sr;
                s = std::sin(kTau * p1) * std::exp(-t / 0.065f);
            }
            else if (idx == 2) // metallic cowbell
            {
                p1 += 540.0f * style.pitchMult / sr;
                p2 += 800.0f * style.pitchMult / sr;
                const float sq = (std::sin(kTau * p1) >= 0.0f ? 0.5f : -0.5f)
                               + (std::sin(kTau * p2) >= 0.0f ? 0.5f : -0.5f);
                s = sq * std::exp(-t / 0.08f);
            }
            else if (idx == 3) // shaker
            {
                const float env = std::sin(std::min(1.0f, t / 0.025f) * 1.5707f) * std::exp(-t / 0.045f);
                s = hp.hp(nextNoise(rng)) * env;
            }
            else // woodclave / high ping
            {
                p1 += 1420.0f * style.pitchMult / sr;
                s = std::sin(kTau * p1) * std::exp(-t / 0.028f) + nextNoise(rng) * std::exp(-t / 0.002f) * 0.25f;
            }
            l[i] = softTanh(s * 1.25f);
            r[i] = softTanh(s * 1.25f);
        }
        targetPeak = 0.80f;
    }
    else if (role.startsWith("fx_"))
    {
        int idx = 1;
        if (role == "fx_2") idx = 2;
        else if (role == "fx_3") idx = 3;
        else if (role == "fx_4") idx = 4;

        const float dur = (idx == 1 ? 0.85f : (idx == 3 ? 1.10f : 0.60f)) * style.decayMult;
        buffer = makeBuf(dur);
        const int n = buffer.getNumSamples();
        float p = 0.0f;
        OnePole lp;
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            const float u = t / dur;
            float sL = 0.0f;
            float sR = 0.0f;
            if (idx == 1) // short riser sweep
            {
                lp.setLowPass(300.0f + 5200.0f * u * u, sr);
                const float env = u * (1.0f - std::pow(u, 6.0f));
                sL = lp.lp(nextNoise(rng)) * env;
                sR = lp.lp(nextNoise(rng)) * env;
            }
            else if (idx == 2) // laser zap
            {
                const float freq = 1800.0f * std::exp(-t / 0.07f) + 95.0f;
                p += freq / sr;
                const float env = std::exp(-t / 0.14f);
                sL = sR = std::sin(kTau * p) * env;
            }
            else if (idx == 3) // sub impact
            {
                const float freq = 95.0f * std::exp(-t / 0.09f) + 38.0f;
                p += freq / sr;
                const float env = std::exp(-t / 0.42f);
                const float wash = nextNoise(rng) * std::exp(-t / 0.35f) * 0.25f;
                sL = softTanh((std::sin(kTau * p) + wash) * env * 1.4f);
                sR = softTanh((std::sin(kTau * p) - wash) * env * 1.4f);
            }
            else // shimmer chime
            {
                p += (740.0f * (1.0f + 0.02f * std::sin(kTau * 6.0f * t))) / sr;
                const float env = std::exp(-t / 0.22f);
                sL = std::sin(kTau * p) * env;
                sR = std::sin(kTau * p * 1.005f) * env;
            }
            l[i] = sL;
            r[i] = sR;
        }
        targetPeak = 0.78f;
    }
    else // custom_1..3 or unknown fallback
    {
        buffer = makeBuf(0.28f * style.decayMult);
        const int n = buffer.getNumSamples();
        float p = 0.0f;
        const float freq = role.endsWith("2") ? 330.0f : (role.endsWith("3") ? 440.0f : 220.0f);
        auto* l = buffer.getWritePointer(0);
        auto* r = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / sr;
            p += (freq * style.pitchMult) / sr;
            const float s = std::sin(kTau * p) * std::exp(-t / 0.09f);
            l[i] = s;
            r[i] = s;
        }
        targetPeak = 0.78f;
    }

    applyEdgeFadesAndNormalize(buffer, srD, targetPeak);

    auto decoded = std::make_shared<DecodedSample>();
    decoded->sampleRate = srD;
    decoded->audio = std::move(buffer);
    return decoded;
}

SampleBankCache::~SampleBankCache()
{
    cancelPendingAsync();
}

SampleBankCache& SampleBankCache::instance()
{
    static SampleBankCache globalCache;
    return globalCache;
}

std::shared_ptr<const DecodedSample> SampleBankCache::loadVariant(const SampleVariant& variant,
                                                                  double targetSampleRate,
                                                                  std::stop_token stop)
{
    const double safeRate = clampSampleRate(targetSampleRate);
    const bool hasFile = variant.sourcePath.isNotEmpty();

    juce::String keySource = variant.builtinId;
    if (hasFile)
    {
        std::error_code ec;
        const auto canon = std::filesystem::weakly_canonical(
            toFsPath(variant.sourcePath), ec);
        keySource = ec ? variant.sourcePath : fromFsPath(canon);
    }
    if (keySource.isEmpty())
        keySource = "builtin:analog:kick";

    const std::string key = makeCacheKey(keySource, safeRate);

    // Fast path: cache lookup
    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        if (auto it = entries.find(key); it != entries.end() && it->second.sample != nullptr)
            return it->second.sample;
    }

    if (stop.stop_requested())
        return nullptr;

    std::shared_ptr<const DecodedSample> loaded;
    if (hasFile)
        loaded = decodeFileFromDisk(variant.sourcePath, safeRate, stop);

    if (loaded == nullptr && !stop.stop_requested())
    {
        const juce::String fallbackId = variant.builtinId.isNotEmpty()
            ? variant.builtinId
            : juce::String("builtin:analog:kick");
        const std::string fbKey = makeCacheKey(fallbackId, safeRate);

        std::lock_guard<std::mutex> lock(cacheMutex);
        if (auto it = entries.find(fbKey); it != entries.end() && it->second.sample != nullptr)
            return it->second.sample;

        loaded = synthesizeBuiltinSample(fallbackId, safeRate);
        if (loaded != nullptr)
            entries[fbKey] = { loaded };
        return loaded;
    }

    if (loaded == nullptr)
        return nullptr;

    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        if (auto it = entries.find(key); it != entries.end() && it->second.sample != nullptr)
            return it->second.sample;
        entries[key] = { loaded };
    }
    return loaded;
}

std::shared_ptr<const PadAudioSet> SampleBankCache::loadAudioSet(const Patch& patch,
                                                                 double targetSampleRate,
                                                                 std::stop_token stop)
{
    auto set = std::make_shared<PadAudioSet>();
    const double safeRate = clampSampleRate(targetSampleRate);

    for (int i = 0; i < totalPads; ++i)
    {
        if (stop.stop_requested())
            return nullptr;

        const auto& pad = patch.pads[static_cast<std::size_t>(i)];
        if (const auto* variant = pad.activeVariant())
        {
            set->pads[static_cast<std::size_t>(i)] = loadVariant(*variant, safeRate, stop);
        }
        else
        {
            SampleVariant fallback;
            fallback.builtinId = "builtin:analog:custom_1";
            set->pads[static_cast<std::size_t>(i)] = loadVariant(fallback, safeRate, stop);
        }
    }
    return set;
}

void SampleBankCache::loadAudioSetAsync(const Patch& patch,
                                        double targetSampleRate,
                                        std::function<void(std::shared_ptr<const PadAudioSet>)> onComplete)
{
    std::jthread oldThread;
    {
        std::lock_guard<std::mutex> lock(asyncMutex);
        oldThread = std::move(asyncThread);
        if (oldThread.joinable())
            oldThread.request_stop();
    }
    // Join outside mutex to avoid deadlocking if a callback interacts with cache
    if (oldThread.joinable())
        oldThread.join();

    Patch patchCopy = patch;
    std::lock_guard<std::mutex> lock(asyncMutex);
    asyncThread = std::jthread([this, p = std::move(patchCopy), targetSampleRate, cb = std::move(onComplete)](std::stop_token stop) mutable {
        auto result = loadAudioSet(p, targetSampleRate, stop);
        if (!stop.stop_requested() && result != nullptr && cb)
            cb(std::move(result));
    });
}

void SampleBankCache::cancelPendingAsync()
{
    std::jthread oldThread;
    {
        std::lock_guard<std::mutex> lock(asyncMutex);
        oldThread = std::move(asyncThread);
        if (oldThread.joinable())
            oldThread.request_stop();
    }
    if (oldThread.joinable())
        oldThread.join();
}

void SampleBankCache::clear()
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    entries.clear();
}

void SampleBankCache::evictUnused()
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    for (auto it = entries.begin(); it != entries.end();)
    {
        if (it->second.sample == nullptr || it->second.sample.use_count() <= 1)
            it = entries.erase(it);
        else
            ++it;
    }
}

std::size_t SampleBankCache::cachedBytes() const noexcept
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    std::size_t total = 0;
    for (const auto& [k, v] : entries)
    {
        if (v.sample != nullptr)
            total += v.sample->bytes();
    }
    return total;
}

std::size_t SampleBankCache::cachedCount() const noexcept
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    return entries.size();
}
} // namespace musika::kinetik
