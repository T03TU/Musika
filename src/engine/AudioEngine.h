// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "AudioRecorder.h"
#include "Sequencer.h"
#include "LiveMidi.h"
#include <atomic>
#include <cstdint>
#include <vector>

namespace musika::engine
{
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
};
}
