// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Engine.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <numbers>
#include <vector>

namespace musika::kinetik
{
namespace
{
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTau = 2.0f * kPi;
constexpr int kControlRateFrames = 32;
constexpr int kSilentCullFrames = 64;
constexpr float kSilenceThreshold = 1e-5f;
constexpr float kChokeFadeSec = 0.004f;
constexpr float kStealFadeSec = 0.002f;
constexpr int kDefaultScratchFrames = 1024;
constexpr int kNoIndex = -1;

inline float clampf(float x, float lo, float hi) noexcept
{
    return x < lo ? lo : (x > hi ? hi : x);
}

inline float sanitizeFloat(float x) noexcept
{
    return std::isfinite(x) ? x : 0.0f;
}

inline float fastTanh(float x) noexcept
{
    if (x <= -4.97f) return -1.0f;
    if (x >= 4.97f) return 1.0f;
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return x * (945.0f + 105.0f * x2 + x4) / (945.0f + 420.0f * x2 + 15.0f * x4);
}

inline float panLeftGain(float pan) noexcept
{
    const float p = clampf(pan, -1.0f, 1.0f);
    return std::cos(0.25f * kPi * (p + 1.0f));
}

inline float panRightGain(float pan) noexcept
{
    const float p = clampf(pan, -1.0f, 1.0f);
    return std::sin(0.25f * kPi * (p + 1.0f));
}

inline float dbToLinear(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float linearToDb(float lin) noexcept
{
    return lin > 1e-6f ? 20.0f * std::log10(lin) : -120.0f;
}

enum class EnvStage : std::uint8_t
{
    idle = 0,
    attack,
    hold,
    decay,
    sustain,
    release
};

struct StereoSvf
{
    float ic1eqL { 0.0f };
    float ic2eqL { 0.0f };
    float ic1eqR { 0.0f };
    float ic2eqR { 0.0f };
    float a1 { 0.0f };
    float a2 { 0.0f };
    float a3 { 0.0f };
    float k { 1.0f };
    FilterType type { FilterType::lowPass };

    void reset() noexcept
    {
        ic1eqL = ic2eqL = ic1eqR = ic2eqR = 0.0f;
    }

    void update(float cutoffHz, float reso, FilterType ftype, float sampleRate) noexcept
    {
        type = ftype;
        const float fc = clampf(cutoffHz, 20.0f, 0.45f * sampleRate);
        const float g = std::tan(kPi * fc / sampleRate);
        k = clampf(2.0f - 1.92f * clampf(reso, 0.0f, 0.95f), 0.08f, 2.0f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void process(float& l, float& r) noexcept
    {
        const float v3L = l - ic2eqL;
        const float v1L = a1 * ic1eqL + a2 * v3L;
        const float v2L = ic2eqL + a2 * ic1eqL + a3 * v3L;
        ic1eqL = 2.0f * v1L - ic1eqL;
        ic2eqL = 2.0f * v2L - ic2eqL;

        const float v3R = r - ic2eqR;
        const float v1R = a1 * ic1eqR + a2 * v3R;
        const float v2R = ic2eqR + a2 * ic1eqR + a3 * v3R;
        ic1eqR = 2.0f * v1R - ic1eqR;
        ic2eqR = 2.0f * v2R - ic2eqR;

        if (type == FilterType::lowPass)
        {
            l = v2L;
            r = v2R;
        }
        else if (type == FilterType::bandPass)
        {
            l = v1L;
            r = v1R;
        }
        else
        {
            l = l - k * v1L - v2L;
            r = r - k * v1R - v2R;
        }
    }
};

struct DelayLine
{
    std::vector<float> data;
    int mask { 0 };
    int cursor { 0 };

    void prepare(int minSamples)
    {
        int size = 1;
        while (size < std::max(64, minSamples))
            size <<= 1;
        data.assign(static_cast<std::size_t>(size), 0.0f);
        mask = size - 1;
        cursor = 0;
    }

    void clear() noexcept
    {
        std::fill(data.begin(), data.end(), 0.0f);
        cursor = 0;
    }

    float read(int lag) const noexcept
    {
        return data[static_cast<std::size_t>((cursor - lag) & mask)];
    }

    void push(float x) noexcept
    {
        data[static_cast<std::size_t>(cursor)] = sanitizeFloat(x);
        cursor = (cursor + 1) & mask;
    }
};

struct HadamardRoom
{
    std::array<DelayLine, 4> lines {};
    std::array<int, 4> lags { 1, 1, 1, 1 };
    std::array<float, 4> dampState {};
    float dampAlpha { 0.35f };
    float feedback { 0.56f };
    int tailRemaining { 0 };
    int tailDurationFrames { 24000 };

    void prepare(double sampleRate)
    {
        constexpr std::array<float, 4> delayMs { 13.7f, 19.3f, 27.1f, 35.9f };
        for (std::size_t i = 0; i < 4; ++i)
        {
            const int lag = std::max(16, static_cast<int>(std::llround(sampleRate * delayMs[i] * 0.001)));
            lags[i] = lag;
            lines[i].prepare(lag + 16);
        }
        dampAlpha = clampf(1.0f - std::exp(-kTau * 4800.0f / static_cast<float>(sampleRate)), 0.05f, 0.9f);
        tailDurationFrames = static_cast<int>(std::llround(sampleRate * 0.65));
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : lines)
            l.clear();
        dampState = {};
        tailRemaining = 0;
    }

    void process(float inL, float inR, float mix, float& outL, float& outR) noexcept
    {
        if (std::abs(inL) + std::abs(inR) > 1e-6f)
            tailRemaining = tailDurationFrames;
        else if (tailRemaining > 0)
            --tailRemaining;

        std::array<float, 4> y {};
        for (std::size_t i = 0; i < 4; ++i)
        {
            const float raw = lines[i].read(lags[i]);
            dampState[i] += dampAlpha * (raw - dampState[i]);
            y[i] = dampState[i];
        }

        // Normalized 4x4 Hadamard mixing matrix (1/2 factor)
        const float h0 = 0.5f * (y[0] + y[1] + y[2] + y[3]);
        const float h1 = 0.5f * (y[0] - y[1] + y[2] - y[3]);
        const float h2 = 0.5f * (y[0] + y[1] - y[2] - y[3]);
        const float h3 = 0.5f * (y[0] - y[1] - y[2] + y[3]);

        const float mono = 0.5f * (inL + inR);
        lines[0].push(inL * 0.6f + h0 * feedback);
        lines[1].push(inR * 0.6f + h1 * feedback);
        lines[2].push(mono * 0.5f + h2 * feedback);
        lines[3].push((inL - inR) * 0.35f + h3 * feedback);

        const float wetL = 0.5f * (y[0] + y[2]);
        const float wetR = 0.5f * (y[1] + y[3]);
        const float dry = 1.0f - 0.35f * mix;
        outL = inL * dry + wetL * mix;
        outR = inR * dry + wetR * mix;
    }
};

struct Voice
{
    bool active { false };
    int padIndex { 0 };
    std::uint32_t noteId { 0 };
    int chokeGroup { 0 };
    float velocityGain { 1.0f };
    float notePan { 0.0f };

    const DecodedSample* sample { nullptr };
    std::uint64_t sampleGen { 0 };
    double playPos { 0.0 };
    int intPlayPos { 0 };
    int endFrame { 0 };
    int startFrame { 0 };
    bool reverse { false };
    bool unityPitch { true };
    double rateRatio { 1.0 };

    EnvStage stage { EnvStage::idle };
    float envLevel { 0.0f };
    int holdFramesLeft { 0 };
    float attackStep { 0.0f };
    float decayCoeff { 0.999f };
    float releaseCoeff { 0.99f };
    float sustainLevel { 0.0f };
    bool oneShot { true };

    bool fadingOut { false };
    float fadeGain { 1.0f };
    float fadeCoeff { 0.99f };

    int silentFrames { 0 };
    float lastOutL { 0.0f };
    float lastOutR { 0.0f };

    StereoSvf svf {};
    bool filterEnabled { false };
    int ctrlCountdown { 0 };

    // Intrusive doubly-linked list links
    int next { kNoIndex };
    int prev { kNoIndex };
};

struct RetainedAudioSet
{
    std::shared_ptr<const PadAudioSet> set;
    std::uint64_t gen { 0 };
    std::uint64_t supersededAtSeq { std::numeric_limits<std::uint64_t>::max() };
};

int findPadForMidiNote(const Patch& patch, int midiNote) noexcept
{
    for (int i = 0; i < totalPads; ++i)
    {
        if (patch.pads[static_cast<std::size_t>(i)].midiNote == midiNote)
            return i;
    }
    return -1;
}
} // namespace

struct Engine::State
{
    double sampleRate { 44100.0 };
    int maxBlockSize { kDefaultScratchFrames };

    std::array<Voice, maxVoices> voices {};
    int activeHead { kNoIndex };
    int freeHead { 0 };
    int activeCount { 0 };

    // Audio-set wait-free publication + deferred non-RT reclamation
    std::atomic<const PadAudioSet*> activeSetPtr { nullptr };
    std::atomic<std::uint64_t> activeGen { 0 };
    std::atomic<std::uint64_t> minActiveGen { 0 };
    std::atomic<std::uint64_t> renderSeq { 0 }; // odd = inside render, even = outside
    mutable std::mutex nonRtAudioMutex;
    std::shared_ptr<const PadAudioSet> currentSharedSet;
    std::vector<RetainedAudioSet> retainedSets;
    std::uint64_t nextGen { 1 };

    // Pre-allocated FX & scratch state
    std::vector<float> busLeft;
    std::vector<float> busRight;
    float declickL { 0.0f };
    float declickR { 0.0f };
    float declickCoeff { 0.95f };
    HadamardRoom room;
    float toneLpL { 0.0f };
    float toneLpR { 0.0f };
    float toneAlpha { 0.15f };
    float glueEnv { 0.0f };
    float glueAttack { 0.05f };
    float glueRelease { 0.002f };
    float limEnv { 1.0f };
    float limAttack { 0.25f };
    float limRelease { 0.0025f };
    float padLevelDecay { 0.9985f };

    std::array<float, totalPads> localPadLevels {};
    std::atomic<bool> isSounding { false };

    ScopeRingBuffer scopeBuffer;
    EngineTelemetry telemetryData;

    void initFreeList() noexcept
    {
        activeHead = kNoIndex;
        activeCount = 0;
        freeHead = 0;
        for (int i = 0; i < maxVoices; ++i)
        {
            voices[static_cast<std::size_t>(i)] = Voice {};
            voices[static_cast<std::size_t>(i)].next = (i + 1 < maxVoices) ? (i + 1) : kNoIndex;
            voices[static_cast<std::size_t>(i)].prev = kNoIndex;
        }
    }

    int allocateVoiceSlot() noexcept
    {
        if (freeHead == kNoIndex)
            return kNoIndex;
        const int idx = freeHead;
        auto& v = voices[static_cast<std::size_t>(idx)];
        freeHead = v.next;
        v.prev = kNoIndex;
        v.next = activeHead;
        if (activeHead != kNoIndex)
            voices[static_cast<std::size_t>(activeHead)].prev = idx;
        activeHead = idx;
        v.active = true;
        ++activeCount;
        return idx;
    }

    void releaseVoiceSlot(int idx) noexcept
    {
        auto& v = voices[static_cast<std::size_t>(idx)];
        if (!v.active)
            return;
        if (v.prev != kNoIndex)
            voices[static_cast<std::size_t>(v.prev)].next = v.next;
        else
            activeHead = v.next;
        if (v.next != kNoIndex)
            voices[static_cast<std::size_t>(v.next)].prev = v.prev;

        v.active = false;
        v.sample = nullptr;
        v.stage = EnvStage::idle;
        v.envLevel = 0.0f;
        v.fadingOut = false;
        v.prev = kNoIndex;
        v.next = freeHead;
        freeHead = idx;
        --activeCount;
    }

    void beginFadeOut(Voice& v, float fadeSec) noexcept
    {
        v.fadingOut = true;
        const float samples = std::max(1.0f, static_cast<float>(sampleRate) * fadeSec);
        v.fadeCoeff = std::exp(-6.9f / samples);
    }

    void triggerChokeGroup(int chokeGroup) noexcept
    {
        if (chokeGroup <= 0)
            return;
        for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
        {
            auto& v = voices[static_cast<std::size_t>(idx)];
            if (v.chokeGroup == chokeGroup && !v.fadingOut)
                beginFadeOut(v, kChokeFadeSec);
        }
        telemetryData.lastChokeGroup.store(static_cast<std::uint8_t>(chokeGroup), std::memory_order_relaxed);
    }

    int countVoicesForPad(int padIdx) const noexcept
    {
        int count = 0;
        for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
        {
            if (voices[static_cast<std::size_t>(idx)].padIndex == padIdx)
                ++count;
        }
        return count;
    }

    int chooseStealCandidate(int targetPadIdx) const noexcept
    {
        int bestIdx = activeHead;
        int bestScore = std::numeric_limits<int>::max();
        float bestEnergy = std::numeric_limits<float>::max();

        std::array<int, totalPads> perPad {};
        for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
            perPad[static_cast<std::size_t>(voices[static_cast<std::size_t>(idx)].padIndex)]++;

        for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
        {
            const auto& v = voices[static_cast<std::size_t>(idx)];
            const bool isRel = v.fadingOut || v.stage == EnvStage::release;
            const bool samePad = (v.padIndex == targetPadIdx);
            const bool overCap = perPad[static_cast<std::size_t>(v.padIndex)] >= maxVoicesPerPad;

            int priority = 3;
            if (isRel && samePad && perPad[static_cast<std::size_t>(targetPadIdx)] >= maxVoicesPerPad)
                priority = 0;
            else if (isRel)
                priority = 1;
            else if (overCap)
                priority = 2;

            const float energy = v.envLevel * v.fadeGain;
            if (priority < bestScore || (priority == bestScore && energy < bestEnergy))
            {
                bestScore = priority;
                bestEnergy = energy;
                bestIdx = idx;
            }
        }
        return bestIdx;
    }

    void updateEnvCoeffs(Voice& v, const PadSettings& pad) const noexcept
    {
        const float sr = static_cast<float>(sampleRate);
        const float attFrames = std::max(1.0f, pad.attackMs * 0.001f * sr);
        v.attackStep = 1.0f / attFrames;
        v.holdFramesLeft = std::max(0, static_cast<int>(pad.holdMs * 0.001f * sr));
        const float decFrames = std::max(1.0f, pad.decayMs * 0.001f * sr);
        v.decayCoeff = std::exp(-5.0f / decFrames);
        v.sustainLevel = clampf(pad.sustain, 0.0f, 1.0f);
        const float relFrames = std::max(1.0f, pad.releaseMs * 0.001f * sr);
        v.releaseCoeff = std::exp(-5.0f / relFrames);
        v.oneShot = pad.oneShot;
    }

    void updateEnvCoeffsKeepHold(Voice& v, const PadSettings& pad) const noexcept
    {
        const float sr = static_cast<float>(sampleRate);
        const float attFrames = std::max(1.0f, pad.attackMs * 0.001f * sr);
        v.attackStep = 1.0f / attFrames;
        const float decFrames = std::max(1.0f, pad.decayMs * 0.001f * sr);
        v.decayCoeff = std::exp(-5.0f / decFrames);
        v.sustainLevel = clampf(pad.sustain, 0.0f, 1.0f);
        const float relFrames = std::max(1.0f, pad.releaseMs * 0.001f * sr);
        v.releaseCoeff = std::exp(-5.0f / relFrames);
        v.oneShot = pad.oneShot;
    }

    void triggerNoteOn(const NoteEvent& ev,
                       const Patch& patch,
                       const PadAudioSet* curSet,
                       std::uint64_t curGen) noexcept
    {
        if (curSet == nullptr)
            return;

        const int padIdx = findPadForMidiNote(patch, ev.pitch);
        if (padIdx < 0 || padIdx >= totalPads)
            return;

        const auto& pad = patch.pads[static_cast<std::size_t>(padIdx)];
        const auto* sample = curSet->pads[static_cast<std::size_t>(padIdx)].get();
        if (sample == nullptr || sample->audio.getNumSamples() <= 0 || sample->audio.getNumChannels() <= 0)
            return;

        if (pad.chokeGroup > 0)
            triggerChokeGroup(pad.chokeGroup);

        if (countVoicesForPad(padIdx) >= maxVoicesPerPad)
        {
            int victim = kNoIndex;
            float lowest = std::numeric_limits<float>::max();
            for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
            {
                const auto& vv = voices[static_cast<std::size_t>(idx)];
                if (vv.padIndex == padIdx && !vv.fadingOut)
                {
                    const float e = vv.envLevel * vv.fadeGain;
                    if (e < lowest)
                    {
                        lowest = e;
                        victim = idx;
                    }
                }
            }
            if (victim != kNoIndex)
            {
                beginFadeOut(voices[static_cast<std::size_t>(victim)], kStealFadeSec);
                telemetryData.voicesStolen.fetch_add(1, std::memory_order_relaxed);
            }
        }

        int slot = allocateVoiceSlot();
        if (slot == kNoIndex)
        {
            slot = chooseStealCandidate(padIdx);
            if (slot == kNoIndex)
                return;
            // Fold victim's last output into the 2 ms exponential de-click tail to prevent hard-steal pops
            const auto& victim = voices[static_cast<std::size_t>(slot)];
            declickL = sanitizeFloat(declickL + victim.lastOutL);
            declickR = sanitizeFloat(declickR + victim.lastOutR);
            telemetryData.voicesStolen.fetch_add(1, std::memory_order_relaxed);
        }

        auto& v = voices[static_cast<std::size_t>(slot)];
        const int totalFrames = sample->audio.getNumSamples();
        const int sFrame = std::clamp(static_cast<int>(pad.startNorm * static_cast<float>(totalFrames)), 0, totalFrames - 1);
        const int eFrame = std::clamp(static_cast<int>(pad.endNorm * static_cast<float>(totalFrames)), sFrame + 1, totalFrames);

        const float rawSemi = pad.tuneSemitones + pad.fineCents * 0.01f + ev.finePitchSemi;
        const float semi = std::isfinite(rawSemi) ? clampf(rawSemi, -48.0f, 48.0f) : 0.0f;
        double ratio = std::pow(2.0, static_cast<double>(semi) / 12.0);
        if (!std::isfinite(ratio) || ratio <= 0.0)
            ratio = 1.0;
        const bool isUnity = std::abs(ratio - 1.0) < 1e-6;

        v.padIndex = padIdx;
        v.noteId = ev.id;
        v.chokeGroup = pad.chokeGroup;
        const float curvedVel = applyVelocityCurve(clampf(ev.velocity, 0.0f, 1.0f), patch.velocityCurve);
        v.velocityGain = (1.0f - pad.velocitySensitivity) + pad.velocitySensitivity * curvedVel;
        v.notePan = clampf(ev.pan, -1.0f, 1.0f);

        v.sample = sample;
        v.sampleGen = curGen;
        v.startFrame = sFrame;
        v.endFrame = eFrame;
        v.reverse = pad.reverse;
        v.unityPitch = isUnity;
        v.rateRatio = ratio;
        v.playPos = pad.reverse ? static_cast<double>(eFrame - 1) : static_cast<double>(sFrame);
        v.intPlayPos = pad.reverse ? (eFrame - 1) : sFrame;

        updateEnvCoeffs(v, pad);
        v.stage = (pad.attackMs <= 0.6f) ? EnvStage::hold : EnvStage::attack;
        v.envLevel = (v.stage == EnvStage::hold) ? 1.0f : 0.0f;
        if (v.stage == EnvStage::hold && v.holdFramesLeft <= 0)
            v.stage = EnvStage::decay;

        v.fadingOut = false;
        v.fadeGain = 1.0f;
        v.silentFrames = 0;
        v.lastOutL = 0.0f;
        v.lastOutR = 0.0f;
        v.filterEnabled = pad.filterEnabled;
        v.svf.reset();
        v.svf.update(pad.filterCutoffHz, pad.filterReso, pad.filterType, static_cast<float>(sampleRate));
        v.ctrlCountdown = kControlRateFrames;

        telemetryData.lastTriggeredPad.store(padIdx, std::memory_order_relaxed);
    }

    void triggerNoteOff(std::uint32_t noteId) noexcept
    {
        for (int idx = activeHead; idx != kNoIndex; idx = voices[static_cast<std::size_t>(idx)].next)
        {
            auto& v = voices[static_cast<std::size_t>(idx)];
            if (v.noteId == noteId && !v.oneShot && v.stage != EnvStage::release)
                v.stage = EnvStage::release;
        }
    }

    void reapOldAudioSetsLocked() noexcept
    {
        const std::uint64_t seqNow = renderSeq.load(std::memory_order_acquire);
        const std::uint64_t minGen = minActiveGen.load(std::memory_order_acquire);
        const bool outsideRender = ((seqNow & 1ULL) == 0ULL);

        for (auto it = retainedSets.begin(); it != retainedSets.end();)
        {
            const bool superseded = it->supersededAtSeq != std::numeric_limits<std::uint64_t>::max();
            const bool renderPassed = outsideRender && superseded && (seqNow >= it->supersededAtSeq + 2ULL);
            const bool voiceDone = (it->gen < minGen);
            if (renderPassed && voiceDone)
                it = retainedSets.erase(it);
            else
                ++it;
        }
    }

    void renderSubBlock(float* outL,
                        float* outR,
                        int frames,
                        const Patch& patch,
                        std::span<const NoteEvent> notes,
                        int blockStartFrame,
                        std::size_t& eventCursor,
                        const PadAudioSet* curSet,
                        std::uint64_t curGen,
                        bool anySolo,
                        float& blockPeakL,
                        float& blockPeakR,
                        float& maxLimGrDb) noexcept
    {
        std::fill_n(busLeft.data(), frames, 0.0f);
        std::fill_n(busRight.data(), frames, 0.0f);

        // Precompute per-pad gains & pan once per sub-block
        std::array<float, totalPads> padGainL {};
        std::array<float, totalPads> padGainR {};
        std::array<float, totalPads> padDrive {};
        std::array<bool, totalPads> padAudible {};

        for (int p = 0; p < totalPads; ++p)
        {
            const auto& pad = patch.pads[static_cast<std::size_t>(p)];
            const bool audible = anySolo ? (pad.solo && !pad.muted) : !pad.muted;
            padAudible[static_cast<std::size_t>(p)] = audible;
            if (audible)
            {
                const float g = clampf(pad.gain, 0.0f, 2.0f);
                padGainL[static_cast<std::size_t>(p)] = g * panLeftGain(pad.pan);
                padGainR[static_cast<std::size_t>(p)] = g * panRightGain(pad.pan);
                padDrive[static_cast<std::size_t>(p)] = 1.0f + clampf(pad.drive, 0.0f, 1.0f) * 3.5f;
            }
        }

        const int blockEndFrame = blockStartFrame + frames;

        auto renderVoiceRange = [&](int from, int to) noexcept {
            if (to <= from)
                return;
            int idx = activeHead;
            while (idx != kNoIndex)
            {
                auto& v = voices[static_cast<std::size_t>(idx)];
                const int nextIdx = v.next;
                if (v.sample == nullptr)
                {
                    releaseVoiceSlot(idx);
                    idx = nextIdx;
                    continue;
                }

                const int padIdx = v.padIndex;
                const auto& pad = patch.pads[static_cast<std::size_t>(padIdx)];
                const auto& buf = v.sample->audio;
                const int numCh = buf.getNumChannels();
                const int numSamples = buf.getNumSamples();
                const float* srcL = buf.getReadPointer(0);
                const float* srcR = numCh > 1 ? buf.getReadPointer(1) : srcL;

                const bool audible = padAudible[static_cast<std::size_t>(padIdx)];
                const float velG = v.velocityGain;
                const float pL = audible ? padGainL[static_cast<std::size_t>(padIdx)] * velG * (v.notePan > 0.0f ? (1.0f - 0.5f * v.notePan) : 1.0f) : 0.0f;
                const float pR = audible ? padGainR[static_cast<std::size_t>(padIdx)] * velG * (v.notePan < 0.0f ? (1.0f + 0.5f * v.notePan) : 1.0f) : 0.0f;
                const float drv = padDrive[static_cast<std::size_t>(padIdx)];
                const bool useDrive = (pad.drive > 0.005f);
                const bool useFilter = pad.filterEnabled;

                bool dead = false;
                for (int f = from; f < to; ++f)
                {
                    if (--v.ctrlCountdown <= 0)
                    {
                        v.ctrlCountdown = kControlRateFrames;
                        updateEnvCoeffsKeepHold(v, pad);
                        v.filterEnabled = pad.filterEnabled;
                        if (useFilter)
                            v.svf.update(pad.filterCutoffHz, pad.filterReso, pad.filterType, static_cast<float>(sampleRate));
                    }

                    // Sample read: unity-pitch zero-interp fast path vs linear interp
                    float sL = 0.0f;
                    float sR = 0.0f;
                    if (v.unityPitch)
                    {
                        const int pos = v.intPlayPos;
                        if (pos < 0 || pos >= numSamples || (!v.reverse && pos >= v.endFrame) || (v.reverse && pos < v.startFrame))
                        {
                            dead = true;
                            break;
                        }
                        sL = srcL[pos];
                        sR = srcR[pos];
                        v.intPlayPos += v.reverse ? -1 : 1;
                    }
                    else
                    {
                        if ((!v.reverse && v.playPos >= static_cast<double>(v.endFrame - 1))
                            || (v.reverse && v.playPos <= static_cast<double>(v.startFrame)))
                        {
                            dead = true;
                            break;
                        }
                        const int i0 = std::clamp(static_cast<int>(v.playPos), 0, numSamples - 1);
                        const int i1 = std::min(i0 + 1, numSamples - 1);
                        const float frac = static_cast<float>(v.playPos - static_cast<double>(i0));
                        sL = srcL[i0] + frac * (srcL[i1] - srcL[i0]);
                        sR = srcR[i0] + frac * (srcR[i1] - srcR[i0]);
                        v.playPos += v.reverse ? -v.rateRatio : v.rateRatio;
                    }

                    // AHDSR envelope
                    switch (v.stage)
                    {
                        case EnvStage::attack:
                            v.envLevel += v.attackStep;
                            if (v.envLevel >= 1.0f)
                            {
                                v.envLevel = 1.0f;
                                v.stage = (v.holdFramesLeft > 0) ? EnvStage::hold : EnvStage::decay;
                            }
                            break;
                        case EnvStage::hold:
                            if (--v.holdFramesLeft <= 0)
                                v.stage = EnvStage::decay;
                            break;
                        case EnvStage::decay:
                            if (v.oneShot)
                            {
                                v.envLevel *= v.decayCoeff;
                            }
                            else
                            {
                                v.envLevel = v.sustainLevel + (v.envLevel - v.sustainLevel) * v.decayCoeff;
                                if (std::abs(v.envLevel - v.sustainLevel) < 1e-4f)
                                {
                                    v.envLevel = v.sustainLevel;
                                    v.stage = EnvStage::sustain;
                                }
                            }
                            break;
                        case EnvStage::sustain:
                            break;
                        case EnvStage::release:
                            v.envLevel *= v.releaseCoeff;
                            break;
                        case EnvStage::idle:
                            dead = true;
                            break;
                    }

                    if (dead)
                        break;

                    float env = v.envLevel;
                    if (v.fadingOut)
                    {
                        v.fadeGain *= v.fadeCoeff;
                        env *= v.fadeGain;
                        if (v.fadeGain < 1e-4f)
                        {
                            dead = true;
                            break;
                        }
                    }

                    if (useFilter)
                        v.svf.process(sL, sR);

                    if (useDrive)
                    {
                        const float norm = 1.0f / fastTanh(drv);
                        sL = fastTanh(sL * drv) * norm;
                        sR = fastTanh(sR * drv) * norm;
                    }

                    const float oL = sanitizeFloat(sL * env * pL);
                    const float oR = sanitizeFloat(sR * env * pR);
                    v.lastOutL = oL;
                    v.lastOutR = oR;
                    busLeft[static_cast<std::size_t>(f)] += oL;
                    busRight[static_cast<std::size_t>(f)] += oR;

                    const float mag = std::max(std::abs(oL), std::abs(oR));
                    if (mag > localPadLevels[static_cast<std::size_t>(padIdx)])
                        localPadLevels[static_cast<std::size_t>(padIdx)] = mag;

                    // Silent-voice auto-cull (<1e-5 for 64 consecutive frames past attack)
                    if (v.stage != EnvStage::attack && std::max(std::abs(sL * env), std::abs(sR * env)) < kSilenceThreshold)
                    {
                        if (++v.silentFrames >= kSilentCullFrames)
                        {
                            dead = true;
                            break;
                        }
                    }
                    else
                    {
                        v.silentFrames = 0;
                    }
                }

                if (dead)
                    releaseVoiceSlot(idx);
                idx = nextIdx;
            }
        };

        int cursorFrame = 0;
        while (eventCursor < notes.size())
        {
            const auto& ev = notes[eventCursor];
            const int evFrame = std::clamp(ev.frame, 0, blockEndFrame);
            if (evFrame >= blockEndFrame)
                break;

            const int localFrame = std::clamp(evFrame - blockStartFrame, cursorFrame, frames);
            renderVoiceRange(cursorFrame, localFrame);
            cursorFrame = localFrame;

            if (ev.velocity > 0.0f)
                triggerNoteOn(ev, patch, curSet, curGen);
            else
                triggerNoteOff(ev.id);
            ++eventCursor;
        }
        renderVoiceRange(cursorFrame, frames);

        // Apply 2 ms exponential de-click tail from any hard-stolen voices
        if (std::abs(declickL) + std::abs(declickR) > 1e-6f)
        {
            for (int f = 0; f < frames; ++f)
            {
                busLeft[static_cast<std::size_t>(f)] += declickL;
                busRight[static_cast<std::size_t>(f)] += declickR;
                declickL *= declickCoeff;
                declickR *= declickCoeff;
            }
            if (std::abs(declickL) + std::abs(declickR) <= 1e-6f)
                declickL = declickR = 0.0f;
        }

        // Silent-block FX bypass when no voices and room tail expired
        float blockEnergy = 0.0f;
        for (int f = 0; f < frames; ++f)
            blockEnergy += std::abs(busLeft[static_cast<std::size_t>(f)]) + std::abs(busRight[static_cast<std::size_t>(f)]);

        if (activeCount == 0 && room.tailRemaining <= 0 && blockEnergy < 1e-7f)
        {
            std::fill_n(outL, frames, 0.0f);
            std::fill_n(outR, frames, 0.0f);
            for (auto& lvl : localPadLevels)
                lvl *= std::pow(padLevelDecay, static_cast<float>(frames));
            limEnv += (1.0f - limEnv) * clampf(static_cast<float>(frames) * limRelease, 0.0f, 1.0f);
            return;
        }

        // Master bus chain: drive -> tone tilt -> glue comp -> Hadamard room -> gain/pan -> soft limiter
        const float busDriveAmt = clampf(patch.bus.drive, 0.0f, 1.0f);
        const float busDriveGain = 1.0f + busDriveAmt * 2.5f;
        const float busDriveNorm = busDriveAmt > 0.005f ? (1.0f / fastTanh(busDriveGain)) : 1.0f;
        const float tilt = clampf(patch.bus.toneTilt, -1.0f, 1.0f);
        const float glueAmt = clampf(patch.bus.glueComp, 0.0f, 1.0f);
        const float roomMix = clampf(patch.bus.roomMix, 0.0f, 0.8f);
        const float masterG = clampf(patch.bus.gain, 0.0f, 1.5f);
        const float masterPanL = masterG * panLeftGain(patch.bus.pan);
        const float masterPanR = masterG * panRightGain(patch.bus.pan);
        const bool limOn = patch.bus.limiterEnabled;
        const float limThresh = dbToLinear(clampf(patch.bus.limiterThresholdDb, -24.0f, 0.0f));

        for (int f = 0; f < frames; ++f)
        {
            float l = busLeft[static_cast<std::size_t>(f)];
            float r = busRight[static_cast<std::size_t>(f)];

            if (busDriveAmt > 0.005f)
            {
                l = fastTanh(l * busDriveGain) * busDriveNorm;
                r = fastTanh(r * busDriveGain) * busDriveNorm;
            }

            if (std::abs(tilt) > 0.005f)
            {
                toneLpL += toneAlpha * (l - toneLpL);
                toneLpR += toneAlpha * (r - toneLpR);
                const float hiL = l - toneLpL;
                const float hiR = r - toneLpR;
                const float lowG = 1.0f - 0.35f * tilt;
                const float hiG = 1.0f + 0.45f * tilt;
                l = toneLpL * lowG + hiL * hiG;
                r = toneLpR * lowG + hiR * hiG;
            }

            if (glueAmt > 0.005f)
            {
                const float det = std::max(std::abs(l), std::abs(r));
                const float c = det > glueEnv ? glueAttack : glueRelease;
                glueEnv += c * (det - glueEnv);
                const float thresh = 0.25f;
                if (glueEnv > thresh)
                {
                    const float over = glueEnv / thresh;
                    const float compG = std::pow(over, -0.55f * glueAmt);
                    const float makeup = 1.0f + 0.25f * glueAmt;
                    l *= compG * makeup;
                    r *= compG * makeup;
                }
            }

            if (roomMix > 0.001f || room.tailRemaining > 0)
            {
                float rwL = l;
                float rwR = r;
                room.process(l, r, roomMix, rwL, rwR);
                l = rwL;
                r = rwR;
            }

            l *= masterPanL;
            r *= masterPanR;

            if (limOn)
            {
                const float peak = std::max(std::abs(l), std::abs(r));
                const float targetG = peak > limThresh ? (limThresh / peak) : 1.0f;
                const float coeff = targetG < limEnv ? limAttack : limRelease;
                limEnv += coeff * (targetG - limEnv);
                l *= limEnv;
                r *= limEnv;
                const float grDb = linearToDb(limEnv);
                if (grDb < maxLimGrDb)
                    maxLimGrDb = grDb;
            }

            // Final safety soft clip to keep outputs strictly bounded and finite
            l = fastTanh(sanitizeFloat(l) * 0.98f) * 1.02f;
            r = fastTanh(sanitizeFloat(r) * 0.98f) * 1.02f;
            l = clampf(l, -1.0f, 1.0f);
            r = clampf(r, -1.0f, 1.0f);

            outL[f] = l;
            outR[f] = r;
            blockPeakL = std::max(blockPeakL, std::abs(l));
            blockPeakR = std::max(blockPeakR, std::abs(r));
        }

        // Decay pad level meters once per sub-block
        const float decay = std::pow(padLevelDecay, static_cast<float>(frames));
        for (auto& lvl : localPadLevels)
            lvl *= decay;
    }
};

Engine::Engine()
    : state(std::make_unique<State>())
{
    state->initFreeList();
}

Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

void Engine::prepare(double sampleRate, int maxBlockSize)
{
    const double sr = std::isfinite(sampleRate) && sampleRate >= 8000.0 ? std::min(sampleRate, 384000.0) : 44100.0;
    const int cap = std::max(64, maxBlockSize);

    state->sampleRate = sr;
    state->maxBlockSize = cap;
    state->busLeft.assign(static_cast<std::size_t>(cap), 0.0f);
    state->busRight.assign(static_cast<std::size_t>(cap), 0.0f);
    state->room.prepare(sr);

    state->toneAlpha = clampf(1.0f - std::exp(-kTau * 900.0f / static_cast<float>(sr)), 0.01f, 0.9f);
    state->glueAttack = clampf(1.0f - std::exp(-1.0f / (0.006f * static_cast<float>(sr))), 0.001f, 1.0f);
    state->glueRelease = clampf(1.0f - std::exp(-1.0f / (0.090f * static_cast<float>(sr))), 0.0001f, 1.0f);
    state->limAttack = clampf(1.0f - std::exp(-1.0f / (0.0008f * static_cast<float>(sr))), 0.01f, 1.0f);
    state->limRelease = clampf(1.0f - std::exp(-1.0f / (0.080f * static_cast<float>(sr))), 0.0001f, 1.0f);
    state->padLevelDecay = std::exp(-1.0f / (0.14f * static_cast<float>(sr)));
    state->declickCoeff = std::exp(-6.9f / std::max(1.0f, static_cast<float>(sr) * kStealFadeSec));

    reset();
}

void Engine::reset() noexcept
{
    if (!state)
        return;
    state->initFreeList();
    state->declickL = state->declickR = 0.0f;
    state->room.reset();
    state->toneLpL = state->toneLpR = 0.0f;
    state->glueEnv = 0.0f;
    state->limEnv = 1.0f;
    state->localPadLevels.fill(0.0f);
    state->isSounding.store(false, std::memory_order_relaxed);
    state->scopeBuffer.clear();

    state->telemetryData.activeVoices.store(0, std::memory_order_relaxed);
    state->telemetryData.peakLeft.store(0.0f, std::memory_order_relaxed);
    state->telemetryData.peakRight.store(0.0f, std::memory_order_relaxed);
    state->telemetryData.limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
    for (auto& lvl : state->telemetryData.padLevels)
        lvl.store(0.0f, std::memory_order_relaxed);

    state->minActiveGen.store(state->activeGen.load(std::memory_order_acquire), std::memory_order_release);
}

void Engine::setAudioSet(std::shared_ptr<const PadAudioSet> audioSet) noexcept
{
    if (!state)
        return;

    std::lock_guard<std::mutex> lock(state->nonRtAudioMutex);
    const std::uint64_t newGen = state->nextGen++;
    const std::uint64_t seqNow = state->renderSeq.load(std::memory_order_acquire);

    for (auto& entry : state->retainedSets)
    {
        if (entry.supersededAtSeq == std::numeric_limits<std::uint64_t>::max())
            entry.supersededAtSeq = seqNow;
    }

    if (audioSet != nullptr)
    {
        RetainedAudioSet retained;
        retained.set = audioSet;
        retained.gen = newGen;
        state->retainedSets.push_back(std::move(retained));
    }

    state->currentSharedSet = audioSet;
    state->activeSetPtr.store(audioSet.get(), std::memory_order_release);
    state->activeGen.store(newGen, std::memory_order_release);
    state->telemetryData.sampleMemoryBytes.store(audioSet ? audioSet->totalBytes() : 0, std::memory_order_relaxed);

    state->reapOldAudioSetsLocked();
}

std::shared_ptr<const PadAudioSet> Engine::audioSet() const noexcept
{
    if (!state)
        return nullptr;
    std::lock_guard<std::mutex> lock(state->nonRtAudioMutex);
    return state->currentSharedSet;
}

void Engine::render(float* left,
                    float* right,
                    int frames,
                    double /*bpm*/,
                    const Patch& patch,
                    bool /*offline*/,
                    std::span<const NoteEvent> notes,
                    bool panic) noexcept
{
    if (!state || frames <= 0 || left == nullptr || right == nullptr)
        return;

    juce::ScopedNoDenormals noDenormals;
    const auto t0 = std::chrono::steady_clock::now();

    // Enter RT critical epoch (wait-free odd sequence)
    state->renderSeq.fetch_add(1ULL, std::memory_order_acq_rel);

    const std::uint64_t curGen = state->activeGen.load(std::memory_order_acquire);
    const PadAudioSet* curSet = state->activeSetPtr.load(std::memory_order_acquire);

    if (panic)
    {
        state->initFreeList();
        state->declickL = state->declickR = 0.0f;
        state->room.reset();
        state->toneLpL = state->toneLpR = 0.0f;
        state->glueEnv = 0.0f;
        state->limEnv = 1.0f;
        state->localPadLevels.fill(0.0f);
        state->minActiveGen.store(curGen, std::memory_order_release);
        if (notes.empty())
        {
            std::fill_n(left, frames, 0.0f);
            std::fill_n(right, frames, 0.0f);
            state->isSounding.store(false, std::memory_order_relaxed);
            state->telemetryData.activeVoices.store(0, std::memory_order_relaxed);
            state->telemetryData.peakLeft.store(0.0f, std::memory_order_relaxed);
            state->telemetryData.peakRight.store(0.0f, std::memory_order_relaxed);
            state->telemetryData.limiterGainReductionDb.store(0.0f, std::memory_order_relaxed);
            for (auto& lvl : state->telemetryData.padLevels)
                lvl.store(0.0f, std::memory_order_relaxed);
            state->renderSeq.fetch_add(1ULL, std::memory_order_release);
            return;
        }
    }

    bool anySolo = false;
    for (int i = 0; i < totalPads; ++i)
    {
        if (patch.pads[static_cast<std::size_t>(i)].solo)
        {
            anySolo = true;
            break;
        }
    }

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    float maxLimGrDb = 0.0f;
    std::size_t eventCursor = 0;
    const int chunkMax = std::max(64, static_cast<int>(state->busLeft.size()));

    int offset = 0;
    while (offset < frames)
    {
        const int n = std::min(frames - offset, chunkMax);
        state->renderSubBlock(left + offset,
                              right + offset,
                              n,
                              patch,
                              notes,
                              offset,
                              eventCursor,
                              curSet,
                              curGen,
                              anySolo,
                              blockPeakL,
                              blockPeakR,
                              maxLimGrDb);
        offset += n;
    }

    // Update minimum active generation across remaining playing voices so non-RT side can reclaim safely
    std::uint64_t minGen = curGen;
    for (int idx = state->activeHead; idx != kNoIndex; idx = state->voices[static_cast<std::size_t>(idx)].next)
    {
        const auto vg = state->voices[static_cast<std::size_t>(idx)].sampleGen;
        if (vg < minGen)
            minGen = vg;
    }
    state->minActiveGen.store(minGen, std::memory_order_release);

    const bool stillSounding = (state->activeCount > 0) || (state->room.tailRemaining > 0);
    state->isSounding.store(stillSounding, std::memory_order_relaxed);

    if (stillSounding || blockPeakL > 1e-6f || blockPeakR > 1e-6f)
        state->scopeBuffer.pushBlock(left, right, frames);

    // Telemetry updates
    state->telemetryData.activeVoices.store(state->activeCount, std::memory_order_relaxed);
    int prevPeak = state->telemetryData.peakVoices.load(std::memory_order_relaxed);
    while (state->activeCount > prevPeak
           && !state->telemetryData.peakVoices.compare_exchange_weak(prevPeak, state->activeCount, std::memory_order_relaxed))
    {}

    state->telemetryData.peakLeft.store(blockPeakL, std::memory_order_relaxed);
    state->telemetryData.peakRight.store(blockPeakR, std::memory_order_relaxed);
    state->telemetryData.limiterGainReductionDb.store(maxLimGrDb, std::memory_order_relaxed);
    for (int i = 0; i < totalPads; ++i)
        state->telemetryData.padLevels[static_cast<std::size_t>(i)].store(state->localPadLevels[static_cast<std::size_t>(i)], std::memory_order_relaxed);

    const auto t1 = std::chrono::steady_clock::now();
    const auto us = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    state->telemetryData.renderCpuMicros.store(us, std::memory_order_relaxed);

    // Exit RT critical epoch (even sequence)
    state->renderSeq.fetch_add(1ULL, std::memory_order_release);
}

bool Engine::sounding() const noexcept
{
    return state && state->isSounding.load(std::memory_order_relaxed);
}

double Engine::sampleRate() const noexcept
{
    return state ? state->sampleRate : 44100.0;
}

const ScopeRingBuffer& Engine::scope() const noexcept
{
    return state->scopeBuffer;
}

const EngineTelemetry& Engine::telemetry() const noexcept
{
    return state->telemetryData;
}

float Engine::midiToHz(float midiNote) noexcept
{
    return 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f);
}

int Engine::copyPadWaveformPeakEnvelope(const DecodedSample* sample,
                                        float* outMin,
                                        float* outMax,
                                        int numBuckets,
                                        float startNorm,
                                        float endNorm) noexcept
{
    if (sample == nullptr || outMin == nullptr || outMax == nullptr || numBuckets <= 0)
        return 0;

    const int totalFrames = sample->audio.getNumSamples();
    const int numCh = sample->audio.getNumChannels();
    if (totalFrames <= 0 || numCh <= 0)
        return 0;

    const float sNorm = clampf(startNorm, 0.0f, 0.99f);
    const float eNorm = clampf(endNorm, sNorm + 0.005f, 1.0f);
    const int startFrame = std::clamp(static_cast<int>(sNorm * static_cast<float>(totalFrames)), 0, totalFrames - 1);
    const int endFrame = std::clamp(static_cast<int>(eNorm * static_cast<float>(totalFrames)), startFrame + 1, totalFrames);
    const int spanFrames = endFrame - startFrame;
    const std::int64_t span64 = static_cast<std::int64_t>(spanFrames);
    const std::int64_t buckets64 = static_cast<std::int64_t>(numBuckets);

    const float* ch0 = sample->audio.getReadPointer(0);
    const float* ch1 = numCh > 1 ? sample->audio.getReadPointer(1) : ch0;

    for (int b = 0; b < numBuckets; ++b)
    {
        const std::int64_t b64 = static_cast<std::int64_t>(b);
        const int f0 = startFrame + static_cast<int>((span64 * b64) / buckets64);
        const int f1 = std::max(f0 + 1, startFrame + static_cast<int>((span64 * (b64 + 1)) / buckets64));
        const int hi = std::min(f1, totalFrames);
        float loV = 0.0f;
        float hiV = 0.0f;
        for (int f = f0; f < hi; ++f)
        {
            const float m = 0.5f * (ch0[f] + ch1[f]);
            if (m < loV) loV = m;
            if (m > hiV) hiV = m;
        }
        outMin[b] = loV;
        outMax[b] = hiV;
    }
    return numBuckets;
}
} // namespace musika::kinetik
