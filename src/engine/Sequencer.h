// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Project.h"
#include "LiveMidi.h"
#include "Metronome.h"
#include <atomic>
#include <bitset>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>

namespace musika::plugins { class HostedProcessor; }

namespace musika::engine
{
struct AudioRecorderSession;

struct AutomationTelemetry
{
    double raw {};
    double lfo {};
    double combined {};
    double scaled {};
    bool active {};
};

enum class PlaybackTrackingMode : std::uint8_t
{
    driver = 0,
    hybrid = 1,
    mixer = 2
};

using SoloTracks = std::bitset<maxBusCount>;

struct StereoPeak
{
    float left {}, right {};
};

struct PlaybackEvent
{
    double beat {};
    std::size_t channel {};
    int pitch { 60 };
    float velocity { 1.0f };
    double duration {};
    float pan {};
    std::uint8_t colorGroup { 0 };
    float release { 0.5f };
    float modX { 0.5f };
    float modY { 0.5f };
    float finePitchSemi { 0.0f };
    std::uint16_t flags { 0 };
    bool isRackStep { false };

    [[nodiscard]] constexpr bool isSlide() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::slide)) != 0;
    }
    [[nodiscard]] constexpr bool isPortamento() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::portamento)) != 0;
    }
    [[nodiscard]] constexpr bool isMuted() const noexcept
    {
        return (flags & static_cast<std::uint16_t>(NoteFlags::muted)) != 0;
    }
};

struct PlaybackChannel
{
    int id {};
    std::shared_ptr<const Sample> sample;
    MixSettings mix;
    int destination {};
    ProcessorSlot instrument;
    SamplerSettings sampler;
};

struct PlaybackPatternClip
{
    double start {};
    double end {};
    std::size_t pattern {};
    int lane { -1 };
};

struct PlaybackAudioClip
{
    Clip clip;
    std::shared_ptr<StreamSource> stream;
    double start {};
    double end {};
    std::shared_ptr<const Sample> samplerSample;
    SamplerSettings sampler {};
    MixSettings samplerMix { 1.0f, 0.0f, false };
    bool hasSampler { false };
    int samplerChannelIdx { -1 };
    double sourceAssetFrames { 0.0 };
    double sourceAssetRate { 0.0 };
    int lane { -1 };
};

struct PlaybackSnapshot
{
    struct ResolvedAutomationTarget
    {
        AutomationDomain domain {};
        int objectId {};
        int slotIndex { -1 };
        int paramIndex {};
        int auxIndex { -1 };

        double minValue { 0.0 };
        double maxValue { 1.0 };
        bool logarithmic { false };
        bool discrete { false };

        int channelIdx { -1 };
        int busIdx { -1 };
        int sendIdx { -1 };
        int audibleSendIdx { -1 };
        int effectIdx { -1 };
        int audioClipIdx { -1 };
        int hexionScratchIdx { -1 };
        plugins::HostedProcessor* vstRuntime { nullptr };
        int trackedSlotIdx { -1 };
        bool resolved { false };
    };

    struct PlaybackAutomationLink
    {
        ResolvedAutomationTarget target;
        AutomationFormulaBytecode formula;
        float smoothingMs { 10.0f };
    };

    struct PlaybackAutomationChannel
    {
        int channelId {};
        std::size_t channelIndex {};
        bool muted { false };
        AutomationClipData data;
        std::vector<PlaybackAutomationLink> links;
    };

    struct PlaybackAutomationClip
    {
        int clipId {};
        std::size_t autoChannelIdx {};
        double startBeat {};
        double endBeat {};
        Tick sourceStartTicks {};
        Tick lengthTicks {};
        int lane { -1 };
    };

    struct PlaybackInitializedControl
    {
        ResolvedAutomationTarget target;
        double normalizedValue {};
    };

    struct HexionScratch
    {
        std::shared_ptr<const hexion::Patch> baseline;
        std::shared_ptr<hexion::Patch> working;
        std::uint64_t baseRevision {};
        float volume { 1.0f };
        float pan { 0.0f };
        float pitchSemi { 0.0f };
        float lastChorusWet { -1.0f };
        std::array<float, 3> lastDelayWet { -1.0f, -1.0f, -1.0f };
        std::array<float, 3> lastDelayFb { -1.0f, -1.0f, -1.0f };
        float lastRoomWet { -1.0f };
    };

    struct TrackedTargetKey
    {
        AutomationDomain domain {};
        int objectId {};
        int slotIndex { -1 };
        int paramIndex {};
        int auxIndex { -1 };

        bool operator==(const TrackedTargetKey&) const = default;
    };

    struct CachedPatternEvents
    {
        Pattern source;
        std::shared_ptr<const std::vector<PlaybackEvent>> events;
    };
    using PatternEventCache = std::unordered_map<int, CachedPatternEvents>;

    PlaybackSnapshot(const Project& project, int activePatternId, SoloTracks solo, std::uint64_t mixerGeneration,
                     PatternEventCache* cache = nullptr);

    double bpm;
    double patternEnd {};
    double songEnd {};
    double maxPatternBeats { 4.0 };
    double longestVoiceBeats {};
    std::shared_ptr<const std::vector<PlaybackEvent>> patternEvents;
    std::vector<std::shared_ptr<const std::vector<PlaybackEvent>>> songPatterns;
    std::vector<PlaybackPatternClip> patternClips;
    std::vector<PlaybackAudioClip> audioClips;
    std::vector<PlaybackChannel> channels;
    std::vector<Bus> buses;
    std::vector<int> busOrder;
    std::array<std::vector<Send>, maxBusCount> audibleSends;
    SoloTracks directInputs, activeBuses, hasInternalInput;
    std::uint64_t mixerGeneration;

    // Pre-allocated automation & working scratch state (no audio-thread allocations)
    double workingBpm {};
    std::vector<PlaybackChannel> workingChannels;
    std::vector<Bus> workingBuses;
    std::array<std::vector<Send>, maxBusCount> workingAudibleSends;
    std::vector<MixSettings> baselineAudioClipMix;
    std::vector<MixSettings> workingAudioClipMix;
    std::vector<HexionScratch> workingHexion;
    std::vector<int> channelToHexionIdx;
    std::vector<int> channelToAutoIdx;
    std::vector<PlaybackAutomationChannel> automationChannels;
    std::vector<PlaybackAutomationClip> automationClips;
    std::vector<PlaybackInitializedControl> initializedControls;
    std::vector<TrackedTargetKey> trackedTargets;
    std::vector<ResolvedAutomationTarget> resolvedTrackedTargets;
    std::vector<std::size_t> automatedChannelIndices;
    std::vector<std::size_t> automatedBusIndices;
    std::vector<std::size_t> automatedAudioClipIndices;
    bool hasBpmAutomation { false };
    bool hasPatternModeAutoNotes { false };
    bool hasSongModeAutoNotes { false };
    bool hasAutomation { false };
};

class Sequencer
{
public:
    static constexpr std::size_t maxTrackedAutomationTargets = 512;

    Sequencer();
    ~Sequencer();
    void publish(const Project& project, int activePatternId, SoloTracks solo = {}, std::uint64_t mixerGeneration = 0);
    void collectRetired();
    void togglePlay() noexcept;
    void stop() noexcept;
    void resetToStartOfProject() noexcept;
    void seek(double beat) noexcept;
    void seek(double beat, bool song) noexcept;
    void setSongMode(bool song) noexcept;
    double startPosition(bool song) const noexcept;
    void setLiveBusMix(int busIndex, float gain, float pan, bool muted, float stereoWidth) noexcept;
    void setLiveChannelMix(int channelIndex, float gain, float pan, bool muted) noexcept;
    void clearLiveMixOverrides() noexcept;
    void setOutputGain(float gain) noexcept;
    void setMetronomeSettings(const MetronomeSettings& settings) noexcept;
    MetronomeSettings getMetronomeSettings() const noexcept;
    void setTempoNudge(double factor) noexcept;
    void triggerMetronomeAudition(bool downbeat) noexcept;
    void syncMetronomePhase() noexcept;
    void setRenderMode(bool offline) noexcept;
    void setLoopEnabled(bool enabled) noexcept;
    bool isLoopEnabled() const noexcept;
    void setLoopRange(double startBeat, double endBeat) noexcept;
    void clearLoopRange() noexcept;
    std::optional<std::pair<double, double>> getLoopRange() const noexcept;
    void setRecordingArmed(bool armed) noexcept;
    void setInputChannelMap(bool enabled, std::uint64_t mask) noexcept;
    void setLatencyState(PlaybackTrackingMode mode, int rtlSamples) noexcept;
    void beginAudioRecording(AudioRecorderSession* session) noexcept;
    void endAudioRecording() noexcept;
    bool isInPrecount() const noexcept { return inPrecount.load(std::memory_order_acquire); }
    double precountRemainingBeats() const noexcept { return precountRemaining.load(std::memory_order_acquire); }
    void render(float* const* output, int channels, int frames, double sampleRate, LiveMidi* live = nullptr,
                const float* const* input = nullptr, int inputChannels = 0) noexcept;

    bool isPlaying() const noexcept { return (command.load() & playingBit) != 0; }
    bool isSongMode() const noexcept { return (command.load() & songBit) != 0; }
    double position() const noexcept { return displayBeat.load(); }
    float meter(int bus) const noexcept;
    StereoPeak stereoMeter(int bus) const noexcept;
    StereoPeak extStereoMeter(int bus) const noexcept;
    float channelMeter(int channel) const noexcept;
    float laneMeter(int lane) const noexcept;
    unsigned underrunCount() const noexcept { return underruns.load(std::memory_order_relaxed); }
    AutomationTelemetry getAutomationTelemetry(int channelId) const noexcept;
    std::optional<double> getAutomatedTargetValue(const AutomationTarget& target) const noexcept;
    std::uint64_t automationChangeGeneration() const noexcept
    {
        return automationUiGeneration.load(std::memory_order_acquire);
    }

private:
    struct Voice
    {
        const Sample* sample {};
        std::size_t channel {};
        double position {};
        double increment {};
        double baseIncrement {};
        double remainingBeats {};
        float leftGain {}, rightGain {};
        bool loop {};
        bool pingPong {};
        bool isTone {};
        bool isSampler {};
        bool released {};
        double startFrame {};
        double endFrame {};
        double loopStartFrame {};
        double loopEndFrame {};
        int direction { 1 };
        DeclickMode declickMode { DeclickMode::outOnlyNoBleeding };
        int cutGroup {};
        int cutByGroup {};
        float chokeFade { 1.0f };
        float chokeStep {};
        double elapsedSamples {};
        double releaseElapsedSamples {};
        double sampleRate { 44100.0 };
        double noteOnPitchRatio { 1.0 };
        int notePitch { 60 };
        std::uint8_t colorGroup { 0 };
        float finePitchSemi { 0.0f };
        float currentPitchSemi { 60.0f };
        float currentPan { 0.0f };
        float currentModX { 0.5f };
        float currentModY { 0.5f };
        float noteRelease { 0.5f };
        bool slideActive { false };
        float slideStartPitch { 60.0f };
        float slideTargetPitch { 60.0f };
        float slideStartPan { 0.0f };
        float slideTargetPan { 0.0f };
        float slideStartModX { 0.5f };
        float slideTargetModX { 0.5f };
        float slideStartModY { 0.5f };
        float slideTargetModY { 0.5f };
        double slideElapsedSamples { 0.0 };
        double slideTotalSamples { 1.0 };
        std::array<double, 2> svfIc1 {}, svfIc2 {};
        int lane { -1 };
    };
    struct MidiVoice
    {
        std::size_t channel {};
        int pitch {};
        double remaining {};
        std::uint32_t token {};
        float velocity {}, pan {};
        double duration {};
        std::uint8_t colorGroup { 0 };
    };
    struct LiveVoice
    {
        LiveMidiEvent note;
        Voice sample;
        std::size_t channel {};
        double releaseSeconds {};
        double auditionRemainingSeconds {};
        std::uint32_t token {};
    };
    struct MetronomeVoice
    {
        const Sample* sample {};
        double position {};
        double increment {};
        float gain {};
        bool active {};
    };
    struct EffectiveLoop
    {
        double start {};
        double end {};
        bool active { false };
        bool ranged { false };
    };
    struct MixBlock;

    EffectiveLoop resolveLoopBounds(bool song, double fullEnd, bool isRender, bool recActive) const noexcept;
    void trigger(const PlaybackEvent&, double sampleRate, double elapsedBeats = 0.0, int frame = 0,
                 int songLane = -1) noexcept;
    bool initSamplerVoice(Voice& out, std::size_t channelIndex, const PlaybackChannel& ch,
                          int pitch, float velocity, float notePan, double durationBeats,
                          double elapsedBeats, double sampleRate, float startOffsetOverride,
                          double hostBpm) noexcept;
    double computeSamplerIncrement(const Voice& voice, const PlaybackChannel& ch,
                                   double hostSampleRate, double hostBpm) const noexcept;
    void applySamplerChoke(std::size_t channelIndex, int cutGroup, int maxPolyphony, double sampleRate) noexcept;
    void triggerMetronomeVoice(const Sample& sample, double sampleRate, bool downbeat) noexcept;
    void handleLive(const LiveMidiEvent&, double sampleRate) noexcept;
    void releaseLive(LiveVoice&) noexcept;
    void evaluateAutomationSubBlock(int count, double sampleRate, bool song, bool playing,
                                    bool inPrecountState, double nudge) noexcept;
    void syncAutomationSnapshotAtomics(const PlaybackSnapshot* previous = nullptr) noexcept;
    void recountLiveVoices() noexcept;
    void recountAutomationVoices() noexcept;
    void resetPlaybackState(double targetBeat, double metroBeatStep) noexcept;
    std::uint32_t nextHexionNote() noexcept;

    static constexpr unsigned playingBit = 1;
    static constexpr unsigned songBit = 2;
    static constexpr unsigned resetIncrement = 4;

    std::atomic<PlaybackSnapshot*> pending {};
    std::atomic<PlaybackSnapshot*> retired {};
    PlaybackSnapshot* current {};
    std::atomic<unsigned> command {};
    unsigned lastCommand {};
    std::atomic<double> seekBeat {};
    std::atomic<double> displayBeat {};
    std::atomic<double> songStartBeat { 0.0 };
    std::atomic<double> patternStartBeat { 0.0 };
    std::atomic<float> outputGain { 1.0f };
    juce::SmoothedValue<float> smoothedOutputGain { 1.0f };
    std::atomic<unsigned> underruns {};
    struct Meter { std::atomic<float> left {}, right {}; };
    std::array<Meter, maxBusCount> meters {};
    std::array<Meter, maxBusCount> extMeters {};
    std::array<std::atomic<float>, maxChannels> channelMeters {};
    std::array<std::atomic<float>, maxLanes> laneMeters {};
    std::atomic<bool> inputMapEnabled { false };
    std::atomic<std::uint64_t> activeInputMask { 0 };
    std::atomic<PlaybackTrackingMode> latencyTrackingMode { PlaybackTrackingMode::hybrid };
    std::atomic<int> latencyRtlSamples { 0 };
    std::atomic<AudioRecorderSession*> activeRecSession { nullptr };
    std::atomic<bool> audioRendering { false };
    std::unique_ptr<MixBlock> clipMix;
    std::size_t activeVoices {}, nextVoice {};
    double beat {};
    double beatRemainder {};
    double previousFrameBeat { -1.0 };
    double previousSampleRate {};
    bool restoreVoices {}, panicMidi { true }, resetEffects { true }, wasPlaying {};
    std::size_t midiVoiceCount {};
    std::uint32_t hexionNoteSerial { 128 };
    double liveTailSeconds {};
    unsigned recordingTake {};
    double recordingLoopOffset {}, recordingStart {};

    MetronomeBank metronomeBank;
    std::atomic<bool> metroEnabled { false };
    std::atomic<int> metroPrecountBars { 0 };
    std::atomic<bool> metroPrecountOnPlay { false };
    std::atomic<int> metroPreset { static_cast<int>(MetronomePreset::tick) };
    std::atomic<float> metroGainDb { 0.0f };
    std::atomic<int> metroPreviewBus { 0 };
    std::atomic<std::uint32_t> metroTimeSig { (4u << 16) | 4u };
    std::atomic<double> tempoNudge { 1.0 };
    std::atomic<bool> renderMode { false };
    std::atomic<bool> loopEnabled { true };
    std::atomic<bool> loopRangeActive { false };
    std::atomic<double> loopStartBeat { 0.0 };
    std::atomic<double> loopEndBeat { 0.0 };
    std::atomic<std::uint32_t> loopRangeSeq { 0 }; // seqlock: odd=writing, even=stable
    std::atomic<bool> recordingArmed { false };
    std::atomic<std::uint32_t> auditionDownbeatPending { 0 };
    std::atomic<std::uint32_t> auditionOffbeatPending { 0 };
    std::atomic<std::uint32_t> syncPhaseSerial { 0 };
    std::atomic<bool> inPrecount { false };
    std::atomic<double> precountRemaining { 0.0 };

    std::array<MetronomeVoice, 8> metronomeVoices {};
    std::size_t nextMetronomeVoice {};
    std::uint32_t lastSyncPhaseSerial {};
    double syncPhaseOffset {};
    std::int64_t metroLastBeatIndex { -1 };
    double precountBeatsLeft {};
    double precountElapsed {};
    double precountNextClickBeat {};
    int precountSubBeat {};
    bool wasMetroEnabled {};

    struct AtomicAutomationTelemetry
    {
        std::atomic<int> channelId { 0 };
        std::atomic<double> raw { 0.0 };
        std::atomic<double> lfo { 0.0 };
        std::atomic<double> combined { 0.0 };
        std::atomic<double> scaled { 0.0 };
        std::atomic<bool> active { false };
    };
    struct AtomicAutomatedTarget
    {
        std::atomic<bool> valid { false };
        std::atomic<int> domain { 0 };
        std::atomic<int> objectId { 0 };
        std::atomic<int> slotIndex { -1 };
        std::atomic<int> paramIndex { 0 };
        std::atomic<int> auxIndex { -1 };
        std::atomic<double> normalizedValue { 0.0 };
        std::atomic<bool> active { false };
    };
    std::array<AtomicAutomationTelemetry, maxChannels> automationTelemetry {};
    std::array<AtomicAutomatedTarget, maxTrackedAutomationTargets> automatedTargets {};

    struct AtomicBusMix
    {
        std::atomic<bool> active { false };
        std::atomic<float> gain { 1.0f };
        std::atomic<float> pan { 0.0f };
        std::atomic<bool> muted { false };
        std::atomic<float> stereoWidth { 1.0f };
    };
    struct AtomicChannelMix
    {
        std::atomic<bool> active { false };
        std::atomic<float> gain { 0.8f };
        std::atomic<float> pan { 0.0f };
        std::atomic<bool> muted { false };
    };
    std::array<AtomicBusMix, maxBusCount> liveBusMix {};
    std::array<AtomicChannelMix, maxChannels> liveChannelMix {};
    std::atomic<bool> hasLiveMixOverride { false };
    std::atomic<std::size_t> activeAutomatedTargetCount { 0 };
    std::atomic<std::uint64_t> automationUiGeneration { 0 };
    PlaybackSnapshot::PatternEventCache patternEventCache;
};
}
