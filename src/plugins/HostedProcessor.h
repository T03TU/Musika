#pragma once

#include "PluginManager.h"
#include "../engine/Project.h"
#include <array>

namespace musika::plugins
{
class HostedProcessor final : private juce::AudioPlayHead
{
public:
    static constexpr int blockSize = 256;
    static std::shared_ptr<HostedProcessor> create(const engine::ProcessorSlot&, PluginManager*,
                                                   double rate, bool offline, juce::String& error);
    ~HostedProcessor() override;
    void prepare(double rate);
    juce::String saveState();
    void restoreState(const juce::String&);
    bool isOffline() const noexcept { return offlineInstance; }
    juce::AudioPluginInstance* plugin() const noexcept { return instance.get(); }

    void beginMidi(bool panic);
    void note(int pitch, float velocity, int frame);
    void process(float* left, float* right, int frames, double rate, double bpm, double beat,
                 bool playing, float amount, float mix) noexcept;

private:
    explicit HostedProcessor(engine::ProcessorKind kind) : kind(kind) {}
    juce::Optional<PositionInfo> getPosition() const override { return position; }

    engine::ProcessorKind kind;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::CriticalSection configuration;
    double preparedRate {};
    bool offlineInstance {};
    PositionInfo position;
    juce::MidiBuffer midi;
    unsigned midiEvents {};
    bool recoverMidi {};
    juce::Reverb reverb;
    std::array<float, 2> filtered {};
    float envelope {};
    juce::AudioBuffer<float> delay;
    int delayWrite {};
    std::array<std::array<float, blockSize>, 2> samples {};
};
}
