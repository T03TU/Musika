// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <unordered_map>

namespace musika::kinetik
{
struct DecodedSample
{
    juce::AudioBuffer<float> audio;
    double sampleRate { 44100.0 };

    std::size_t bytes() const noexcept
    {
        return static_cast<std::size_t>(audio.getNumChannels())
             * static_cast<std::size_t>(audio.getNumSamples())
             * sizeof(float);
    }
};

struct PadAudioSet
{
    std::array<std::shared_ptr<const DecodedSample>, totalPads> pads {};

    std::size_t totalBytes() const noexcept
    {
        std::size_t sum = 0;
        for (const auto& p : pads)
        {
            if (p != nullptr)
                sum += p->bytes();
        }
        return sum;
    }
};

// Pure C++20 procedural synthesizer for all built-in starter kit voices.
// Supports builtinIds such as "builtin:analog:kick", "builtin:punch:snare", "builtin:sub:808", etc.
std::shared_ptr<const DecodedSample> synthesizeBuiltinSample(const juce::String& builtinId, double sampleRate);

// Thread-safe shared decoded sample cache keyed by canonical path / builtinId + target sample rate.
// Resamples ONCE at load time when source rate != target rate. Limits external file reads to 32 MiB.
class SampleBankCache
{
public:
    SampleBankCache() = default;
    ~SampleBankCache();

    SampleBankCache(const SampleBankCache&) = delete;
    SampleBankCache& operator=(const SampleBankCache&) = delete;

    static SampleBankCache& instance();

    // Loads or retrieves a single variant at targetSampleRate (falls back to builtin synthesis if needed).
    std::shared_ptr<const DecodedSample> loadVariant(const SampleVariant& variant,
                                                     double targetSampleRate,
                                                     std::stop_token stop = {});

    // Synchronously builds a complete 32-pad audio set for patch at targetSampleRate.
    std::shared_ptr<const PadAudioSet> loadAudioSet(const Patch& patch,
                                                    double targetSampleRate,
                                                    std::stop_token stop = {});

    // Asynchronously builds a PadAudioSet on this cache's single managed std::jthread and calls
    // onComplete on completion (unless cancelled by a newer loadAudioSetAsync call or destruction).
    // Note: multi-instance hosts should run their own per-instance std::jthread calling loadAudioSet()
    // so concurrent instances do not cancel each other's loads.
    void loadAudioSetAsync(const Patch& patch,
                           double targetSampleRate,
                           std::function<void(std::shared_ptr<const PadAudioSet>)> onComplete);

    void cancelPendingAsync();
    void clear();
    void evictUnused();

    std::size_t cachedBytes() const noexcept;
    std::size_t cachedCount() const noexcept;

private:
    struct CacheEntry
    {
        std::shared_ptr<const DecodedSample> sample;
    };

    mutable std::mutex cacheMutex;
    std::unordered_map<std::string, CacheEntry> entries;

    std::mutex asyncMutex;
    std::jthread asyncThread;
};
} // namespace musika::kinetik
