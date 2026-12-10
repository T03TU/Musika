#pragma once

#include "PluginManager.h"
#include "EffectDSP.h"
#include "../hexion/Engine.h"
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
    float gainReduction() const noexcept { return builtIn ? builtIn->gainReduction() : 0.0f; }

    bool beginMidi(bool panic);
    void note(int pitch, float velocity, int frame, std::uint32_t id = 0, float pan = 0, double elapsedBeats = 0);
    bool hasHexionTail() const noexcept { return hexionActive.load(std::memory_order_relaxed); }
    void process(float* left, float* right, int frames, double rate, double bpm, double beat,
                 bool playing, const engine::ProcessorSlot&, bool instrument = false, DetectorInput = {}) noexcept;

private:
    explicit HostedProcessor(engine::ProcessorKind kind)
    {
        if (!engine::effectParameters(kind).empty())
            builtIn = std::make_unique<EffectDSP>(kind);
    }
    juce::Optional<PositionInfo> getPosition() const override { return position; }

    std::unique_ptr<EffectDSP> builtIn;
    struct HexionRuntime
    {
        hexion::Engine synth;
        std::array<hexion::NoteEvent, 4096> queue;
        std::size_t count {};
        bool panic {};
    };
    std::unique_ptr<HexionRuntime> hexionInstrument;
    std::atomic<bool> hexionActive {}, reprepareMidi {};
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::CriticalSection configuration;
    double preparedRate {};
    bool offlineInstance {};
    PositionInfo position;
    juce::MidiBuffer midi;
    unsigned midiEvents {};
    bool recoverMidi {};
    std::array<std::array<float, blockSize>, 2> samples {};
};
}
