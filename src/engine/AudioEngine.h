// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "AudioRecorder.h"
#include "Sequencer.h"
#include "LiveMidi.h"
#include <atomic>
#include <array>
#include <cstdint>
#include <vector>

namespace musika::engine
{
// Wait-free SPSC producer (audio thread), lock-free atomic snapshot consumer (UI thread).
struct MonitorRingBuffer
{
    static constexpr int capacity = 8192;            // power of two (~170 ms at 48 kHz)
    static constexpr int mask = capacity - 1;
    static constexpr int defaultMeterWindow = 1024;  // used when numSamples <= 0

    static_assert((capacity & mask) == 0);
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

    void push(const float* const* output, int outputChannels, int frames) noexcept;
    void clear() noexcept;
    int copySnapshot(float* dest, int numSamples,
                     float& peakL, float& peakR, float& rmsL, float& rmsR) const noexcept;

private:
    std::array<std::atomic<float>, capacity> left {};
    std::array<std::atomic<float>, capacity> right {};
    std::atomic<std::uint64_t> writePos { 0 };
};

struct AudioLatencyInfo
{
    int inputLatencySamples { 0 };
    int outputLatencySamples { 0 };
    int bufferSizeSamples { 0 };
    double sampleRate { 44100.0 };
    int rtlSamples { 0 };
    bool driverReportedLatency { false };
};

struct AudioInputChannelInfo
{
    int index { 0 };
    juce::String name;
    bool active { false };
};

class AudioEngine : private juce::AudioIODeviceCallback,
                    private juce::ChangeListener
{
public:
    ~AudioEngine() override;
    void initialise(const juce::XmlElement* savedAudioDeviceXml = nullptr);
    void loadDeviceState(const juce::XmlElement* savedAudioDeviceXml);
    void shutdown();
    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }
    Sequencer& getSequencer() noexcept { return sequencer; }
    LiveMidi& getLiveMidi() noexcept { return midi; }
    AudioRecorder& getAudioRecorder() noexcept { return recorder; }

    std::vector<AudioInputChannelInfo> getAvailableInputChannels() const;
    AudioLatencyInfo getLatencyInfo() const noexcept;
    void setPlaybackTrackingMode(PlaybackTrackingMode mode) noexcept;
    PlaybackTrackingMode getPlaybackTrackingMode() const noexcept
    {
        return trackingMode.load(std::memory_order_relaxed);
    }

    static constexpr int monitorCapacity = MonitorRingBuffer::capacity;
    int copyMonitorSnapshot(float* dest, int numSamples,
                            float& peakL, float& peakR, float& rmsL, float& rmsR) const noexcept;
    void pushMonitorSamples(const float* const* output, int outputChannels, int frames) noexcept;
    void resetMonitorBuffer() noexcept;

private:
    void audioDeviceIOCallbackWithContext(const float* const* input, int inputChannels,
                                          float* const* output, int outputChannels, int frames,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void updateDeviceTopology();

    juce::AudioDeviceManager deviceManager;
    LiveMidi midi;
    Sequencer sequencer;
    AudioRecorder recorder;
    double sampleRate { 44100.0 };
    std::atomic<PlaybackTrackingMode> trackingMode { PlaybackTrackingMode::hybrid };
    std::atomic<int> cachedInputLatency { 0 };
    std::atomic<int> cachedOutputLatency { 0 };
    std::atomic<int> cachedBufferSize { 0 };
    std::atomic<double> cachedSampleRate { 44100.0 };
    std::atomic<int> cachedRtlSamples { 0 };
    std::atomic<bool> cachedDriverReported { false };
    MonitorRingBuffer monitorRing;
};
}
