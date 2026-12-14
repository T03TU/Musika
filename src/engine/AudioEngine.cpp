// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "AudioEngine.h"
#include <algorithm>

namespace musika::engine
{
namespace
{
int computeRtlSamples(PlaybackTrackingMode mode, int inLat, int outLat, int bufSize) noexcept
{
    switch (mode)
    {
        case PlaybackTrackingMode::driver:
            return inLat + outLat;
        case PlaybackTrackingMode::hybrid:
            return (inLat + outLat > 0) ? (inLat + outLat) : (2 * bufSize);
        case PlaybackTrackingMode::mixer:
            return 2 * bufSize;
    }
    return 2 * bufSize;
}
}

AudioEngine::~AudioEngine()
{
    shutdown();
}

void AudioEngine::initialise(const juce::XmlElement* savedAudioDeviceXml)
{
    midi.setAudioAvailable(false);
    loadDeviceState(savedAudioDeviceXml);
    deviceManager.addChangeListener(this);
    deviceManager.addAudioCallback(this);
    updateDeviceTopology();
}

void AudioEngine::loadDeviceState(const juce::XmlElement* savedAudioDeviceXml)
{
    const auto error = deviceManager.initialise(2, 2, savedAudioDeviceXml, true);
    if (error.isNotEmpty() || deviceManager.getCurrentAudioDevice() == nullptr)
        deviceManager.initialiseWithDefaultDevices(0, 2);
    updateDeviceTopology();
}

void AudioEngine::shutdown()
{
    sequencer.stop();
    sequencer.endAudioRecording();
    recorder.stopSession({});
    midi.setAudioAvailable(false);
    midi.reset();
    deviceManager.removeChangeListener(this);
    deviceManager.removeAudioCallback(this);
    deviceManager.closeAudioDevice();
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    sampleRate = device != nullptr ? device->getCurrentSampleRate() : 44100.0;
    midi.setAudioAvailable(true);
    updateDeviceTopology();
}

void AudioEngine::audioDeviceStopped()
{
    midi.setAudioAvailable(false);
    sequencer.stop();
}

void AudioEngine::changeListenerCallback(juce::ChangeBroadcaster*)
{
    updateDeviceTopology();
}

void AudioEngine::updateDeviceTopology()
{
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
    {
        sequencer.setInputChannelMap(false, 0);
        cachedInputLatency.store(0, std::memory_order_relaxed);
        cachedOutputLatency.store(0, std::memory_order_relaxed);
        cachedBufferSize.store(0, std::memory_order_relaxed);
        cachedSampleRate.store(44100.0, std::memory_order_relaxed);
        cachedRtlSamples.store(0, std::memory_order_relaxed);
        cachedDriverReported.store(false, std::memory_order_relaxed);
        sequencer.setLatencyState(trackingMode.load(std::memory_order_relaxed), 0);
        return;
    }

    std::uint64_t mask = 0;
    const auto activeInputs = device->getActiveInputChannels();
    const int maxBits = std::min(activeInputs.getHighestBit() + 1, maxInputChannels);
    for (int ch = 0; ch < maxBits; ++ch)
        if (activeInputs[ch])
            mask |= (std::uint64_t { 1 } << ch);
    sequencer.setInputChannelMap(mask != 0, mask);

    const int inLat = std::max(0, device->getInputLatencyInSamples());
    const int outLat = std::max(0, device->getOutputLatencyInSamples());
    const int bufSize = std::max(0, device->getCurrentBufferSizeSamples());
    const double sr = device->getCurrentSampleRate();
    const bool driverReported = (inLat > 0 || outLat > 0);
    const auto mode = trackingMode.load(std::memory_order_relaxed);
    const int rtl = computeRtlSamples(mode, inLat, outLat, bufSize);

    cachedInputLatency.store(inLat, std::memory_order_relaxed);
    cachedOutputLatency.store(outLat, std::memory_order_relaxed);
    cachedBufferSize.store(bufSize, std::memory_order_relaxed);
    cachedSampleRate.store(sr, std::memory_order_relaxed);
    cachedRtlSamples.store(rtl, std::memory_order_relaxed);
    cachedDriverReported.store(driverReported, std::memory_order_relaxed);
    sequencer.setLatencyState(mode, rtl);
}

std::vector<AudioInputChannelInfo> AudioEngine::getAvailableInputChannels() const
{
    std::vector<AudioInputChannelInfo> result;
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
        return result;

    const auto names = device->getInputChannelNames();
    const auto active = device->getActiveInputChannels();
    const int count = std::min(names.size(), maxInputChannels);
    result.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        result.push_back({ i, names[i], active[i] });
    return result;
}

AudioLatencyInfo AudioEngine::getLatencyInfo() const noexcept
{
    return {
        cachedInputLatency.load(std::memory_order_relaxed),
        cachedOutputLatency.load(std::memory_order_relaxed),
        cachedBufferSize.load(std::memory_order_relaxed),
        cachedSampleRate.load(std::memory_order_relaxed),
        cachedRtlSamples.load(std::memory_order_relaxed),
        cachedDriverReported.load(std::memory_order_relaxed)
    };
}

void AudioEngine::setPlaybackTrackingMode(PlaybackTrackingMode mode) noexcept
{
    trackingMode.store(mode, std::memory_order_relaxed);
    const int inLat = cachedInputLatency.load(std::memory_order_relaxed);
    const int outLat = cachedOutputLatency.load(std::memory_order_relaxed);
    const int bufSize = cachedBufferSize.load(std::memory_order_relaxed);
    const int rtl = computeRtlSamples(mode, inLat, outLat, bufSize);
    cachedRtlSamples.store(rtl, std::memory_order_relaxed);
    sequencer.setLatencyState(mode, rtl);
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* input, int inputChannels,
                                                   float* const* output, int outputChannels,
                                                   int frames, const juce::AudioIODeviceCallbackContext&)
{
    sequencer.render(output, outputChannels, frames, sampleRate, &midi, input, inputChannels);
}
}
