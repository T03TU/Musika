#include "AudioEngine.h"

namespace musika::engine
{
AudioEngine::~AudioEngine()
{
    shutdown();
}

void AudioEngine::initialise()
{
    deviceManager.initialiseWithDefaultDevices(0, 2);
    deviceManager.addAudioCallback(this);
}

void AudioEngine::shutdown()
{
    deviceManager.removeAudioCallback(this);
    deviceManager.closeAudioDevice();
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    sampleRate = device->getCurrentSampleRate();
}

void AudioEngine::audioDeviceStopped()
{
    sequencer.stop();
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* output,
                                                   int channels, int frames, const juce::AudioIODeviceCallbackContext&)
{
    sequencer.render(output, channels, frames, sampleRate);
}
}
