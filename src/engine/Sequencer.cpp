#include "Sequencer.h"
#include "AudioRecorder.h"
#include "SamplerStretch.h"
#include "StreamSource.h"
#include "../plugins/HostedProcessor.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <thread>

namespace musika::engine
{
namespace
{
constexpr double epsilon = 1.0e-9;
constexpr int blockFrames = plugins::HostedProcessor::blockSize;

void appendEvents(std::vector<PlaybackEvent>& events, const Pattern& pattern, double start)
{
    const auto& channels = pattern.getChannels();
    for (std::size_t index = 0; index < channels.size(); ++index)
    {
        const auto& channel = channels[index];
        for (int step = 0; step < pattern.stepCount(); ++step)
            if (channel.steps[static_cast<std::size_t>(step)])
                events.push_back({ start + toBeats(step * ticksPerStep), index, legacyStepPitch });

        for (const auto& note : channel.notes)
            events.push_back({ start + toBeats(note.start), index, note.noteNumber,
                               note.velocity, toBeats(note.duration), note.pan });
    }
}

struct Stereo
{
    float left;
    float right;

    void add(const Stereo& source, float gain = 1.0f) noexcept
    {
        left += source.left * gain;
        right += source.right * gain;
    }

    void apply(const MixSettings& mix, bool circularPan = false) noexcept
    {
        const float gain = mix.muted ? 0.0f : mix.gain;
        if (circularPan)
        {
            const float angle = (std::clamp(mix.pan, -1.0f, 1.0f) + 1.0f) * (std::numbers::pi_v<float> / 4.0f);
            left *= gain * std::max(0.0f, std::cos(angle));
            right *= gain * std::sin(angle);
        }
        else
        {
            left *= gain * (1.0f - std::max(0.0f, mix.pan));
            right *= gain * (1.0f + std::min(0.0f, mix.pan));
        }
    }

};

float evalDahdsr(const DahdsrEnvelope& env, double elapsedMs, bool released, double releaseMs) noexcept
{
    if (!env.enabled)
        return 1.0f;

    auto sustainLevel = std::clamp(env.sustain, 0.0f, 1.0f);
    auto envelopeAt = [&](double tMs) -> float
    {
        if (tMs < env.delayMs)
            return 0.0f;
        tMs -= env.delayMs;
        if (env.attackMs > 0.0f && tMs < env.attackMs)
            return static_cast<float>(tMs / env.attackMs);
        tMs -= env.attackMs;
        if (tMs < env.holdMs)
            return 1.0f;
        tMs -= env.holdMs;
        if (env.decayMs > 0.0f && tMs < env.decayMs)
        {
            const float frac = static_cast<float>(tMs / env.decayMs);
            return 1.0f - (1.0f - sustainLevel) * frac;
        }
        return sustainLevel;
    };

    const float preRelease = envelopeAt(elapsedMs);
    if (!released)
        return preRelease;
    if (env.releaseMs <= 0.0f)
        return 0.0f;
    const float relFrac = static_cast<float>(std::clamp(releaseMs / env.releaseMs, 0.0, 1.0));
    return preRelease * (1.0f - relFrac);
}

float evalLfo(const ArticulatorLfo& lfo, double elapsedMs, double bpm) noexcept
{
    if (!lfo.enabled || std::abs(lfo.amount) < 1.0e-5f)
        return 0.0f;
    const double freqHz = lfo.tempoSync && bpm > 0.0
        ? (bpm / 60.0) * std::clamp(static_cast<double>(lfo.speedHz) * 0.25, 0.0625, 16.0)
        : std::max(0.05, static_cast<double>(lfo.speedHz));
    const double phase = 2.0 * std::numbers::pi * freqHz * (elapsedMs * 0.001);
    const double attackScale = lfo.attackMs > 0.0f ? std::clamp(elapsedMs / lfo.attackMs, 0.0, 1.0) : 1.0;
    return static_cast<float>(std::sin(phase) * attackScale * lfo.amount);
}

std::pair<double, double> declickWindowsMs(DeclickMode mode) noexcept
{
    switch (mode)
    {
        case DeclickMode::outOnlyNoBleeding:   return { 0.0, 10.0 };
        case DeclickMode::transientNoBleeding: return { 1.5, 10.0 };
        case DeclickMode::transientBleeding:   return { 1.5, 20.0 };
        case DeclickMode::genericBleeding:     return { 20.0, 20.0 };
        case DeclickMode::smoothBleeding:      return { 100.0, 100.0 };
        case DeclickMode::crossfadeBleeding:   return { 200.0, 200.0 };
    }
    return { 0.0, 10.0 };
}

float cosineS(double t) noexcept
{
    const double clamped = std::clamp(t, 0.0, 1.0);
    return static_cast<float>(0.5 * (1.0 - std::cos(std::numbers::pi * clamped)));
}

float declickGain(double elapsedSamples, double remainingSourceFrames, double increment,
                  double sampleRate, double spanFrames, bool loop, DeclickMode mode) noexcept
{
    if (spanFrames <= 4.0 || sampleRate < 1000.0)
        return 1.0f;
    const auto [inMs, outMs] = declickWindowsMs(mode);
    float gain = 1.0f;
    if (inMs > 0.0)
    {
        const double inSamples = inMs * 0.001 * sampleRate;
        if (elapsedSamples < inSamples)
            gain *= cosineS(elapsedSamples / inSamples);
    }
    if (!loop && outMs > 0.0 && increment > 1.0e-9)
    {
        const double remainingOutSamples = remainingSourceFrames / increment;
        const double outSamples = outMs * 0.001 * sampleRate;
        if (remainingOutSamples < outSamples)
            gain *= cosineS(remainingOutSamples / outSamples);
    }
    return gain;
}

float applySvfSample(float input, std::size_t ch, std::array<double, 2>& ic1eq, std::array<double, 2>& ic2eq,
                     SamplerFilterType type, float cutoffNorm, float resonanceNorm, double sampleRate) noexcept
{
    const double fc = 30.0 * std::pow(650.0, std::clamp(static_cast<double>(cutoffNorm), 0.0, 1.0));
    const double g = std::tan(std::numbers::pi * std::min(fc, sampleRate * 0.45) / std::max(1000.0, sampleRate));
    const double k = 2.0 - 1.9 * std::clamp(static_cast<double>(resonanceNorm), 0.0, 1.0);
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;
    const double v0 = input;
    const double v3 = v0 - ic2eq[ch];
    const double v1 = a1 * ic1eq[ch] + a2 * v3;
    const double v2 = ic2eq[ch] + a2 * ic1eq[ch] + a3 * v3;
    ic1eq[ch] = 2.0 * v1 - ic1eq[ch];
    ic2eq[ch] = 2.0 * v2 - ic2eq[ch];
    switch (type)
    {
        case SamplerFilterType::lowPass:  return static_cast<float>(v2);
        case SamplerFilterType::bandPass: return static_cast<float>(v1);
        case SamplerFilterType::highPass: return static_cast<float>(v0 - k * v1 - v2);
    }
    return static_cast<float>(v2);
}

struct TrackEqualizer
{
    struct Section
    {
        Biquad coefficients;
        std::array<double, 2> z1 {}, z2 {};

        float process(float input, std::size_t channel) noexcept
        {
            const auto out = coefficients.b0 * input + z1[channel];
            z1[channel] = coefficients.b1 * input - coefficients.a1 * out + z2[channel];
            z2[channel] = coefficients.b2 * input - coefficients.a2 * out;
            return static_cast<float>(out);
        }
    };

    void process(float* left, float* right, int frames, const std::optional<EffectParameters>& settings, double rate) noexcept
    {
        if (parameters != settings || sampleRate != rate)
        {
            if (!settings || !parameters || sampleRate != rate)
                sections = {};
            parameters = settings;
            sampleRate = rate;
            if (settings)
                for (int band = 0; band < 3; ++band)
                {
                    auto& section = sections[static_cast<std::size_t>(band)];
                    if ((*settings)[eq::frequency(band) + 1] == 0.0f)
                        section = {};
                    else
                        section.coefficients = trackEqualizerBand(*settings, band, rate);
                }
        }
        if (!settings)
            return;
        for (int band = 0; band < 3; ++band)
            if ((*settings)[eq::frequency(band) + 1] != 0.0f)
            {
                auto& section = sections[static_cast<std::size_t>(band)];
                for (int frame = 0; frame < frames; ++frame)
                {
                    left[frame] = section.process(left[frame], 0);
                    right[frame] = section.process(right[frame], 1);
                }
            }
    }

    std::array<Section, 3> sections;
    std::optional<EffectParameters> parameters;
    double sampleRate {};
};

void prepareMixer(PlaybackSnapshot& snapshot, SoloTracks solo)
{
    auto& order = snapshot.busOrder;
    auto& buses = snapshot.buses;
    std::array<SoloTracks, maxBusCount> incoming, routes;
    for (const auto index : order)
    {
        const auto bus = static_cast<std::size_t>(index);
        for (const auto& send : buses[bus].sends)
            if (!send.sidechain)
                incoming[static_cast<std::size_t>(send.destination)].set(bus);
        for (auto& effect : buses[bus].effects)
            if (effect.kind != ProcessorKind::compressor || !hasSidechain(buses, effect.sidechainSource, index))
                effect.sidechainSource = -1;
    }
    solo.reset(0);
    for (auto bus = buses.size(); bus < solo.size(); ++bus)
        solo.reset(bus);

    if (solo.none())
    {
        snapshot.directInputs.set();
        snapshot.activeBuses.set();
    }
    else
    {
        const auto includeInputs = [&](std::size_t bus, SoloTracks& mask)
        {
            mask |= incoming[bus];
            for (const auto index : order)
                if (incoming[bus][static_cast<std::size_t>(index)])
                    routes[static_cast<std::size_t>(index)].set(bus);
        };
        auto upstream = solo;
        auto downstream = solo;
        for (auto it = order.rbegin(); it != order.rend(); ++it)
        {
            const auto bus = static_cast<std::size_t>(*it);
            if (upstream[bus])
                includeInputs(bus, upstream);
        }
        for (const auto index : order)
        {
            const auto bus = static_cast<std::size_t>(index);
            if (downstream[bus])
                for (const auto& send : buses[bus].sends)
                    if (!send.sidechain)
                    {
                        const auto target = static_cast<std::size_t>(send.destination);
                        downstream.set(target);
                        routes[bus].set(target);
                    }
        }

        const auto program = upstream | downstream;
        auto active = program;
        auto direct = upstream;
        for (auto it = order.rbegin(); it != order.rend(); ++it)
        {
            const auto bus = static_cast<std::size_t>(*it);
            if (!active[bus])
                continue;
            // Key-only tracks need their inputs but never open additional sends into the audible mix.
            if (!program[bus])
            {
                direct.set(bus);
                includeInputs(bus, active);
            }
            if (!buses[bus].bypassEffects)
                for (const auto& effect : buses[bus].effects)
                    if (effect.runtime && !effect.bypass && effect.sidechainSource >= 0)
                        active.set(static_cast<std::size_t>(effect.sidechainSource));
        }
        snapshot.directInputs = direct;
        snapshot.activeBuses = active;
    }

    for (const auto index : order)
    {
        const auto bus = static_cast<std::size_t>(index);
        for (const auto& send : buses[bus].sends)
            if (!send.sidechain && (solo.none() || routes[bus][static_cast<std::size_t>(send.destination)]))
                snapshot.audibleSends[bus].push_back(send);
    }
}
}

struct Sequencer::MixBlock
{
    using Plane = std::array<float, blockFrames>;
    struct Cursor
    {
        const PlaybackEvent* next {};
        const PlaybackEvent* end {};
        double offset {};
    };
    struct ClipFilterState
    {
        int clipId {};
        double lastBeat { -10.0 };
        std::array<double, 2> ic1 {}, ic2 {};
    };
    std::array<Plane, maxBusCount> left {}, right {};
    std::array<TrackEqualizer, maxBusCount> equalizers;
    std::array<Cursor, maxClips> patterns;
    std::array<ClipFilterState, maxClips> clipFilters {};
    std::size_t clipFilterCount {};
    std::array<Voice, 128> voices {};
    std::array<MidiVoice, 2048> midiVoices {};
    std::array<LiveVoice, 256> liveVoices {};
    std::array<std::array<unsigned short, 128>, maxChannels> liveMidiCounts {};
    Plane instrumentLeft {}, instrumentRight {};
    Plane metroLeft {}, metroRight {};
    Plane extLeft {}, extRight {};
    Plane clipScratchLeft {}, clipScratchRight {};
};

namespace
{
bool extractExternalInput(const float* const* input, int inputChannels, int offset, int count,
                          bool enabled, std::uint64_t mask, const MixerInputBinding& binding,
                          float* outLeft, float* outRight) noexcept
{
    if (!enabled || input == nullptr || inputChannels <= 0 || !binding.hasExternalInput())
    {
        std::fill_n(outLeft, count, 0.0f);
        std::fill_n(outRight, count, 0.0f);
        return false;
    }

    const auto resolvePacked = [&](int hwChannel) -> const float*
    {
        if (hwChannel < 0 || hwChannel >= maxInputChannels)
            return nullptr;
        const std::uint64_t bit = std::uint64_t { 1 } << hwChannel;
        if ((mask & bit) == 0)
            return nullptr;
        const int packed = std::popcount(mask & (bit - 1));
        return packed < inputChannels ? input[packed] : nullptr;
    };

    const float* srcLeft = resolvePacked(binding.leftChannel);
    if (srcLeft == nullptr)
    {
        std::fill_n(outLeft, count, 0.0f);
        std::fill_n(outRight, count, 0.0f);
        return false;
    }

    if (binding.isMono())
    {
        for (int frame = 0; frame < count; ++frame)
        {
            const float s = srcLeft[offset + frame];
            const float clean = std::isfinite(s) ? s : 0.0f;
            outLeft[frame] = clean;
            outRight[frame] = clean;
        }
        return true;
    }

    const float* srcRight = resolvePacked(binding.rightChannel);
    for (int frame = 0; frame < count; ++frame)
    {
        const float sl = srcLeft[offset + frame];
        outLeft[frame] = std::isfinite(sl) ? sl : 0.0f;
        if (srcRight != nullptr)
        {
            const float sr = srcRight[offset + frame];
            outRight[frame] = std::isfinite(sr) ? sr : 0.0f;
        }
        else
        {
            outRight[frame] = 0.0f;
        }
    }
    return true;
}
} // namespace

std::shared_ptr<const Sample> makeTone()
{
    static const auto tone = []
    {
        auto sample = std::make_shared<Sample>();
        constexpr int cycle = 128;
        sample->sampleRate = 261.6255653 * cycle;
        sample->audio.setSize(1, cycle);
        for (int i = 0; i < cycle; ++i)
        {
            const auto phase = 6.28318530718 * i / cycle;
            sample->audio.setSample(0, i, static_cast<float>(0.38 * std::sin(phase)
                                                            + 0.14 * std::sin(2 * phase) + 0.06 * std::sin(3 * phase)));
        }
        return sample;
    }();
    return tone;
}

PlaybackSnapshot::PlaybackSnapshot(const Project& project, int activePatternId, SoloTracks solo, std::uint64_t generation)
    : bpm(project.bpm), buses(project.buses), mixerGeneration(generation)
{
    if (!routingOrder(buses, busOrder))
    {
        buses = { Bus {} };
        buses.front().sends.clear();
        busOrder = { 0 };
    }
    prepareMixer(*this, solo);

    const auto destination = [this](int index) { return juce::isPositiveAndBelow(index, static_cast<int>(buses.size())) ? index : 0; };
    for (const auto& channel : project.channels)
    {
        const auto activeSample = (channel.sampler.keepOnDisk || !channel.cachedSample) ? channel.sample : channel.cachedSample;
        channels.push_back({ channel.id, activeSample, channel.mix, destination(channel.destination), channel.instrument, channel.sampler });
        if (activeSample && activeSample->sampleRate > 0)
            longestVoiceBeats = std::max(longestVoiceBeats,
                activeSample->audio.getNumSamples() / activeSample->sampleRate * bpm / 60.0);
    }

    auto byBeat = [](const PlaybackEvent& a, const PlaybackEvent& b) { return a.beat < b.beat; };
    songPatterns.reserve(project.patterns.size());
    for (const auto& pattern : project.patterns)
    {
        auto& events = songPatterns.emplace_back();
        appendEvents(events, pattern.data, 0.0);
        std::stable_sort(events.begin(), events.end(), byBeat);
    }

    if (const auto* active = project.findPattern(activePatternId))
    {
        patternEvents = songPatterns[static_cast<std::size_t>(active - project.patterns.data())];
        patternEnd = toBeats(active->data.length());
    }

    for (const auto& clip : project.clips)
    {
        const auto start = toBeats(clip.start);
        const auto end = start + project.clipBeats(clip);
        songEnd = std::max(songEnd, end);

        if (clip.isAudio())
        {
            if (const auto* asset = project.findAsset(clip.assetId); asset && asset->stream)
            {
                auto routed = clip;
                const auto* linked = project.findSamplerForAsset(*asset);
                routed.destination = (linked != nullptr && linked->destination > 0)
                    ? destination(linked->destination)
                    : destination(clip.destination);

                PlaybackAudioClip entry { routed, asset->stream, start, end };
                if (linked != nullptr)
                {
                    entry.hasSampler = true;
                    entry.sampler = linked->sampler;
                    entry.samplerMix = linked->mix;
                    entry.samplerSample = (linked->sampler.keepOnDisk || !linked->cachedSample)
                        ? linked->sample
                        : linked->cachedSample;
                    entry.sourceAssetFrames = static_cast<double>(asset->frames);
                    entry.sourceAssetRate = asset->sampleRate;
                }
                audioClips.push_back(std::move(entry));
            }
        }
        else if (const auto* pattern = project.findPattern(clip.patternId))
        {
            patternClips.push_back({ start, end, static_cast<std::size_t>(pattern - project.patterns.data()) });
        }
    }

    std::stable_sort(patternClips.begin(), patternClips.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    std::stable_sort(audioClips.begin(), audioClips.end(), [](const auto& a, const auto& b) { return a.start < b.start; });

    for (const auto& channel : channels)
        hasInternalInput.set(static_cast<std::size_t>(channel.destination));
    for (const auto& audio : audioClips)
        hasInternalInput.set(static_cast<std::size_t>(audio.clip.destination));
    for (const auto index : busOrder)
        for (const auto& send : buses[static_cast<std::size_t>(index)].sends)
            if (!send.sidechain)
                hasInternalInput.set(static_cast<std::size_t>(send.destination));
}

Sequencer::Sequencer() : clipMix(std::make_unique<MixBlock>()) {}

Sequencer::~Sequencer()
{
    delete current;
    delete pending.exchange(nullptr);
    collectRetired();
}

void Sequencer::publish(const Project& project, int activePatternId, SoloTracks solo, std::uint64_t generation)
{
    collectRetired();
    delete pending.exchange(new PlaybackSnapshot(project, activePatternId, solo, generation));
}

void Sequencer::collectRetired()
{
    delete retired.exchange(nullptr);
}

void Sequencer::togglePlay() noexcept
{
    command.fetch_xor(playingBit);
}

void Sequencer::stop() noexcept
{
    seekBeat.store(0.0);
    auto previous = command.load();
    while (!command.compare_exchange_weak(previous, (previous & ~playingBit) + resetIncrement)) {}
    displayBeat.store(0.0);
}

void Sequencer::seek(double position) noexcept
{
    seek(position, isSongMode());
}

void Sequencer::seek(double position, bool song) noexcept
{
    if (!std::isfinite(position))
        return;
    const auto target = std::max(0.0, position);
    seekBeat.store(target);
    auto previous = command.load();
    while (!command.compare_exchange_weak(previous, ((previous & ~songBit) + resetIncrement) | (song ? songBit : 0u))) {}
    displayBeat.store(target);
}

void Sequencer::setOutputGain(float gain) noexcept
{
    if (std::isfinite(gain))
        outputGain.store(std::clamp(gain, 0.0f, 1.0f), std::memory_order_relaxed);
}

void Sequencer::setSongMode(bool song) noexcept
{
    seekBeat.store(0.0);
    auto previous = command.load();
    while (!command.compare_exchange_weak(previous, ((previous & ~(playingBit | songBit)) + resetIncrement)
                                                       | (song ? songBit : 0u))) {}
    displayBeat.store(0.0);
}

void Sequencer::setMetronomeSettings(const MetronomeSettings& settings) noexcept
{
    metroEnabled.store(settings.enabled, std::memory_order_relaxed);
    metroPrecountBars.store(std::clamp(settings.precountBars, 0, 2), std::memory_order_relaxed);
    metroPrecountOnPlay.store(settings.precountOnPlay, std::memory_order_relaxed);
    metroPreset.store(static_cast<int>(settings.preset), std::memory_order_relaxed);
    metroGainDb.store(std::clamp(settings.gainDb, -12.0f, 12.0f), std::memory_order_relaxed);
    metroPreviewBus.store(std::clamp(settings.previewBus, 0, maxBusCount - 1), std::memory_order_relaxed);
    const auto num = static_cast<std::uint32_t>(std::clamp(settings.timeSigNum, 1, 16));
    const auto denom = static_cast<std::uint32_t>(settings.timeSigDenom == 8 ? 8 : 4);
    metroTimeSig.store((num << 16) | denom, std::memory_order_release);
}

MetronomeSettings Sequencer::getMetronomeSettings() const noexcept
{
    const auto packedSig = metroTimeSig.load(std::memory_order_acquire);
    return {
        metroEnabled.load(std::memory_order_relaxed),
        metroPrecountBars.load(std::memory_order_relaxed),
        metroPrecountOnPlay.load(std::memory_order_relaxed),
        static_cast<MetronomePreset>(metroPreset.load(std::memory_order_relaxed)),
        metroGainDb.load(std::memory_order_relaxed),
        metroPreviewBus.load(std::memory_order_relaxed),
        static_cast<int>(packedSig >> 16),
        static_cast<int>(packedSig & 0xffffu)
    };
}

void Sequencer::setTempoNudge(double factor) noexcept
{
    if (std::isfinite(factor))
        tempoNudge.store(std::clamp(factor, 0.90, 1.10), std::memory_order_relaxed);
}

void Sequencer::triggerMetronomeAudition(bool downbeat) noexcept
{
    if (downbeat)
        auditionDownbeatPending.fetch_add(1, std::memory_order_release);
    else
        auditionOffbeatPending.fetch_add(1, std::memory_order_release);
}

void Sequencer::syncMetronomePhase() noexcept
{
    syncPhaseSerial.fetch_add(1, std::memory_order_release);
}

void Sequencer::setRenderMode(bool offline) noexcept
{
    renderMode.store(offline, std::memory_order_release);
}

void Sequencer::setRecordingArmed(bool armed) noexcept
{
    recordingArmed.store(armed, std::memory_order_release);
}

void Sequencer::setInputChannelMap(bool enabled, std::uint64_t mask) noexcept
{
    activeInputMask.store(mask, std::memory_order_release);
    inputMapEnabled.store(enabled, std::memory_order_release);
}

void Sequencer::setLatencyState(PlaybackTrackingMode mode, int rtlSamples) noexcept
{
    latencyTrackingMode.store(mode, std::memory_order_release);
    latencyRtlSamples.store(rtlSamples, std::memory_order_release);
}

void Sequencer::beginAudioRecording(AudioRecorderSession* session) noexcept
{
    activeRecSession.store(session, std::memory_order_release);
}

void Sequencer::endAudioRecording() noexcept
{
    activeRecSession.store(nullptr, std::memory_order_seq_cst);
    while (audioRendering.load(std::memory_order_seq_cst))
        std::this_thread::yield();
}

void Sequencer::triggerMetronomeVoice(const Sample& sample, double sampleRate, bool downbeat) noexcept
{
    if (sample.sampleRate <= 0.0 || sample.audio.getNumChannels() <= 0 || sample.audio.getNumSamples() <= 0)
        return;

    const double pitchRatio = downbeat ? downbeatPitchRatio : 1.0;
    const float accentGain = downbeat ? 1.0f : offbeatAccentGain;
    const double increment = (sample.sampleRate / sampleRate) * pitchRatio;

    auto slotIt = std::find_if(metronomeVoices.begin(), metronomeVoices.end(),
                               [](const MetronomeVoice& v) { return !v.active; });
    auto& slot = slotIt != metronomeVoices.end()
        ? *slotIt
        : metronomeVoices[nextMetronomeVoice++ % metronomeVoices.size()];
    slot = { &sample, 0.0, increment, accentGain, true };
}

float Sequencer::meter(int bus) const noexcept
{
    const auto peak = stereoMeter(bus);
    return std::max(peak.left, peak.right);
}

StereoPeak Sequencer::stereoMeter(int bus) const noexcept
{
    if (!juce::isPositiveAndBelow(bus, maxBusCount))
        return {};
    const auto& meter = meters[static_cast<std::size_t>(bus)];
    return { meter.left.load(std::memory_order_relaxed), meter.right.load(std::memory_order_relaxed) };
}

StereoPeak Sequencer::extStereoMeter(int bus) const noexcept
{
    if (!juce::isPositiveAndBelow(bus, maxBusCount))
        return {};
    const auto& meter = extMeters[static_cast<std::size_t>(bus)];
    return { meter.left.load(std::memory_order_relaxed), meter.right.load(std::memory_order_relaxed) };
}

double Sequencer::computeSamplerIncrement(const Voice& voice, const PlaybackChannel& ch,
                                            double hostSampleRate, double hostBpm) const noexcept
{
    if (voice.sample == nullptr || voice.sample->sampleRate <= 0.0 || hostSampleRate <= 0.0)
        return voice.baseIncrement;

    if (voice.isTone)
        return voice.baseIncrement;

    const auto& s = ch.sampler;
    const int numSamples = voice.sample->audio.getNumSamples();
    double pitchSemis = static_cast<double>(voice.notePitch - s.misc.rootNote)
        + static_cast<double>(s.pitchKnob) * static_cast<double>(std::clamp(s.pitchRangeSemitones, 1, 48));

    double stretchFactor = 1.0;
    if (s.usesRealtimeStretch() && numSamples > 0)
    {
        pitchSemis += static_cast<double>(s.stretchPitchCents) / 100.0;
        if (s.stretchTimeBeats > 0.0 && hostBpm > 0.0)
        {
            const double targetSec = s.stretchTimeBeats * 60.0 / hostBpm;
            const double rawSec = static_cast<double>(numSamples) / voice.sample->sampleRate;
            if (targetSec > 1.0e-5)
                stretchFactor *= (rawSec / targetSec);
        }
        if (s.stretchMul > 0.0f)
            stretchFactor /= std::max(0.05, static_cast<double>(s.stretchMul));
    }

    const double inc = (voice.sample->sampleRate / hostSampleRate) * std::exp2(pitchSemis / 12.0) * stretchFactor;
    return (std::isfinite(inc) && inc > 0.0) ? inc : voice.baseIncrement;
}

bool Sequencer::initSamplerVoice(Voice& out, std::size_t channelIndex, const PlaybackChannel& ch,
                                 int pitch, float velocity, float notePan, double durationBeats,
                                 double elapsedBeats, double sampleRate, float startOffsetOverride) noexcept
{
    const auto* sample = ch.sample.get();
    if (sample == nullptr || sample->audio.getNumChannels() == 0 || sample->audio.getNumSamples() == 0 || sample->sampleRate <= 0.0)
        return false;

    const bool isTone = ch.instrument.kind == ProcessorKind::tone;
    const auto& s = ch.sampler;
    const int numSamples = sample->audio.getNumSamples();
    const double pitchSemis = static_cast<double>(pitch - (isTone ? 60 : s.misc.rootNote))
        + (isTone ? 0.0 : static_cast<double>(s.pitchKnob) * static_cast<double>(std::clamp(s.pitchRangeSemitones, 1, 48)));

    Voice temp {};
    temp.sample = sample;
    temp.isTone = isTone;
    temp.isSampler = !isTone;
    temp.notePitch = pitch;
    temp.baseIncrement = (sample->sampleRate / sampleRate) * std::exp2(pitchSemis / 12.0);

    const double baseIncrement = isTone
        ? temp.baseIncrement
        : computeSamplerIncrement(temp, ch, sampleRate, current != nullptr ? current->bpm : 120.0);
    if (!std::isfinite(baseIncrement) || baseIncrement <= 0.0)
        return false;

    const float effOffset = isTone ? 0.0f : std::clamp(std::max(s.startOffset, startOffsetOverride), 0.0f, 0.999f);
    const double startFrame = static_cast<double>(effOffset) * static_cast<double>(numSamples);
    const double endFrame = static_cast<double>(numSamples);
    const double position = startFrame + elapsedBeats * 60.0 / (current != nullptr ? current->bpm : 120.0) * sampleRate * baseIncrement;

    const bool loop = isTone || (s.useLoopPoints && numSamples > 1);
    const double loopStart = isTone ? 0.0 : std::clamp(static_cast<double>(s.loopStart) * numSamples, 0.0, static_cast<double>(numSamples - 1));
    const double loopEnd = isTone ? endFrame : std::clamp(static_cast<double>(s.loopEnd) * numSamples, loopStart + 1.0, endFrame);

    const double remaining = durationBeats == 0.0 && !loop ? std::numeric_limits<double>::infinity()
                                                           : durationBeats - elapsedBeats;
    if ((!loop && position >= endFrame) || remaining <= epsilon)
        return false;

    const auto clampedPan = std::clamp(notePan, -1.0f, 1.0f);
    const auto leftGain = velocity * (1.0f - std::max(0.0f, clampedPan));
    const auto rightGain = velocity * (1.0f + std::min(0.0f, clampedPan));

    out = {};
    out.sample = sample;
    out.channel = channelIndex;
    out.position = position;
    out.increment = baseIncrement;
    out.baseIncrement = baseIncrement;
    out.remainingBeats = remaining;
    out.leftGain = leftGain;
    out.rightGain = rightGain;
    out.loop = loop;
    out.pingPong = !isTone && s.pingPongLoop;
    out.isTone = isTone;
    out.isSampler = !isTone;
    out.startFrame = startFrame;
    out.endFrame = endFrame;
    out.loopStartFrame = loopStart;
    out.loopEndFrame = loopEnd;
    out.direction = 1;
    out.declickMode = s.declickMode;
    out.cutGroup = isTone ? 0 : s.misc.cutGroup;
    out.cutByGroup = isTone ? 0 : s.misc.cutByGroup;
    out.chokeFade = 1.0f;
    out.chokeStep = 0.0f;
    out.sampleRate = sampleRate;
    out.noteOnPitchRatio = std::exp2(pitchSemis / 12.0);
    out.notePitch = pitch;
    return true;
}

void Sequencer::applySamplerChoke(std::size_t channelIndex, int cutGroup, int maxPolyphony, double sampleRate) noexcept
{
    auto& voices = clipMix->voices;
    auto& liveVoices = clipMix->liveVoices;
    const float fadeStep = static_cast<float>(1.0 / std::max(1.0, 0.005 * sampleRate));
    if (cutGroup > 0)
    {
        for (std::size_t i = 0; i < activeVoices; ++i)
            if (voices[i].isSampler && voices[i].cutByGroup == cutGroup && voices[i].chokeStep == 0.0f)
                voices[i].chokeStep = fadeStep;
        for (auto& lv : liveVoices)
            if (lv.sample.sample != nullptr && lv.sample.isSampler && lv.sample.cutByGroup == cutGroup && lv.sample.chokeStep == 0.0f)
                lv.sample.chokeStep = fadeStep;
    }

    if (maxPolyphony > 0)
    {
        int count = 0;
        std::size_t oldestIdx = activeVoices;
        double maxElapsed = -1.0;
        for (std::size_t i = 0; i < activeVoices; ++i)
        {
            if (voices[i].channel == channelIndex && voices[i].chokeStep == 0.0f)
            {
                ++count;
                if (voices[i].elapsedSamples > maxElapsed)
                {
                    maxElapsed = voices[i].elapsedSamples;
                    oldestIdx = i;
                }
            }
        }
        if (count >= maxPolyphony && oldestIdx < activeVoices)
            voices[oldestIdx].chokeStep = fadeStep;
    }
}

void Sequencer::trigger(const PlaybackEvent& event, double sampleRate, double elapsedBeats, int frame) noexcept
{
    if (event.channel >= current->channels.size() || event.pitch < 0 || event.pitch > 127)
        return;
    auto& voices = clipMix->voices;
    auto& midiVoices = clipMix->midiVoices;
    auto& liveMidiCounts = clipMix->liveMidiCounts;
    const auto& channel = current->channels[event.channel];
    const auto noteDuration = event.duration == 0.0 ? 0.25 : event.duration;
    if (channel.instrument.kind == ProcessorKind::hexion)
    {
        if (auto* processor = channel.instrument.runtime.get(); processor && event.velocity > 0
            && noteDuration > elapsedBeats && midiVoiceCount < midiVoices.size())
        {
            const auto token = nextHexionNote();
            processor->note(event.pitch, event.velocity, frame, token, event.pan, elapsedBeats);
            midiVoices[midiVoiceCount++] = {
                event.channel, event.pitch, noteDuration - elapsedBeats, token, event.velocity, event.pan, noteDuration
            };
        }
        return;
    }
    if (channel.instrument.kind == ProcessorKind::vst3)
    {
        auto* processor = channel.instrument.runtime.get();
        if (!processor || event.velocity <= 0.0f || noteDuration <= elapsedBeats)
            return;
        for (std::size_t i = 0; i < midiVoiceCount; ++i)
            if (midiVoices[i].channel == event.channel && midiVoices[i].pitch == event.pitch)
            {
                if (liveMidiCounts[event.channel][static_cast<std::size_t>(event.pitch)] == 0)
                    processor->note(event.pitch, 0.0f, frame);
                midiVoices[i] = midiVoices[--midiVoiceCount];
                break;
            }
        if (midiVoiceCount < midiVoices.size())
        {
            if (liveMidiCounts[event.channel][static_cast<std::size_t>(event.pitch)] == 0)
                processor->note(event.pitch, event.velocity, frame);
            midiVoices[midiVoiceCount++] = { event.channel, event.pitch, noteDuration - elapsedBeats };
        }
        return;
    }

    Voice nextVoiceCandidate;
    if (!initSamplerVoice(nextVoiceCandidate, event.channel, channel, event.pitch, event.velocity,
                          event.pan, event.duration == 0.0 ? 0.0 : noteDuration, elapsedBeats, sampleRate, 0.0f))
        return;

    if (nextVoiceCandidate.isSampler)
        applySamplerChoke(event.channel, channel.sampler.misc.cutGroup, channel.sampler.misc.maxPolyphony, sampleRate);

    const auto slot = activeVoices < voices.size() ? activeVoices++ : nextVoice++ % voices.size();
    voices[slot] = nextVoiceCandidate;
}

std::uint32_t Sequencer::nextHexionNote() noexcept
{
    if (++hexionNoteSerial <= 128)
        hexionNoteSerial = 129;
    return hexionNoteSerial;
}

void Sequencer::releaseLive(LiveVoice& voice) noexcept
{
    if (voice.note.source == 0)
        return;
    auto& midiVoices = clipMix->midiVoices;
    auto& liveMidiCounts = clipMix->liveMidiCounts;
    if (voice.sample.sample != nullptr)
    {
        voice.sample.released = true;
        voice.sample.releaseElapsedSamples = 0.0;
        const double releaseMs = (voice.sample.isSampler && current != nullptr
            && voice.channel < current->channels.size()
            && current->channels[voice.channel].sampler.instrument.volume.env.enabled)
            ? std::max(7.0, static_cast<double>(current->channels[voice.channel].sampler.instrument.volume.env.releaseMs))
            : 7.0;
        voice.releaseSeconds = releaseMs * 0.001;
    }
    else if (const auto& runtime = current->channels[voice.channel].instrument.runtime)
    {
        const auto pitch = voice.note.pitch;
        if (voice.token != 0)
        {
            runtime->note(pitch, 0.0f, 0, voice.token);
            voice.note.source = 0;
            return;
        }
        auto& count = liveMidiCounts[voice.channel][static_cast<std::size_t>(pitch)];
        const auto scheduled = std::any_of(midiVoices.begin(), midiVoices.begin() + midiVoiceCount,
            [&](const auto& note) { return note.channel == voice.channel && note.pitch == pitch; });
        if (--count == 0 && !scheduled)
            runtime->note(pitch, 0.0f, 0);
    }
    voice.note.source = 0;
}

void Sequencer::handleLive(const LiveMidiEvent& event, double sampleRate) noexcept
{
    using Kind = LiveMidiEvent::Kind;
    auto& midiVoices = clipMix->midiVoices;
    auto& liveVoices = clipMix->liveVoices;
    auto& liveMidiCounts = clipMix->liveMidiCounts;
    if (event.kind == Kind::reset || event.kind == Kind::releaseSource)
    {
        for (auto& voice : liveVoices)
            if (event.kind == Kind::reset || (voice.note.source == event.source
                && (event.channel == 0 || voice.note.channel == event.channel)))
                releaseLive(voice);
        return;
    }
    if (event.kind != Kind::note)
        return;
    const auto held = std::find_if(liveVoices.begin(), liveVoices.end(),
        [&](const auto& voice) { return voice.note.sameKey(event); });
    if (held != liveVoices.end())
        releaseLive(*held);
    if (event.value <= 0 || event.pitch < 0 || event.pitch > 127)
        return;
    const auto target = std::find_if(current->channels.begin(), current->channels.end(),
        [&](const auto& channel) { return channel.id == event.target; });
    if (target == current->channels.end())
        return;
    auto slot = held != liveVoices.end() ? held : std::find_if(liveVoices.begin(), liveVoices.end(),
        [](const auto& voice) { return voice.note.source == 0 && voice.sample.sample == nullptr; });
    if (slot == liveVoices.end())
    {
        slot = liveVoices.begin();
        releaseLive(*slot);
    }
    *slot = {};
    const auto channel = static_cast<std::size_t>(target - current->channels.begin());
    const auto velocity = static_cast<float>(event.value) / 127.0f;
    if (target->instrument.kind == ProcessorKind::hexion)
    {
        if (!target->instrument.runtime)
            return;
        slot->token = nextHexionNote();
        target->instrument.runtime->note(event.pitch, velocity, 0, slot->token);
    }
    else if (target->instrument.kind == ProcessorKind::vst3)
    {
        if (!target->instrument.runtime)
            return;
        auto& count = liveMidiCounts[channel][static_cast<std::size_t>(event.pitch)];
        const auto scheduled = std::any_of(midiVoices.begin(), midiVoices.begin() + midiVoiceCount,
            [&](const auto& note) { return note.channel == channel && note.pitch == event.pitch; });
        if (count++ == 0 && !scheduled)
            target->instrument.runtime->note(event.pitch, velocity, 0);
    }
    else
    {
        if (!initSamplerVoice(slot->sample, channel, *target, event.pitch, velocity,
                              0.0f, 0.0, 0.0, sampleRate, event.startOffset))
            return;
        if (slot->sample.isSampler)
            applySamplerChoke(channel, target->sampler.misc.cutGroup, target->sampler.misc.maxPolyphony, sampleRate);
    }
    slot->note = event;
    slot->channel = channel;
    liveTailSeconds = 2.0;
}

void Sequencer::render(float* const* output, int outputChannels, int frames, double sampleRate, LiveMidi* live,
                       const float* const* input, int inputChannels) noexcept
{
    if (frames <= 0 || !std::isfinite(sampleRate) || sampleRate <= 0.0)
        return;
    auto& voices = clipMix->voices;
    auto& midiVoices = clipMix->midiVoices;
    auto& liveVoices = clipMix->liveVoices;
    auto& liveMidiCounts = clipMix->liveMidiCounts;
    const juce::ScopedNoDenormals noDenormals;
    struct RenderGuard
    {
        std::atomic<bool>& flag;
        explicit RenderGuard(std::atomic<bool>& f) noexcept : flag(f) { flag.store(true, std::memory_order_seq_cst); }
        ~RenderGuard() noexcept { flag.store(false, std::memory_order_seq_cst); }
    } renderGuard { audioRendering };

    // Snapshot destruction stays with the publisher, even when audio is stopped.
    if (retired.load() == nullptr)
        if (auto* next = pending.exchange(nullptr))
        {
            for (std::size_t i = 0; i < activeVoices;)
            {
                auto& voice = voices[i];
                if (current == nullptr || voice.channel >= next->channels.size()
                    || voice.sample != next->channels[voice.channel].sample.get()
                    || current->channels[voice.channel].id != next->channels[voice.channel].id)
                    voice = voices[--activeVoices];
                else
                    ++i;
            }
            const auto sameInstrument = [](const auto& a, const auto& b)
            {
                return a.id == b.id && a.instrument.runtime == b.instrument.runtime;
            };
            if (current == nullptr || !std::equal(current->channels.begin(), current->channels.end(),
                                                  next->channels.begin(), next->channels.end(), sameInstrument))
                panicMidi = true;
            if (current != nullptr)
                for (auto& voice : liveVoices)
                    if ((voice.note.source != 0 || voice.sample.sample != nullptr)
                        && (voice.channel >= next->channels.size()
                            || !sameInstrument(current->channels[voice.channel], next->channels[voice.channel])
                            || voice.sample.sample != next->channels[voice.channel].sample.get()))
                    {
                        if (voice.note.source != 0 && voice.sample.sample == nullptr && voice.token == 0)
                            --liveMidiCounts[voice.channel][static_cast<std::size_t>(voice.note.pitch)];
                        voice = {};
                    }
            if (current == nullptr || current->mixerGeneration != next->mixerGeneration)
            {
                clipMix->equalizers = {};
                for (auto& meter : meters)
                {
                    meter.left.store(0.0f, std::memory_order_relaxed);
                    meter.right.store(0.0f, std::memory_order_relaxed);
                }
                for (auto& meter : extMeters)
                {
                    meter.left.store(0.0f, std::memory_order_relaxed);
                    meter.right.store(0.0f, std::memory_order_relaxed);
                }
            }
            auto* previous = current;
            current = next;
            retired.store(previous);

            const auto syncActiveVoice = [this](Voice& v) noexcept
            {
                if (!v.isSampler || v.sample == nullptr || current == nullptr || v.channel >= current->channels.size())
                    return;
                const auto& ch = current->channels[v.channel];
                const auto& s = ch.sampler;
                const int n = v.sample->audio.getNumSamples();
                if (n <= 0)
                    return;
                v.declickMode = s.declickMode;
                v.loop = s.useLoopPoints && n > 1;
                v.pingPong = s.pingPongLoop;
                v.loopStartFrame = std::clamp(static_cast<double>(s.loopStart) * n, 0.0, static_cast<double>(n - 1));
                v.loopEndFrame = std::clamp(static_cast<double>(s.loopEnd) * n, v.loopStartFrame + 1.0, static_cast<double>(n));
                if (!v.pingPong)
                    v.direction = 1;
            };
            for (std::size_t i = 0; i < activeVoices; ++i)
                syncActiveVoice(voices[i]);
            for (auto& lv : liveVoices)
                if (lv.sample.sample != nullptr)
                    syncActiveVoice(lv.sample);
        }

    const auto metro = getMetronomeSettings();
    const bool isRender = renderMode.load(std::memory_order_acquire);
    const double metroBeatStep = 4.0 / static_cast<double>(metro.timeSigDenom);
    const double metroBarBeats = static_cast<double>(metro.timeSigNum) * metroBeatStep;

    const auto requested = command.load();
    if ((requested & ~(playingBit | songBit)) != (lastCommand & ~(playingBit | songBit)))
    {
        beat = seekBeat.load();
        beatRemainder = 0.0;
        previousFrameBeat = beat - 2.0 * epsilon;
        activeVoices = 0;
        nextVoice = 0;
        clipMix->clipFilterCount = 0;
        restoreVoices = beat > 0.0;
        panicMidi = true;
        precountBeatsLeft = 0.0;
        precountElapsed = 0.0;
        precountNextClickBeat = 0.0;
        precountSubBeat = 0;
        syncPhaseOffset = 0.0;
        const double nearestBeat = std::round(beat / metroBeatStep) * metroBeatStep;
        const auto currentIdx = static_cast<std::int64_t>(std::floor((beat + epsilon) / metroBeatStep));
        metroLastBeatIndex = std::abs(beat - nearestBeat) < 1.0e-5 ? currentIdx - 1 : currentIdx;
    }
    lastCommand = requested;

    if (previousSampleRate != sampleRate)
    {
        for (std::size_t i = 0; i < activeVoices; ++i)
        {
            voices[i].increment *= previousSampleRate / sampleRate;
            voices[i].baseIncrement *= previousSampleRate / sampleRate;
            voices[i].sampleRate = sampleRate;
        }
        for (auto& voice : liveVoices)
            if (voice.sample.sample != nullptr)
            {
                voice.sample.increment *= previousSampleRate / sampleRate;
                voice.sample.baseIncrement *= previousSampleRate / sampleRate;
                voice.sample.sampleRate = sampleRate;
            }
        for (auto& voice : metronomeVoices)
            if (voice.active)
                voice.increment *= previousSampleRate / sampleRate;
        smoothedOutputGain.reset(sampleRate, 0.01);
        smoothedOutputGain.setCurrentAndTargetValue(outputGain.load(std::memory_order_relaxed));
    }
    previousSampleRate = sampleRate;
    smoothedOutputGain.setTargetValue(outputGain.load(std::memory_order_relaxed));

    auto* recSession = activeRecSession.load(std::memory_order_seq_cst);
    const bool recActive = recSession != nullptr && recSession->acceptingAudio.load(std::memory_order_acquire);
    const bool song = (requested & songBit) != 0;
    const double end = current == nullptr ? 0.0 : song ? current->songEnd : current->patternEnd;
    const double nudge = tempoNudge.load(std::memory_order_relaxed);
    const double effectiveBpm = current == nullptr ? 0.0 : current->bpm * nudge;
    const double step = current == nullptr ? 0.0 : effectiveBpm / (60.0 * sampleRate);
    bool playing = current != nullptr && (end > 0.0 || (song && recActive)) && (requested & playingBit) != 0;
    if (!song && beat > end && current != nullptr)
    {
        beat = end;
        beatRemainder = 0.0;
    }
    const bool beyondSongEnd = song && beat > 0.0 && beat >= end;
    const auto take = live && playing && !song ? live->recordingTake() : 0u;
    if (take != recordingTake)
    {
        recordingTake = take;
        recordingStart = beat;
        recordingLoopOffset = 0.0;
    }
    const auto callbackTime = take == 0 ? 0.0 : juce::Time::getMillisecondCounterHiRes();

    if (wasPlaying && !playing)
        panicMidi = true;
    const bool restartMidi = playing && !wasPlaying && beat > 0.0 && !restoreVoices;
    if (playing && !wasPlaying && !isRender && metro.precountBars > 0
        && (recordingArmed.load(std::memory_order_acquire) || metro.precountOnPlay))
    {
        precountBeatsLeft = static_cast<double>(metro.precountBars) * metroBarBeats;
        precountElapsed = 0.0;
        precountNextClickBeat = 0.0;
        precountSubBeat = 0;
    }
    if (!playing)
        precountBeatsLeft = 0.0;
    wasPlaying = playing;

    if (!isRender)
    {
        const auto downAudition = auditionDownbeatPending.exchange(0, std::memory_order_acquire);
        const auto offAudition = auditionOffbeatPending.exchange(0, std::memory_order_acquire);
        if (downAudition > 0)
            triggerMetronomeVoice(metronomeBank.sampleFor(metro.preset), sampleRate, true);
        else if (offAudition > 0)
            triggerMetronomeVoice(metronomeBank.sampleFor(metro.preset), sampleRate, false);

        const auto syncSerial = syncPhaseSerial.load(std::memory_order_acquire);
        if (syncSerial != lastSyncPhaseSerial)
        {
            lastSyncPhaseSerial = syncSerial;
            if (playing && precountBeatsLeft <= 0.0)
            {
                syncPhaseOffset = std::fmod(beat, metroBarBeats);
                metroLastBeatIndex = static_cast<std::int64_t>(std::floor((beat - syncPhaseOffset + epsilon) / metroBeatStep));
                if (metro.enabled)
                    triggerMetronomeVoice(metronomeBank.sampleFor(metro.preset), sampleRate, true);
            }
        }
    }
    else
    {
        auditionDownbeatPending.store(0, std::memory_order_relaxed);
        auditionOffbeatPending.store(0, std::memory_order_relaxed);
        lastSyncPhaseSerial = syncPhaseSerial.load(std::memory_order_acquire);
    }

    const auto* events = current == nullptr ? nullptr : &current->patternEvents;
    const auto after = [](const auto& items, double when)
    {
        return std::upper_bound(items.begin(), items.end(), when,
            [](double position, const PlaybackEvent& event) { return position < event.beat; });
    };
    auto eventIndex = events == nullptr ? 0u : static_cast<std::size_t>(after(*events, previousFrameBeat + epsilon) - events->begin());
    const auto restoreAtPlayhead = [&](bool midiOnly)
    {
        const auto lookback = std::max(current->longestVoiceBeats, toBeats(maxPatternBars * ticksPerBar));
        const auto restore = [&](const auto& items, double start)
        {
            const auto endOfRange = after(items, previousFrameBeat + epsilon - start);
            for (auto event = after(items, beat - start - lookback); event < endOfRange; ++event)
                if (!midiOnly || isHostedInstrument(current->channels[event->channel].instrument.kind))
                    trigger(*event, sampleRate, beat - start - event->beat);
        };
        if (song)
            for (const auto& clip : current->patternClips)
            {
                if (clip.start >= beat)
                    break;
                if (clip.end + lookback > beat)
                    restore(current->songPatterns[clip.pattern], clip.start);
            }
        else
            restore(*events, 0.0);
        restoreVoices = false;
    };

    if (song && current != nullptr)
        for (const auto& audio : current->audioClips)
        {
            if (audio.start > beat + current->bpm / 120.0)
                break;
            if (audio.end > beat && (!audio.hasSampler || audio.samplerSample == nullptr))
                audio.stream->prefetch(static_cast<double>(audio.clip.sourceStart)
                    + std::max(0.0, beat - audio.start) * 60.0 / current->bpm * audio.stream->sampleRate());
        }

    bool missed = false;
    std::array<StereoPeak, maxBusCount> peaks {};
    std::array<StereoPeak, maxBusCount> extPeaks {};
    const bool extInputEnabled = inputMapEnabled.load(std::memory_order_acquire);
    const std::uint64_t extInputMask = activeInputMask.load(std::memory_order_acquire);
    const auto busCount = current == nullptr ? 0 : current->buses.size();
    for (int offset = 0; offset < frames; offset += blockFrames)
    {
        const auto count = std::min(blockFrames, frames - offset);
        const auto blockBeat = beat;
        const auto sendPanic = std::exchange(panicMidi, false);
        if (sendPanic)
            midiVoiceCount = 0;
        if (current)
            for (std::size_t index = 0; index < current->channels.size(); ++index)
                if (const auto& runtime = current->channels[index].instrument.runtime; runtime && runtime->beginMidi(sendPanic))
                {
                    std::bitset<128> restored;
                    for (const auto& voice : liveVoices)
                        if (voice.note.source != 0 && voice.channel == index && voice.sample.sample == nullptr
                            && (voice.token != 0 || !restored.test(static_cast<std::size_t>(voice.note.pitch))))
                        {
                            runtime->note(voice.note.pitch, static_cast<float>(voice.note.value) / 127.0f, 0, voice.token);
                            restored.set(static_cast<std::size_t>(voice.note.pitch));
                        }
                    if (!sendPanic && current->channels[index].instrument.kind == ProcessorKind::hexion)
                        for (std::size_t i = 0; i < midiVoiceCount; ++i)
                        {
                            const auto& voice = midiVoices[i];
                            if (voice.channel == index && voice.token != 0)
                                runtime->note(voice.pitch, voice.velocity, 0, voice.token, voice.pan,
                                              voice.duration - voice.remaining);
                        }
                }

        bool monitoring = live && liveTailSeconds > 0.0;
        if (live)
        {
            LiveMidiEvent event;
            for (int i = 0; i < 2048 && live->readAudio(event); ++i)
                if (current)
                {
                    if (take != 0 && event.source != LiveMidiEvent::audition && precountBeatsLeft <= 0.0)
                    {
                        const auto latency = event.time == 0.0 ? 0.0 : std::max(0.0, callbackTime - event.time);
                        const auto elapsed = std::clamp(latency, 0.0, 1000.0 * frames / sampleRate);
                        const auto eventBeat = beat + recordingLoopOffset - elapsed * effectiveBpm / 60000.0;
                        live->record(event, take, std::max(recordingStart, eventBeat));
                    }
                    handleLive(event, sampleRate);
                }
            const auto held = std::any_of(liveVoices.begin(), liveVoices.end(),
                [](const auto& voice) { return voice.note.source != 0; });
            monitoring = liveTailSeconds > 0.0;
            if (held)
                liveTailSeconds = 2.0;
            else
                liveTailSeconds = std::max(0.0, liveTailSeconds - count / sampleRate);
        }

        if (offset == 0 && playing && precountBeatsLeft <= 0.0 && (restoreVoices || restartMidi || (sendPanic && beat > 0.0)))
            restoreAtPlayhead(!restoreVoices);

        for (std::size_t bus = 0; bus < busCount; ++bus)
        {
            std::fill_n(clipMix->left[bus].begin(), count, 0.0f);
            std::fill_n(clipMix->right[bus].begin(), count, 0.0f);
        }
        std::fill_n(clipMix->metroLeft.begin(), count, 0.0f);
        std::fill_n(clipMix->metroRight.begin(), count, 0.0f);

        std::size_t patternCount = 0;
        if (song && playing && precountBeatsLeft <= 0.0)
        {
            const auto frameAt = [&](double when)
            {
                const double index = std::ceil((when - beat - epsilon) / step);
                return static_cast<int>(std::clamp(index, 0.0, static_cast<double>(count)));
            };
            const auto last = beat + (count - 1) * step + epsilon;
            for (const auto& clip : current->patternClips)
            {
                if (clip.start > last || patternCount == clipMix->patterns.size())
                    break;
                if (clip.end <= previousFrameBeat)
                    continue;
                const auto& sequence = current->songPatterns[clip.pattern];
                const auto first = after(sequence, previousFrameBeat + epsilon - clip.start);
                const auto lastEvent = after(sequence, last - clip.start);
                if (first < lastEvent)
                    clipMix->patterns[patternCount++] = { sequence.data() + (first - sequence.begin()),
                                                          sequence.data() + (lastEvent - sequence.begin()), clip.start };
            }

            const auto findClipFilter = [&](int clipId, double startBeat) noexcept -> MixBlock::ClipFilterState&
            {
                for (std::size_t i = 0; i < clipMix->clipFilterCount; ++i)
                    if (clipMix->clipFilters[i].clipId == clipId)
                    {
                        auto& st = clipMix->clipFilters[i];
                        if (std::abs(startBeat - st.lastBeat) > step * 4.0)
                        {
                            st.ic1 = {};
                            st.ic2 = {};
                        }
                        return st;
                    }
                auto& slot = clipMix->clipFilters[clipMix->clipFilterCount < maxClips
                    ? clipMix->clipFilterCount++
                    : static_cast<std::size_t>(clipId % static_cast<int>(maxClips))];
                slot = { clipId, startBeat, {}, {} };
                return slot;
            };

            for (const auto& audio : current->audioClips)
            {
                if (audio.start >= beat + count * step)
                    break;
                const int startFrame = frameAt(audio.start);
                const int endFrame = frameAt(audio.end);
                if (endFrame <= startFrame)
                    continue;
                const auto bus = static_cast<std::size_t>(audio.clip.destination);
                if (!current->directInputs[bus])
                    continue;

                if (!audio.hasSampler)
                {
                    const auto sourceRate = audio.stream->sampleRate();
                    const auto sourceFrame = static_cast<double>(audio.clip.sourceStart)
                        + std::max(0.0, beat + startFrame * step - audio.start) * 60.0 / current->bpm * sourceRate;
                    if (!audio.stream->mix(clipMix->left[bus].data() + startFrame, clipMix->right[bus].data() + startFrame,
                                           endFrame - startFrame, sourceFrame, sourceRate / sampleRate, audio.clip))
                        missed = true;
                    continue;
                }

                if (audio.samplerMix.muted)
                    continue;

                const auto& s = audio.sampler;
                const int mixCount = endFrame - startFrame;
                const double basePitchSemis = static_cast<double>(60 - s.misc.rootNote)
                    + static_cast<double>(s.pitchKnob) * static_cast<double>(std::clamp(s.pitchRangeSemitones, 1, 48))
                    + (s.usesRealtimeStretch() ? static_cast<double>(s.stretchPitchCents) / 100.0 : 0.0);

                if (audio.samplerSample != nullptr && audio.samplerSample->audio.getNumSamples() > 0
                    && audio.samplerSample->audio.getNumChannels() > 0)
                {
                    const auto& buf = audio.samplerSample->audio;
                    const int numSamples = buf.getNumSamples();
                    const int numCh = buf.getNumChannels();
                    const float* ch0 = buf.getReadPointer(0);
                    const float* ch1 = buf.getReadPointer(numCh - 1);
                    const double srcRate = audio.samplerSample->sampleRate > 0.0
                        ? audio.samplerSample->sampleRate
                        : std::max(1000.0, audio.sourceAssetRate);
                    const double assetFrames = audio.sourceAssetFrames > 0.0
                        ? audio.sourceAssetFrames
                        : static_cast<double>(numSamples);
                    const double startFrac = std::clamp(static_cast<double>(audio.clip.sourceStart) / assetFrames, 0.0, 0.9999);
                    const double endFrac = std::clamp(static_cast<double>(audio.clip.sourceStart + audio.clip.sourceLength) / assetFrames,
                                                      startFrac, 1.0);
                    const double rawSpanFrames = std::max(1.0, (endFrac - startFrac) * static_cast<double>(numSamples));
                    const double effStart = startFrac * static_cast<double>(numSamples)
                        + std::clamp(static_cast<double>(s.startOffset), 0.0, 0.999) * rawSpanFrames;
                    const double effEnd = endFrac * static_cast<double>(numSamples);
                    const double effSpan = std::max(1.0, effEnd - effStart);

                    double stretchFactor = 1.0;
                    if (s.usesRealtimeStretch())
                    {
                        if (s.stretchTimeBeats > 0.0 && current->bpm > 0.0)
                        {
                            const double targetSec = s.stretchTimeBeats * 60.0 / current->bpm;
                            const double rawSec = static_cast<double>(numSamples) / srcRate;
                            if (targetSec > 1.0e-5)
                                stretchFactor *= (rawSec / targetSec);
                        }
                        if (s.stretchMul > 0.0f)
                            stretchFactor /= std::max(0.05, static_cast<double>(s.stretchMul));
                    }

                    const double clipBeatSpan = std::max(1.0e-9, audio.end - audio.start);
                    const double loopStartFrame = std::clamp(static_cast<double>(s.loopStart) * numSamples,
                                                             0.0, static_cast<double>(std::max(0, numSamples - 1)));
                    const double loopEndFrame = std::clamp(static_cast<double>(s.loopEnd) * numSamples,
                                                           loopStartFrame + 1.0, static_cast<double>(numSamples));
                    const double loopSpan = std::max(1.0, loopEndFrame - loopStartFrame);
                    const bool loopEnabled = s.useLoopPoints && numSamples > 1;
                    const bool useArt = s.hasInstrumentArticulation();
                    const bool useDeclick = s.declickMode != DeclickMode::outOnlyNoBleeding
                        || s.startOffset > 0.0f || s.tools.smpStart > 0.0f || s.tools.smpLength < 1.0f;
                    auto& filterState = findClipFilter(audio.clip.id, beat + startFrame * step);

                    for (int f = startFrame; f < endFrame; ++f)
                    {
                        const double curBeat = beat + f * step;
                        const double elapsedBeats = std::max(0.0, curBeat - audio.start);
                        const double elapsedSec = elapsedBeats * 60.0 / current->bpm;
                        const double elapsedMs = elapsedSec * 1000.0;
                        const double elapsedOutSamples = elapsedSec * sampleRate;

                        float envVol = 1.0f;
                        float envPanOffset = 0.0f;
                        float modXOffset = 0.0f;
                        float modYOffset = 0.0f;
                        double pitchSemi = basePitchSemis;
                        if (useArt)
                        {
                            const auto& ins = s.instrument;
                            if (ins.volume.env.enabled)
                                envVol *= evalDahdsr(ins.volume.env, elapsedMs, false, 0.0);
                            if (ins.volume.lfo.enabled)
                                envVol *= std::clamp(1.0f + evalLfo(ins.volume.lfo, elapsedMs, current->bpm), 0.0f, 2.0f);
                            if (ins.pan.env.enabled)
                                envPanOffset += (evalDahdsr(ins.pan.env, elapsedMs, false, 0.0) - 0.5f) * 2.0f * ins.pan.env.amount;
                            if (ins.pan.lfo.enabled)
                                envPanOffset += evalLfo(ins.pan.lfo, elapsedMs, current->bpm);
                            if (ins.pitch.env.enabled)
                                pitchSemi += static_cast<double>(evalDahdsr(ins.pitch.env, elapsedMs, false, 0.0) * ins.pitch.env.amount) * 12.0;
                            if (ins.pitch.lfo.enabled)
                                pitchSemi += static_cast<double>(evalLfo(ins.pitch.lfo, elapsedMs, current->bpm)) * 12.0;
                            if (ins.modX.env.enabled)
                                modXOffset += evalDahdsr(ins.modX.env, elapsedMs, false, 0.0) * ins.modX.env.amount;
                            if (ins.modX.lfo.enabled)
                                modXOffset += evalLfo(ins.modX.lfo, elapsedMs, current->bpm);
                            if (ins.modY.env.enabled)
                                modYOffset += evalDahdsr(ins.modY.env, elapsedMs, false, 0.0) * ins.modY.env.amount;
                            if (ins.modY.lfo.enabled)
                                modYOffset += evalLfo(ins.modY.lfo, elapsedMs, current->bpm);
                        }

                        const double inc = (srcRate / sampleRate) * std::exp2(pitchSemi / 12.0) * stretchFactor;
                        if (!std::isfinite(inc) || inc <= 0.0)
                            continue;

                        double pos = effStart + elapsedOutSamples * inc;
                        if (loopEnabled)
                        {
                            if (pos >= loopEndFrame)
                            {
                                const double rel = std::fmod(pos - loopStartFrame, s.pingPongLoop ? 2.0 * loopSpan : loopSpan);
                                pos = (s.pingPongLoop && rel > loopSpan)
                                    ? loopEndFrame - (rel - loopSpan)
                                    : loopStartFrame + rel;
                            }
                        }
                        else if (pos >= effEnd)
                        {
                            continue;
                        }

                        const double clampedPos = std::clamp(pos, 0.0, static_cast<double>(std::max(0, numSamples - 1)));
                        float leftVal = hermiteReadSample(ch0, numSamples, clampedPos);
                        float rightVal = hermiteReadSample(ch1, numSamples, clampedPos);

                        float clipFade = 1.0f;
                        const double progress = std::clamp(elapsedBeats / clipBeatSpan, 0.0, 1.0);
                        const double clipSourcePos = progress * static_cast<double>(audio.clip.sourceLength);
                        if (audio.clip.fadeIn > 0)
                            clipFade = std::min(clipFade, static_cast<float>(
                                (clipSourcePos + static_cast<double>(audio.clip.fadeInOffset)) / static_cast<double>(audio.clip.fadeIn)));
                        if (audio.clip.fadeOut > 0)
                            clipFade = std::min(clipFade, static_cast<float>(
                                (static_cast<double>(audio.clip.sourceLength) - clipSourcePos + static_cast<double>(audio.clip.fadeOutOffset))
                                / static_cast<double>(audio.clip.fadeOut)));

                        const float declick = useDeclick
                            ? declickGain(elapsedOutSamples, std::max(0.0, effEnd - clampedPos), inc,
                                          sampleRate, effSpan, loopEnabled, s.declickMode)
                            : 1.0f;

                        const float scale = std::clamp(clipFade, 0.0f, 1.0f) * declick * envVol;
                        leftVal *= scale;
                        rightVal *= scale;

                        if (useArt && s.instrument.filterEnabled)
                        {
                            const float cutoff = std::clamp(s.instrument.filterCutoff + modXOffset, 0.0f, 1.0f);
                            const float res = std::clamp(s.instrument.filterResonance + modYOffset, 0.0f, 1.0f);
                            leftVal = applySvfSample(leftVal, 0, filterState.ic1, filterState.ic2,
                                                     s.instrument.filterType, cutoff, res, sampleRate);
                            rightVal = applySvfSample(rightVal, 1, filterState.ic1, filterState.ic2,
                                                      s.instrument.filterType, cutoff, res, sampleRate);
                        }

                        Stereo level { leftVal, rightVal };
                        MixSettings effectiveMix = audio.samplerMix;
                        if (std::abs(envPanOffset) > 1.0e-5f)
                            effectiveMix.pan = std::clamp(effectiveMix.pan + envPanOffset, -1.0f, 1.0f);
                        level.apply(effectiveMix, s.circularPan);
                        clipMix->left[bus][f] += level.left;
                        clipMix->right[bus][f] += level.right;
                    }
                    filterState.lastBeat = beat + endFrame * step;
                }
                else
                {
                    const auto sourceRate = audio.stream->sampleRate();
                    double stretchFactor = 1.0;
                    if (s.usesRealtimeStretch())
                    {
                        if (s.stretchTimeBeats > 0.0 && current->bpm > 0.0 && audio.sourceAssetFrames > 0.0)
                        {
                            const double targetSec = s.stretchTimeBeats * 60.0 / current->bpm;
                            const double rawSec = audio.sourceAssetFrames / sourceRate;
                            if (targetSec > 1.0e-5)
                                stretchFactor *= (rawSec / targetSec);
                        }
                        if (s.stretchMul > 0.0f)
                            stretchFactor /= std::max(0.05, static_cast<double>(s.stretchMul));
                    }
                    const double inc = (sourceRate / sampleRate) * std::exp2(basePitchSemis / 12.0) * stretchFactor;
                    const double elapsedSec = std::max(0.0, beat + startFrame * step - audio.start) * 60.0 / current->bpm;
                    const double startOffsetFrames = std::clamp(static_cast<double>(s.startOffset), 0.0, 0.999)
                        * static_cast<double>(audio.clip.sourceLength);
                    const double sourceFrame = static_cast<double>(audio.clip.sourceStart) + startOffsetFrames
                        + elapsedSec * sampleRate * inc;

                    std::fill_n(clipMix->clipScratchLeft.begin(), mixCount, 0.0f);
                    std::fill_n(clipMix->clipScratchRight.begin(), mixCount, 0.0f);
                    if (!audio.stream->mix(clipMix->clipScratchLeft.data(), clipMix->clipScratchRight.data(),
                                           mixCount, sourceFrame, inc, audio.clip))
                        missed = true;

                    auto& filterState = findClipFilter(audio.clip.id, beat + startFrame * step);
                    for (int i = 0; i < mixCount; ++i)
                    {
                        float l = clipMix->clipScratchLeft[i];
                        float r = clipMix->clipScratchRight[i];
                        if (s.instrument.filterEnabled)
                        {
                            l = applySvfSample(l, 0, filterState.ic1, filterState.ic2, s.instrument.filterType,
                                               s.instrument.filterCutoff, s.instrument.filterResonance, sampleRate);
                            r = applySvfSample(r, 1, filterState.ic1, filterState.ic2, s.instrument.filterType,
                                               s.instrument.filterCutoff, s.instrument.filterResonance, sampleRate);
                        }
                        Stereo level { l, r };
                        level.apply(audio.samplerMix, s.circularPan);
                        clipMix->left[bus][startFrame + i] += level.left;
                        clipMix->right[bus][startFrame + i] += level.right;
                    }
                    filterState.lastBeat = beat + endFrame * step;
                }
            }
        }

        const auto mixVoice = [&](Voice& voice, int frame, float fade)
        {
            const auto& audio = voice.sample->audio;
            const int numSamples = audio.getNumSamples();
            const auto& channel = current->channels[voice.channel];
            const auto& s = channel.sampler;

            const double hostBpm = current != nullptr ? current->bpm : 120.0;
            double currentInc = voice.isSampler
                ? computeSamplerIncrement(voice, channel, sampleRate, hostBpm)
                : voice.increment;
            voice.baseIncrement = currentInc;
            voice.increment = currentInc;
            float envVol = 1.0f;
            float envPanOffset = 0.0f;
            float modXOffset = 0.0f;
            float modYOffset = 0.0f;
            const bool useArt = voice.isSampler && s.hasInstrumentArticulation();
            if (useArt)
            {
                const double elapsedMs = (voice.elapsedSamples / std::max(1000.0, voice.sampleRate)) * 1000.0;
                const double relMs = (voice.releaseElapsedSamples / std::max(1000.0, voice.sampleRate)) * 1000.0;
                const auto& ins = s.instrument;

                if (ins.volume.env.enabled)
                    envVol *= evalDahdsr(ins.volume.env, elapsedMs, voice.released, relMs);
                if (ins.volume.lfo.enabled)
                    envVol *= std::clamp(1.0f + evalLfo(ins.volume.lfo, elapsedMs, current->bpm), 0.0f, 2.0f);

                if (ins.pan.env.enabled)
                    envPanOffset += (evalDahdsr(ins.pan.env, elapsedMs, voice.released, relMs) - 0.5f) * 2.0f * ins.pan.env.amount;
                if (ins.pan.lfo.enabled)
                    envPanOffset += evalLfo(ins.pan.lfo, elapsedMs, current->bpm);

                double pitchShiftSemi = 0.0;
                if (ins.pitch.env.enabled)
                    pitchShiftSemi += static_cast<double>(evalDahdsr(ins.pitch.env, elapsedMs, voice.released, relMs) * ins.pitch.env.amount) * 12.0;
                if (ins.pitch.lfo.enabled)
                    pitchShiftSemi += static_cast<double>(evalLfo(ins.pitch.lfo, elapsedMs, current->bpm)) * 12.0;
                if (std::abs(pitchShiftSemi) > 1.0e-4)
                    currentInc *= std::exp2(pitchShiftSemi / 12.0);

                if (ins.modX.env.enabled)
                    modXOffset += evalDahdsr(ins.modX.env, elapsedMs, voice.released, relMs) * ins.modX.env.amount;
                if (ins.modX.lfo.enabled)
                    modXOffset += evalLfo(ins.modX.lfo, elapsedMs, current->bpm);

                if (ins.modY.env.enabled)
                    modYOffset += evalDahdsr(ins.modY.env, elapsedMs, voice.released, relMs) * ins.modY.env.amount;
                if (ins.modY.lfo.enabled)
                    modYOffset += evalLfo(ins.modY.lfo, elapsedMs, current->bpm);
            }

            float declick = 1.0f;
            if (voice.isSampler)
            {
                const bool trimmedOrOffset = s.tools.smpStart > 0.0f || s.tools.smpLength < 1.0f || s.startOffset > 0.0f;
                if (voice.declickMode != DeclickMode::outOnlyNoBleeding || trimmedOrOffset)
                {
                    const double remainingSrc = std::max(0.0, voice.endFrame - voice.position);
                    declick = declickGain(voice.elapsedSamples, remainingSrc, std::abs(currentInc),
                                          voice.sampleRate, voice.endFrame - voice.startFrame, voice.loop, voice.declickMode);
                }
            }

            if (voice.chokeStep > 0.0f)
                voice.chokeFade = std::max(0.0f, voice.chokeFade - voice.chokeStep);

            const double phase = voice.isTone
                ? std::fmod(voice.position, static_cast<double>(numSamples))
                : std::clamp(voice.position, 0.0, static_cast<double>(std::max(0, numSamples - 1)));

            const float totalFade = fade * declick * envVol * voice.chokeFade;
            float leftVal = hermiteReadSample(audio.getReadPointer(0), numSamples, phase) * voice.leftGain * totalFade;
            float rightVal = hermiteReadSample(audio.getReadPointer(audio.getNumChannels() - 1), numSamples, phase) * voice.rightGain * totalFade;

            if (useArt && s.instrument.filterEnabled)
            {
                const float cutoff = std::clamp(s.instrument.filterCutoff + modXOffset, 0.0f, 1.0f);
                const float resonance = std::clamp(s.instrument.filterResonance + modYOffset, 0.0f, 1.0f);
                leftVal = applySvfSample(leftVal, 0, voice.svfIc1, voice.svfIc2,
                                         s.instrument.filterType, cutoff, resonance, voice.sampleRate);
                rightVal = applySvfSample(rightVal, 1, voice.svfIc1, voice.svfIc2,
                                          s.instrument.filterType, cutoff, resonance, voice.sampleRate);
            }

            Stereo level { leftVal, rightVal };
            MixSettings effectiveMix = channel.mix;
            if (std::abs(envPanOffset) > 1.0e-5f)
                effectiveMix.pan = std::clamp(effectiveMix.pan + envPanOffset, -1.0f, 1.0f);
            level.apply(effectiveMix, !voice.isTone && s.circularPan);

            const auto bus = static_cast<std::size_t>(channel.destination);
            if (current->directInputs[bus])
            {
                clipMix->left[bus][frame] += level.left;
                clipMix->right[bus][frame] += level.right;
            }

            voice.elapsedSamples += 1.0;
            if (voice.released)
                voice.releaseElapsedSamples += 1.0;

            if (voice.isTone)
            {
                voice.position += currentInc;
            }
            else if (voice.loop)
            {
                voice.position += currentInc * static_cast<double>(voice.direction);
                const double span = std::max(1.0, voice.loopEndFrame - voice.loopStartFrame);
                if (voice.pingPong)
                {
                    if (voice.direction > 0 && voice.position >= voice.loopEndFrame)
                    {
                        voice.position = voice.loopEndFrame - std::fmod(voice.position - voice.loopEndFrame, span);
                        voice.direction = -1;
                    }
                    else if (voice.direction < 0 && voice.position <= voice.loopStartFrame)
                    {
                        voice.position = voice.loopStartFrame + std::fmod(voice.loopStartFrame - voice.position, span);
                        voice.direction = 1;
                    }
                }
                else if (voice.position >= voice.loopEndFrame)
                {
                    voice.position = voice.loopStartFrame + std::fmod(voice.position - voice.loopStartFrame, span);
                }
            }
            else
            {
                voice.position += currentInc;
            }
        };

        int activeFrames = 0;
        int recStartFrame = 0;
        bool metroMixedInBlock = false;
        for (int frame = 0; frame < count; ++frame)
        {
            if (playing && precountBeatsLeft > 0.0)
            {
                ++activeFrames;
                if (!isRender && precountElapsed + epsilon >= precountNextClickBeat)
                {
                    const bool isDownbeat = (precountSubBeat % metro.timeSigNum) == 0;
                    triggerMetronomeVoice(metronomeBank.sampleFor(metro.preset), sampleRate, isDownbeat);
                    ++precountSubBeat;
                    precountNextClickBeat += metroBeatStep;
                }
                precountElapsed += step;
                precountBeatsLeft -= step;
                if (precountBeatsLeft <= epsilon)
                {
                    precountBeatsLeft = 0.0;
                    recStartFrame = frame + 1;
                    const double shifted = beat - syncPhaseOffset;
                    const double nearestBeat = std::round(shifted / metroBeatStep) * metroBeatStep;
                    const auto currentIdx = static_cast<std::int64_t>(std::floor((shifted + epsilon) / metroBeatStep));
                    metroLastBeatIndex = std::abs(shifted - nearestBeat) < 1.0e-5 ? currentIdx - 1 : currentIdx;
                    if (beat > 0.0 && offset == 0)
                        restoreAtPlayhead(!restoreVoices);
                }
            }
            else
            {
                if (playing && beat + epsilon >= end && !song)
                {
                    beat = std::max(0.0, beat - end);
                    if (take != 0)
                        recordingLoopOffset += end;
                    beatRemainder = 0.0;
                    eventIndex = 0;
                }
                if (playing && (!song || recActive || beat + epsilon < end))
                {
                    if (recActive && precountBeatsLeft <= 0.0 && !recSession->hasStartBeat.load(std::memory_order_relaxed))
                    {
                        recSession->actualStartBeat.store(beat, std::memory_order_release);
                        recSession->hasStartBeat.store(true, std::memory_order_release);
                    }
                    ++activeFrames;
                    const double shifted = beat - syncPhaseOffset;
                    const auto beatIdx = static_cast<std::int64_t>(std::floor((shifted + epsilon) / metroBeatStep));
                    if (metro.enabled && !isRender)
                    {
                        if (!wasMetroEnabled)
                        {
                            const double nearestBeat = std::round(shifted / metroBeatStep) * metroBeatStep;
                            if (std::abs(shifted - nearestBeat) >= 1.0e-5)
                                metroLastBeatIndex = beatIdx;
                        }
                        if (beatIdx != metroLastBeatIndex)
                        {
                            metroLastBeatIndex = beatIdx;
                            const int beatInBar = static_cast<int>(((beatIdx % metro.timeSigNum) + metro.timeSigNum) % metro.timeSigNum);
                            triggerMetronomeVoice(metronomeBank.sampleFor(metro.preset), sampleRate, beatInBar == 0);
                        }
                    }
                    else
                    {
                        metroLastBeatIndex = beatIdx;
                    }
                    wasMetroEnabled = metro.enabled;

                    for (std::size_t i = 0; i < midiVoiceCount;)
                    {
                        auto& voice = midiVoices[i];
                        voice.remaining -= step;
                        if (voice.remaining <= epsilon)
                        {
                            if (auto& runtime = current->channels[voice.channel].instrument.runtime;
                                runtime && (voice.token != 0 || liveMidiCounts[voice.channel][static_cast<std::size_t>(voice.pitch)] == 0))
                                runtime->note(voice.pitch, 0.0f, frame, voice.token);
                            voice = midiVoices[--midiVoiceCount];
                        }
                        else
                            ++i;
                    }

                    if (song)
                    {
                        for (std::size_t i = 0; i < patternCount; ++i)
                        {
                            auto& cursor = clipMix->patterns[i];
                            while (cursor.next != cursor.end && cursor.offset + cursor.next->beat <= beat + epsilon)
                                trigger(*cursor.next++, sampleRate, 0.0, frame);
                        }
                    }
                    else
                        while (eventIndex < events->size() && (*events)[eventIndex].beat <= beat + epsilon)
                            trigger((*events)[eventIndex++], sampleRate, 0.0, frame);

                    for (std::size_t i = 0; i < activeVoices;)
                    {
                        auto& voice = voices[i];
                        const auto& audio = voice.sample->audio;
                        const auto& chSampler = current->channels[voice.channel].sampler;
                        const bool hasEnvRelease = voice.isSampler && chSampler.instrument.volume.env.enabled
                            && chSampler.instrument.volume.env.releaseMs > 0.0f;
                        if (voice.remainingBeats <= epsilon && hasEnvRelease && !voice.released)
                        {
                            voice.released = true;
                            voice.releaseElapsedSamples = 0.0;
                        }
                        const bool envReleaseDone = voice.released
                            && voice.releaseElapsedSamples >= static_cast<double>(chSampler.instrument.volume.env.releaseMs) * 0.001 * sampleRate;
                        if (voice.chokeFade <= 0.0f
                            || (!voice.loop && voice.position >= audio.getNumSamples())
                            || (voice.remainingBeats <= epsilon && (!hasEnvRelease || envReleaseDone)))
                        {
                            voice = voices[--activeVoices];
                            continue;
                        }

                        const auto fade = voice.isTone ? static_cast<float>(std::min({ 1.0,
                            voice.position / (voice.increment * sampleRate * 0.004), voice.remainingBeats / (step * sampleRate * 0.007) })) : 1.0f;
                        mixVoice(voice, frame, fade);
                        voice.remainingBeats -= step;
                        ++i;
                    }

                    previousFrameBeat = beat;
                    // Compensate rounding across long arrangements so tick crossings stay aligned.
                    const auto increment = step - beatRemainder;
                    const auto nextBeat = beat + increment;
                    beatRemainder = (nextBeat - beat) - increment;
                    beat = nextBeat;
                }
            }

            if (!isRender)
            {
                float metroSum = 0.0f;
                bool anyMetro = false;
                for (auto& mv : metronomeVoices)
                {
                    if (!mv.active)
                        continue;
                    const int numSamples = mv.sample->audio.getNumSamples();
                    if (mv.position >= numSamples)
                    {
                        mv.active = false;
                        continue;
                    }
                    metroSum += hermiteSample(mv.sample->audio.getReadPointer(0), numSamples, mv.position) * mv.gain;
                    mv.position += mv.increment;
                    if (mv.position >= numSamples)
                        mv.active = false;
                    anyMetro = true;
                }
                if (anyMetro)
                {
                    const float clipped = applyMetronomeGainAndClip(metroSum, metro.gainDb);
                    clipMix->metroLeft[frame] = clipped;
                    clipMix->metroRight[frame] = clipped;
                    metroMixedInBlock = true;
                }
            }
        }

        if (monitoring)
            for (auto& liveVoice : liveVoices)
            {
                auto& voice = liveVoice.sample;
                if (voice.sample == nullptr)
                    continue;
                for (int frame = 0; frame < count; ++frame)
                {
                    const auto held = liveVoice.note.source != 0;
                    if (voice.chokeFade <= 0.0f
                        || (!voice.loop && voice.position >= voice.sample->audio.getNumSamples())
                        || (!held && liveVoice.releaseSeconds <= 0.0))
                    {
                        liveVoice = {};
                        break;
                    }
                    const auto attack = voice.isTone ? std::min(1.0, voice.position / (voice.increment * sampleRate * 0.004)) : 1.0;
                    const bool customEnvRel = voice.isSampler && voice.channel < current->channels.size()
                        && current->channels[voice.channel].sampler.instrument.volume.env.enabled;
                    const auto release = (held || customEnvRel) ? 1.0 : liveVoice.releaseSeconds / 0.007;
                    mixVoice(voice, frame, static_cast<float>(attack * release));
                    if (!held)
                        liveVoice.releaseSeconds -= 1.0 / sampleRate;
                }
            }

        const bool instrumentTail = live && current && !sendPanic && !playing
            && std::any_of(current->channels.begin(), current->channels.end(), [](const auto& channel)
                { return channel.instrument.runtime && channel.instrument.runtime->hasHexionTail(); });
        const bool anyExtMonitoring = current != nullptr && extInputEnabled && input != nullptr && inputChannels > 0
            && std::any_of(current->buses.begin(), current->buses.end(), [](const Bus& b)
            {
                return b.inputBinding.hasExternalInput()
                    && (b.inputBinding.monitorMode == MonitorMode::on
                        || (b.inputBinding.monitorMode == MonitorMode::whenArmed && b.inputBinding.recordArmed));
            });
        const int mixFrames = (monitoring || instrumentTail || metroMixedInBlock || anyExtMonitoring) ? count : activeFrames;
        if (current)
        {
            const auto previewBus = static_cast<std::size_t>(
                juce::isPositiveAndBelow(metro.previewBus, static_cast<int>(busCount)) ? metro.previewBus : 0);
            if (metroMixedInBlock && mixFrames > 0)
            {
                if (current->activeBuses[previewBus])
                {
                    juce::FloatVectorOperations::add(clipMix->left[previewBus].data(), clipMix->metroLeft.data(), mixFrames);
                    juce::FloatVectorOperations::add(clipMix->right[previewBus].data(), clipMix->metroRight.data(), mixFrames);
                }
                else if (!current->buses[previewBus].muted && current->activeBuses[0])
                {
                    juce::FloatVectorOperations::add(clipMix->left[0].data(), clipMix->metroLeft.data(), mixFrames);
                    juce::FloatVectorOperations::add(clipMix->right[0].data(), clipMix->metroRight.data(), mixFrames);
                }
            }
            for (const auto& channel : current->channels)
                if (const auto& processor = channel.instrument.runtime; processor && (mixFrames > 0 || sendPanic))
                {
                    auto& left = clipMix->instrumentLeft;
                    auto& right = clipMix->instrumentRight;
                    std::fill_n(left.begin(), count, 0.0f);
                    std::fill_n(right.begin(), count, 0.0f);
                    processor->process(left.data(), right.data(), count, sampleRate, effectiveBpm,
                                       blockBeat, playing, channel.instrument, true);
                    const auto bus = static_cast<std::size_t>(channel.destination);
                    if (!current->directInputs[bus])
                        continue;
                    for (int frame = 0; frame < mixFrames; ++frame)
                    {
                        Stereo signal { left[frame], right[frame] };
                        signal.apply(channel.mix);
                        clipMix->left[bus][frame] += signal.left;
                        clipMix->right[bus][frame] += signal.right;
                    }
                }

            const bool canRecordAudio = recActive && playing && precountBeatsLeft <= 0.0;
            for (const auto index : current->busOrder)
            {
                const auto bus = static_cast<std::size_t>(index);
                DiskRecorderStream* recStream = canRecordAudio ? recSession->streams[bus] : nullptr;
                const auto& settings = current->buses[bus];
                const auto& binding = settings.inputBinding;
                const bool busShouldProcess = current->activeBuses[bus] || (recStream != nullptr);

                bool extValid = false;
                if (binding.hasExternalInput() && (busShouldProcess || binding.alwaysMeterExt))
                {
                    extValid = extractExternalInput(input, inputChannels, offset, count,
                                                    extInputEnabled, extInputMask, binding,
                                                    clipMix->extLeft.data(), clipMix->extRight.data());
                    const bool shouldMonitorForMeter = extValid
                        && (binding.monitorMode == MonitorMode::on
                            || (binding.monitorMode == MonitorMode::whenArmed && binding.recordArmed));
                    if (extValid && (binding.alwaysMeterExt || binding.recordArmed || shouldMonitorForMeter))
                    {
                        for (int frame = 0; frame < count; ++frame)
                        {
                            extPeaks[bus].left = std::max(extPeaks[bus].left, std::abs(clipMix->extLeft[frame]));
                            extPeaks[bus].right = std::max(extPeaks[bus].right, std::abs(clipMix->extRight[frame]));
                        }
                    }
                    if (recStream != nullptr && binding.pickup == RecordingPickup::ext)
                        recStream->pushBlock(clipMix->extLeft.data() + recStartFrame,
                                             clipMix->extRight.data() + recStartFrame,
                                             count - recStartFrame);
                }

                if (!busShouldProcess || mixFrames == 0)
                    continue;

                const bool hasInternal = current->hasInternalInput[bus];
                const bool shouldMonitor = extValid
                    && (binding.monitorMode == MonitorMode::on
                        || (binding.monitorMode == MonitorMode::whenArmed && binding.recordArmed));
                if (!hasInternal && !shouldMonitor && recStream == nullptr
                    && !(metroMixedInBlock && bus == previewBus))
                    continue;

                auto& left = clipMix->left[bus];
                auto& right = clipMix->right[bus];
                if (shouldMonitor)
                {
                    juce::FloatVectorOperations::add(left.data(), clipMix->extLeft.data(), mixFrames);
                    juce::FloatVectorOperations::add(right.data(), clipMix->extRight.data(), mixFrames);
                }

                if (settings.swapStereo)
                    std::swap_ranges(left.begin(), left.begin() + mixFrames, right.begin());
                if (settings.invertPolarity)
                    for (int frame = 0; frame < mixFrames; ++frame)
                    {
                        left[frame] = -left[frame];
                        right[frame] = -right[frame];
                    }
                if (recStream != nullptr && binding.pickup == RecordingPickup::mix)
                    recStream->pushBlock(left.data() + recStartFrame,
                                         right.data() + recStartFrame,
                                         mixFrames - recStartFrame);
                if (!settings.bypassEffects)
                    for (const auto& effect : settings.effects)
                        if (effect.runtime && !effect.bypass)
                        {
                            plugins::DetectorInput detector;
                            if (effect.sidechainSource >= 0)
                            {
                                const auto source = static_cast<std::size_t>(effect.sidechainSource);
                                detector = { clipMix->left[source].data(), clipMix->right[source].data() };
                            }
                            effect.runtime->beginMidi(false);
                            effect.runtime->process(left.data(), right.data(), mixFrames, sampleRate, effectiveBpm,
                                                    blockBeat, playing, effect, false, detector);
                        }
                if (recStream != nullptr && binding.pickup == RecordingPickup::fx)
                    recStream->pushBlock(left.data() + recStartFrame,
                                         right.data() + recStartFrame,
                                         mixFrames - recStartFrame);
                clipMix->equalizers[bus].process(left.data(), right.data(), mixFrames, settings.trackEQ, sampleRate);
                if (recStream != nullptr && binding.pickup == RecordingPickup::eq)
                    recStream->pushBlock(left.data() + recStartFrame,
                                         right.data() + recStartFrame,
                                         mixFrames - recStartFrame);
                const auto gain = settings.muted ? 0.0f : settings.gain;
                const auto angle = (settings.pan + 1.0f) * (std::numbers::pi_v<float> / 4.0f);
                const auto leftGain = gain * (settings.circularPan ? std::max(0.0f, std::cos(angle)) : 1.0f - std::max(0.0f, settings.pan));
                const auto rightGain = gain * (settings.circularPan ? std::sin(angle) : 1.0f + std::min(0.0f, settings.pan));
                for (int frame = 0; frame < mixFrames; ++frame)
                {
                    if (settings.stereoWidth != 1.0f)
                    {
                        const auto mid = 0.5f * (left[frame] + right[frame]);
                        const auto side = 0.5f * (left[frame] - right[frame]) * settings.stereoWidth;
                        left[frame] = mid + side;
                        right[frame] = mid - side;
                    }
                    left[frame] *= leftGain;
                    right[frame] *= rightGain;
                    peaks[bus].left = std::max(peaks[bus].left, std::abs(left[frame]));
                    peaks[bus].right = std::max(peaks[bus].right, std::abs(right[frame]));
                }
                if (recStream != nullptr && binding.pickup == RecordingPickup::lvl)
                    recStream->pushBlock(left.data() + recStartFrame,
                                         right.data() + recStartFrame,
                                         mixFrames - recStartFrame);
                if (current->activeBuses[bus])
                    for (const auto& send : current->audibleSends[bus])
                    {
                        const auto destination = static_cast<std::size_t>(send.destination);
                        juce::FloatVectorOperations::addWithMultiply(clipMix->left[destination].data(), left.data(), send.gain, mixFrames);
                        juce::FloatVectorOperations::addWithMultiply(clipMix->right[destination].data(), right.data(), send.gain, mixFrames);
                    }
            }
        }

        for (int frame = 0; frame < count; ++frame)
        {
            const auto gain = smoothedOutputGain.getNextValue();
            const auto left = frame < mixFrames ? clipMix->left[0][frame] * gain : 0.0f;
            const auto right = frame < mixFrames ? clipMix->right[0][frame] * gain : 0.0f;
            for (int channel = 0; channel < outputChannels; ++channel)
                if (output[channel] != nullptr)
                {
                    const auto value = outputChannels == 1 ? (left + right) * 0.5f : channel % 2 == 0 ? left : right;
                    output[channel][offset + frame] = std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
                }
        }
    }

    if (song && !recActive && (requested & playingBit) != 0 && precountBeatsLeft <= 0.0 && (end <= 0.0 || beat + epsilon >= end))
    {
        auto expected = requested;
        if (command.compare_exchange_strong(expected, requested & ~playingBit))
        {
            if (!beyondSongEnd)
                beat = 0.0;
            beatRemainder = 0.0;
            previousFrameBeat = beat - 2.0 * epsilon;
            activeVoices = 0;
            nextVoice = 0;
            panicMidi = true;
        }
    }
    if (missed)
        underruns.fetch_add(1, std::memory_order_relaxed);
    if (take != 0)
        live->setRecordedThrough(beat + recordingLoopOffset);

    const auto decay = static_cast<float>(std::exp(-static_cast<double>(frames) / (sampleRate * 0.2)));
    const auto update = [decay](auto& meter, float peak, bool active)
    {
        meter.store(active ? std::max(peak, meter.load(std::memory_order_relaxed) * decay) : 0.0f, std::memory_order_relaxed);
    };
    for (std::size_t bus = 0; bus < meters.size(); ++bus)
    {
        update(meters[bus].left, peaks[bus].left, bus < busCount);
        update(meters[bus].right, peaks[bus].right, bus < busCount);
        update(extMeters[bus].left, extPeaks[bus].left, bus < busCount);
        update(extMeters[bus].right, extPeaks[bus].right, bus < busCount);
    }
    if ((command.load() & ~(playingBit | songBit)) == (requested & ~(playingBit | songBit)))
        displayBeat.store(beat);
    inPrecount.store(playing && precountBeatsLeft > 0.0, std::memory_order_release);
    precountRemaining.store(playing ? precountBeatsLeft : 0.0, std::memory_order_release);
}
}
