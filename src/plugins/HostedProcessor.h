// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "PluginManager.h"
#include "EffectDSP.h"
#include "../hexion/Engine.h"
#include "../octaform/Engine.h"
#include "../kinetik/Engine.h"
#include "../engine/Project.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace musika::plugins
{
class HostedProcessor final : private juce::AudioPlayHead
{
public:
    struct LastTweaked
    {
        int paramIndex { -1 };
        float value { 0.0f };
        std::uint64_t seq { 0 };
    };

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

    LastTweaked getLastTweaked() const noexcept
    {
        const auto seq = lastTweakedSeq.load(std::memory_order_acquire);
        return { lastTweakedParam.load(std::memory_order_relaxed),
                 lastTweakedVal.load(std::memory_order_relaxed),
                 seq };
    }
    int cachedParameterCount() const noexcept { return static_cast<int>(cachedParams.size()); }
    juce::AudioProcessorParameter* cachedParameter(int index) const noexcept
    {
        return (index >= 0 && static_cast<std::size_t>(index) < cachedParams.size())
            ? cachedParams[static_cast<std::size_t>(index)]
            : nullptr;
    }
    void setAutomatedParameter(int paramIndex, float normalizedValue) noexcept;

    bool beginMidi(bool panic, bool gateTail = false);
    void resetDsp() noexcept;
    bool needsVstDrain() const noexcept { return instance != nullptr && vstDrainBlocksLeft > 0; }
    bool isVstTailGated() const noexcept { return instance != nullptr && vstTailGated; }
    void note(int pitch, float velocity, int frame, std::uint32_t id = 0, float pan = 0,
              double elapsedBeats = 0, int midiChannel = 1,
              float modX = 0.5f, float modY = 0.5f, float release = 0.5f,
              float finePitchSemi = 0.0f, bool isPortamento = false, float portaFromPitch = 60.0f);
    void slide(int pitch, float finePitchSemi, float pan, float modX, float modY,
               std::uint8_t colorGroup, double durationSec, int frame = 0);
    void pitchBend(int midiChannel, float semitones, int frame = 0);
    bool hasHexionTail() const noexcept { return hexionActive.load(std::memory_order_relaxed); }
    bool hasOctaformTail() const noexcept { return octaformActive.load(std::memory_order_relaxed); }
    std::size_t copyOctaformScope(float* left, float* right, std::size_t maxFrames) const noexcept;
    const octaform::EngineTelemetry* octaformTelemetry() const noexcept;
    bool hasKinetikTail() const noexcept { return kinetikActive.load(std::memory_order_relaxed); }
    std::size_t copyKinetikScope(float* left, float* right, std::size_t maxFrames) const noexcept;
    const kinetik::EngineTelemetry* kinetikTelemetry() const noexcept;
    std::shared_ptr<const kinetik::PadAudioSet> kinetikAudioSet() const noexcept;
    void setKinetikAudioSet(std::shared_ptr<const kinetik::PadAudioSet> audioSet) noexcept;
    void reloadKinetikAudioSet(const kinetik::Patch& patch, double rate, bool sync);
    void syncKinetikAudioSet(const kinetik::Patch& patch, double rate, bool sync = false);
    void process(float* left, float* right, int frames, double rate, double bpm, double beat,
                 bool playing, const engine::ProcessorSlot&, bool instrument = false, DetectorInput = {}) noexcept;

private:
    explicit HostedProcessor(engine::ProcessorKind kind);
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
    struct OctaformRuntime
    {
        octaform::Engine synth;
        std::array<octaform::NoteEvent, octaform::maxNoteEventsPerBlock> queue;
        std::size_t count {};
        bool panic {};
    };
    std::unique_ptr<OctaformRuntime> octaformInstrument;
    struct KinetikRuntime
    {
        kinetik::Engine synth;
        std::array<kinetik::NoteEvent, kinetik::maxNoteEventsPerBlock> queue;
        std::size_t count {};
        bool panic {};
        std::shared_ptr<const kinetik::Patch> initialPatch;
        std::atomic<std::uint64_t> reloadGen { 0 };
        std::atomic<std::uint64_t> requestedAudioSig { 0 };
        std::atomic<std::uint64_t> loadedAudioSig { 0 };
        std::mutex loaderMutex;
        std::jthread asyncLoader;
    };
    std::unique_ptr<KinetikRuntime> kinetikInstrument;
    std::atomic<bool> hexionActive {}, octaformActive {}, kinetikActive {}, reprepareMidi {};
    std::unique_ptr<juce::AudioPluginInstance> instance;
    class ParameterListener;
    std::unique_ptr<ParameterListener> paramListener;
    std::vector<juce::AudioProcessorParameter*> cachedParams;
    std::atomic<int> lastTweakedParam { -1 };
    std::atomic<float> lastTweakedVal { 0.0f };
    std::atomic<std::uint64_t> lastTweakedSeq { 0 };
    std::atomic<bool> applyingAutomation { false };
    juce::CriticalSection configuration;
    std::atomic<int> nonVstState { 0 };
    std::atomic<bool> pendingReset { false };
    std::atomic<double> preparedRateAtomic { 0.0 };
    double preparedRate {};
    bool offlineInstance {};
    PositionInfo position;
    juce::MidiBuffer midi;
    unsigned midiEvents {};
    bool recoverMidi {};
    bool vstTailGated {};
    int vstGateUntilFrame { -1 };
    int vstDrainBlocksLeft {};
    int vstSilentBlocks {};
    std::array<std::array<float, blockSize>, 2> samples {};
};
}
