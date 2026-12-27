// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"
#include "SampleBank.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace musika::kinetik
{
inline constexpr int maxVoices = 64;
inline constexpr int maxVoicesPerPad = 8;
inline constexpr int scopeCapacity = 4096; // power-of-two stereo analyzer buffer
inline constexpr std::size_t maxNoteEventsPerBlock = 4096;
inline constexpr int maxChokeGroups = 4; // 1..4 (CH1..CH4), 0 = none

// Mirrors musika::octaform::NoteEvent / musika::hexion::NoteEvent field-for-field.
// Convention: velocity > 0.0f = note-on; velocity <= 0.0f = note-off (matched by id).
struct NoteEvent
{
    std::uint32_t id {};
    int pitch {};
    int frame {};
    float velocity {};
    float pan {};
    double elapsedBeats {};
    float modX { 0.5f };
    float modY { 0.5f };
    float release { 0.5f };
    std::uint8_t colorGroup { 0 };
    float finePitchSemi { 0.0f };
    bool isSlide { false };
    bool isPortamento { false };
    float portaFromPitch { 60.0f };
    double slideDurationSec { 0.05 };
};

// Lock-free single-producer (audio thread) / single-consumer (UI thread)
// 4096-frame stereo ring buffer backing Waveform / Spectrum / Scope views.
struct ScopeRingBuffer
{
    static constexpr std::size_t capacity = static_cast<std::size_t>(scopeCapacity);
    static constexpr std::size_t mask = capacity - 1;
    static_assert((capacity & mask) == 0, "ScopeRingBuffer capacity must be a power of two");

    std::array<float, capacity> left {};
    std::array<float, capacity> right {};
    std::atomic<std::uint64_t> writePos { 0 };

    void clear() noexcept
    {
        left.fill(0.0f);
        right.fill(0.0f);
        writePos.store(0, std::memory_order_release);
    }

    void push(float l, float r) noexcept
    {
        const auto pos = writePos.load(std::memory_order_relaxed);
        const auto idx = static_cast<std::size_t>(pos & mask);
        left[idx] = l;
        right[idx] = r;
        writePos.store(pos + 1, std::memory_order_release);
    }

    void pushBlock(const float* l, const float* r, int frames) noexcept
    {
        if (frames <= 0 || l == nullptr || r == nullptr)
            return;
        auto pos = writePos.load(std::memory_order_relaxed);
        for (int i = 0; i < frames; ++i)
        {
            const auto idx = static_cast<std::size_t>(pos & mask);
            left[idx] = l[i];
            right[idx] = r[i];
            ++pos;
        }
        writePos.store(pos, std::memory_order_release);
    }

    int copyLatest(float* outL, float* outR, int maxFrames) const noexcept
    {
        if (maxFrames <= 0 || outL == nullptr || outR == nullptr)
            return 0;
        const auto end = writePos.load(std::memory_order_acquire);
        const auto available = static_cast<std::uint64_t>(std::min<std::uint64_t>(end, capacity));
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(available, static_cast<std::uint64_t>(maxFrames)));
        const auto start = end - count;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto idx = static_cast<std::size_t>((start + i) & mask);
            outL[i] = left[idx];
            outR[i] = right[idx];
        }
        return static_cast<int>(count);
    }
};

// Lock-free telemetry snapshot written by the audio thread and read by the UI.
struct EngineTelemetry
{
    std::atomic<int> activeVoices { 0 };
    std::atomic<int> peakVoices { 0 };
    std::atomic<float> peakLeft { 0.0f };
    std::atomic<float> peakRight { 0.0f };
    std::atomic<std::size_t> sampleMemoryBytes { 0 };
    std::atomic<int> lastTriggeredPad { -1 };
    std::atomic<std::uint8_t> lastChokeGroup { 0 };
    std::atomic<std::uint64_t> voicesStolen { 0 };
    std::atomic<std::uint64_t> renderCpuMicros { 0 };
    std::atomic<float> limiterGainReductionDb { 0.0f };
    std::array<std::atomic<float>, totalPads> padLevels {};
};

// Real-time 64-voice sample drum kit engine.
// Real-time contract:
//   - prepare(sampleRate, maxBlockSize) pre-allocates voice pool, scratch buffers, and Hadamard room lines.
//   - render() performs zero heap allocations and acquires zero locks.
//   - setAudioSet() performs a wait-free pointer publication for the audio thread and defers
//     freeing superseded PadAudioSets until no active voice references them.
class Engine
{
public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;

    void prepare(double sampleRate, int maxBlockSize = 1024);
    void reset() noexcept;

    // Non-RT safe publication of a new 32-pad audio set. Safe to call while render() runs concurrently.
    void setAudioSet(std::shared_ptr<const PadAudioSet> audioSet) noexcept;
    std::shared_ptr<const PadAudioSet> audioSet() const noexcept;

    // Renders frames stereo samples into left/right (overwrite).
    // Safe when frames == 0 or frames > maxBlockSize (subdivided using pre-allocated scratch buffers).
    void render(float* left, float* right, int frames, double bpm, const Patch& patch, bool offline,
                std::span<const NoteEvent> notes, bool panic) noexcept;

    bool sounding() const noexcept;
    double sampleRate() const noexcept;

    const ScopeRingBuffer& scope() const noexcept;
    const EngineTelemetry& telemetry() const noexcept;

    static float midiToHz(float midiNote) noexcept;

    // Computes downsampled min/max peak buckets for UI waveform preview (no allocations).
    static int copyPadWaveformPeakEnvelope(const DecodedSample* sample,
                                           float* outMin,
                                           float* outMax,
                                           int numBuckets,
                                           float startNorm = 0.0f,
                                           float endNorm = 1.0f) noexcept;

private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace musika::kinetik
