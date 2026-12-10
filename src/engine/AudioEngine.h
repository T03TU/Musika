#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "Sequencer.h"
#include "LiveMidi.h"

namespace musika::engine
{
class AudioEngine : private juce::AudioIODeviceCallback
{
public:
    ~AudioEngine() override;
    void initialise();
    void shutdown();
    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }
    Sequencer& getSequencer() noexcept { return sequencer; }
    LiveMidi& getLiveMidi() noexcept { return midi; }

private:
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    juce::AudioDeviceManager deviceManager;
    LiveMidi midi;
    Sequencer sequencer;
    double sampleRate { 44100.0 };
};
}
