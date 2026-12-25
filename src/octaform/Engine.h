// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Effects.h"
#include "Patch.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace musika::octaform
{
// Fixed real-time voice pool capacities (pre-allocated in Engine::prepare()).
inline constexpr int maxMelodicVoices = 32;
inline constexpr int maxDrumVoices = 32;
inline constexpr int max808Voices = 1;
inline constexpr int scopeCapacity = 4096; // power-of-two stereo analyzer buffer
inline constexpr std::size_t maxNoteEventsPerBlock = 4096;

// Mirrors musika::hexion::NoteEvent field-for-field for host parity.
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
// 4096-frame stereo ring buffer backing Waveform, Spectrum, Stereo Scope, and Vector views.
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

    // Copies up to min(maxFrames, scopeCapacity) most recent stereo frames in
    // oldest-to-newest order. Returns the number of frames copied.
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
    std::atomic<int> activeMelodicVoices { 0 };
    std::atomic<int> activeDrumVoices { 0 };
    std::atomic<bool> active808 { false };
    std::atomic<float> peakLeft { 0.0f };
    std::atomic<float> peakRight { 0.0f };
    std::atomic<float> last808Hz { 43.65f };
    std::atomic<std::uint8_t> lastChokeGroup { 0 };
    std::atomic<float> limiterGainReductionDb { 0.0f };
};

// Built-in physical-modeling GM1 workstation engine.
// Real-time contract:
//   - prepare(sampleRate, maxBlockSize) pre-allocates fixed voice pools (32 melodic + 32 drum + 1 mono 808),
//     lookup tables, scratch buffers, and Effects delay/reverb lines.
//   - render() performs zero heap allocations and acquires zero locks.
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

    // Renders frames stereo samples into left/right (overwrite).
    // Safe when frames == 0 or frames > maxBlockSize (subdivided using pre-allocated scratch buffers).
    void render(float* left, float* right, int frames, double bpm, const Patch& patch, bool offline,
                std::span<const NoteEvent> notes, bool panic) noexcept;

    bool sounding() const noexcept;
    double sampleRate() const noexcept;

    const ScopeRingBuffer& scope() const noexcept;
    const EngineTelemetry& telemetry() const noexcept;

    static float midiToHz(float midiNote) noexcept;

private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace musika::octaform
