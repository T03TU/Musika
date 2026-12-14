// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Project.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>

namespace musika::engine
{
class StreamSource final : private juce::TimeSliceClient
{
public:
    static std::shared_ptr<StreamSource> open(const juce::File&, bool realtime = true);
    ~StreamSource() override;

    double sampleRate() const noexcept { return reader->sampleRate; }
    juce::int64 length() const noexcept { return reader->lengthInSamples; }
    bool failed() const noexcept { return readFailed.load(std::memory_order_relaxed); }
    void prefetch(double position) noexcept;
    bool mix(float* left, float* right, int count, double position, double increment,
             const Clip& clip) noexcept;

    static constexpr int waveformBins = 512;
    float peak(int bin) const noexcept { return waveform[static_cast<std::size_t>(bin)].load(std::memory_order_relaxed); }

private:
    static constexpr int pageFrames = 4096;
    enum State { empty, requested, loading, ready, reading };

    struct Page
    {
        std::atomic<State> state { empty };
        juce::int64 start {};
        unsigned lastUse {};
        juce::AudioBuffer<float> audio { 2, pageFrames + 1 };
    };

    StreamSource(std::unique_ptr<juce::AudioFormatReader>, bool realtime);
    int useTimeSlice() override;
    Page* acquire(juce::int64 start) noexcept;
    void request(juce::int64 start) noexcept;
    bool load(Page&) noexcept;

    std::unique_ptr<juce::AudioFormatReader> reader;
    std::shared_ptr<juce::TimeSliceThread> mediaWorker;
    std::array<Page, 12> pages;
    std::array<std::atomic<float>, waveformBins> waveform {};
    juce::AudioBuffer<float> overviewBuffer { 2, pageFrames };
    juce::int64 overviewPosition {};
    unsigned useCounter {};
    std::atomic<bool> readFailed {};
};
}
