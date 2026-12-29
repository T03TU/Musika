// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "HostedProcessor.h"
#include <algorithm>
#include <cstring>
#include <thread>

namespace musika::plugins
{
using engine::ProcessorKind;

namespace
{
template <typename EventT>
void sortAndClampEvents(EventT* data, std::size_t count, int frames) noexcept
{
    if (count == 0)
        return;
    const int maxFrame = std::max(0, frames - 1);
    data[0].frame = std::clamp(data[0].frame, 0, maxFrame);
    for (std::size_t i = 1; i < count; ++i)
    {
        auto ev = data[i];
        ev.frame = std::clamp(ev.frame, 0, maxFrame);
        std::size_t j = i;
        while (j > 0 && data[j - 1].frame > ev.frame)
        {
            data[j] = data[j - 1];
            --j;
        }
        data[j] = ev;
    }
}

std::uint64_t hashBytes(std::uint64_t h, const void* data, std::size_t len) noexcept
{
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < len; ++i)
    {
        h ^= static_cast<std::uint64_t>(bytes[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

std::uint64_t kinetikAudioSetSignature(const kinetik::Patch& patch, double rate) noexcept
{
    std::uint64_t h = 14695981039346656037ULL;
    const auto rateBits = static_cast<std::int64_t>(std::llround(rate * 100.0));
    h = hashBytes(h, &rateBits, sizeof(rateBits));
    for (int i = 0; i < kinetik::totalPads; ++i)
    {
        const auto& pad = patch.pads[static_cast<std::size_t>(i)];
        const auto* variant = pad.activeVariant();
        const unsigned char sep = static_cast<unsigned char>(i);
        h = hashBytes(h, &sep, 1);
        if (variant == nullptr)
        {
            const unsigned char emptyTag = 0;
            h = hashBytes(h, &emptyTag, 1);
            continue;
        }
        const auto& src = variant->sourcePath.isNotEmpty() ? variant->sourcePath : variant->builtinId;
        const unsigned char kindTag = variant->sourcePath.isNotEmpty() ? 1 : 2;
        h = hashBytes(h, &kindTag, 1);
        const auto utf8 = src.toRawUTF8();
        h = hashBytes(h, utf8, std::strlen(utf8));
    }
    return h == 0 ? 1ULL : h;
}
} // namespace

class HostedProcessor::ParameterListener final : public juce::AudioProcessorParameter::Listener
{
public:
    explicit ParameterListener(HostedProcessor& owner) noexcept : owner(owner) {}

    void parameterValueChanged(int parameterIndex, float newValue) override
    {
        if (!owner.applyingAutomation.load(std::memory_order_acquire))
        {
            owner.lastTweakedParam.store(parameterIndex, std::memory_order_relaxed);
            owner.lastTweakedVal.store(newValue, std::memory_order_relaxed);
            owner.lastTweakedSeq.fetch_add(1, std::memory_order_release);
        }
    }

    void parameterGestureChanged(int, bool) override {}

private:
    HostedProcessor& owner;
};

HostedProcessor::HostedProcessor(ProcessorKind kind)
{
    if (!engine::effectParameters(kind).empty())
        builtIn = std::make_unique<EffectDSP>(kind);
}

std::shared_ptr<HostedProcessor> HostedProcessor::create(const engine::ProcessorSlot& slot,
                                                         PluginManager* manager, double rate, bool offline,
                                                         juce::String& error)
{
    auto runtime = std::shared_ptr<HostedProcessor>(new HostedProcessor(slot.kind));
    runtime->offlineInstance = offline;
    if (slot.kind == ProcessorKind::hexion)
    {
        if (!slot.hexionPatch)
        {
            error = "Missing Hexion patch.";
            return {};
        }
        runtime->hexionInstrument = std::make_unique<HexionRuntime>();
    }
    if (slot.kind == ProcessorKind::octaform)
    {
        if (!slot.octaformPatch)
        {
            error = "Missing Octaform patch.";
            return {};
        }
        runtime->octaformInstrument = std::make_unique<OctaformRuntime>();
    }
    if (slot.kind == ProcessorKind::kinetik)
    {
        if (!slot.kinetikPatch)
        {
            error = "Missing Kinetik patch.";
            return {};
        }
        runtime->kinetikInstrument = std::make_unique<KinetikRuntime>();
        runtime->kinetikInstrument->initialPatch = slot.kinetikPatch;
    }
    if (slot.kind == ProcessorKind::vst3)
    {
        auto xml = juce::parseXML(slot.description);
        juce::PluginDescription description;
        if (xml == nullptr || !description.loadFromXml(*xml) || description.pluginFormatName != "VST3")
        {
            error = "Invalid VST3 description.";
            return {};
        }
        const auto known = manager != nullptr ? manager->getKnownPlugins().getTypeForIdentifierString(description.createIdentifierString())
                                              : std::unique_ptr<juce::PluginDescription>();
        if (!known || known->fileOrIdentifier != description.fileOrIdentifier || known->isInstrument != description.isInstrument)
        {
            error = "Scan the plugin's folder to use " + description.name + ".";
            return {};
        }
        runtime->instance = manager->createPluginInstance(*known, rate, blockSize, error);
        if (!runtime->instance)
            return {};

        auto& plugin = *runtime->instance;
        plugin.disableNonMainBuses();
        auto layout = plugin.getBusesLayout();
        if (!layout.inputBuses.isEmpty())
            layout.inputBuses.getReference(0) = description.isInstrument ? juce::AudioChannelSet::disabled()
                                                                      : juce::AudioChannelSet::stereo();
        if (!layout.outputBuses.isEmpty())
            layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
        plugin.setBusesLayout(layout);
        if (plugin.getTotalNumInputChannels() > 2 || plugin.getTotalNumOutputChannels() > 2
            || plugin.getTotalNumOutputChannels() == 0 || (!description.isInstrument && plugin.getTotalNumInputChannels() == 0))
        {
            error = "This VST3 needs an unsupported audio bus layout.";
            return {};
        }
        plugin.setNonRealtime(offline);
        plugin.setPlayHead(runtime.get());
        juce::MemoryBlock state;
        if (slot.state.isNotEmpty() && state.fromBase64Encoding(slot.state))
            plugin.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        runtime->paramListener = std::make_unique<ParameterListener>(*runtime);
        const auto& params = plugin.getParameters();
        runtime->cachedParams.reserve(static_cast<std::size_t>(params.size()));
        for (auto* param : params)
        {
            runtime->cachedParams.push_back(param);
            if (param != nullptr)
                param->addListener(runtime->paramListener.get());
        }
        runtime->midi.ensureSize(32768);
    }
    runtime->prepare(rate);
    return runtime;
}

HostedProcessor::~HostedProcessor()
{
    if (kinetikInstrument)
    {
        std::lock_guard<std::mutex> lock(kinetikInstrument->loaderMutex);
        if (kinetikInstrument->asyncLoader.joinable())
        {
            kinetikInstrument->asyncLoader.request_stop();
            kinetikInstrument->asyncLoader.join();
        }
    }
    if (instance != nullptr)
    {
        if (paramListener != nullptr)
        {
            for (auto* param : cachedParams)
                if (param != nullptr)
                    param->removeListener(paramListener.get());
            paramListener.reset();
        }
        cachedParams.clear();
        if (preparedRate > 0.0)
        {
            instance->setPlayHead(nullptr);
            instance->releaseResources();
        }
    }
}

void HostedProcessor::prepare(double rate)
{
    if (!std::isfinite(rate) || rate <= 0.0 || rate == preparedRateAtomic.load(std::memory_order_acquire))
        return;
    const juce::ScopedLock lock(configuration);
    if (rate == preparedRate)
        return;
    if (instance)
    {
        if (preparedRate > 0.0)
            instance->releaseResources();
        instance->setRateAndBufferSizeDetails(rate, blockSize);
        instance->prepareToPlay(rate, blockSize);
        preparedRate = rate;
        preparedRateAtomic.store(rate, std::memory_order_release);
        return;
    }

    int expected = 0;
    while (!nonVstState.compare_exchange_weak(expected, -1, std::memory_order_acquire, std::memory_order_relaxed))
    {
        expected = 0;
        std::this_thread::yield();
    }
    if (builtIn)
        builtIn->prepare(rate, blockSize);
    else if (hexionInstrument)
    {
        hexionInstrument->synth.prepare(rate);
        hexionActive.store(false, std::memory_order_relaxed);
        if (preparedRate > 0.0)
            reprepareMidi.store(true, std::memory_order_release);
    }
    else if (octaformInstrument)
    {
        octaformInstrument->synth.prepare(rate, blockSize);
        octaformActive.store(false, std::memory_order_relaxed);
        if (preparedRate > 0.0)
            reprepareMidi.store(true, std::memory_order_release);
    }
    else if (kinetikInstrument)
    {
        kinetikInstrument->synth.prepare(rate, blockSize);
        kinetikActive.store(false, std::memory_order_relaxed);
        if (preparedRate > 0.0)
            reprepareMidi.store(true, std::memory_order_release);
    }
    preparedRate = rate;
    preparedRateAtomic.store(rate, std::memory_order_release);
    nonVstState.store(0, std::memory_order_release);

    if (kinetikInstrument && kinetikInstrument->initialPatch)
    {
        const auto patch = *kinetikInstrument->initialPatch;
        if (offlineInstance)
        {
            reloadKinetikAudioSet(patch, rate, true);
        }
        else if (!kinetikInstrument->synth.audioSet())
        {
            if (patch.isCustomPack)
            {
                auto fallback = kinetik::SampleBankCache::instance().loadAudioSet(kinetik::defaultPatch(), rate);
                kinetikInstrument->synth.setAudioSet(std::move(fallback));
                reloadKinetikAudioSet(patch, rate, false);
            }
            else
            {
                reloadKinetikAudioSet(patch, rate, true);
            }
        }
        else
        {
            reloadKinetikAudioSet(patch, rate, false);
        }
    }
}

juce::String HostedProcessor::saveState()
{
    if (!instance)
        return {};
    const juce::ScopedLock lock(configuration);
    juce::MemoryBlock state;
    instance->getStateInformation(state);
    return state.toBase64Encoding();
}

void HostedProcessor::restoreState(const juce::String& encoded)
{
    juce::MemoryBlock state;
    if (instance && encoded.isNotEmpty() && state.fromBase64Encoding(encoded))
    {
        const juce::ScopedLock lock(configuration);
        applyingAutomation.store(true, std::memory_order_release);
        instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        applyingAutomation.store(false, std::memory_order_release);
    }
}

void HostedProcessor::setAutomatedParameter(int paramIndex, float normalizedValue) noexcept
{
    if (paramIndex < 0 || static_cast<std::size_t>(paramIndex) >= cachedParams.size())
        return;
    auto* param = cachedParams[static_cast<std::size_t>(paramIndex)];
    if (param == nullptr)
        return;
    const juce::ScopedTryLock lock(configuration);
    if (!lock.isLocked())
        return;
    const float clamped = std::isfinite(normalizedValue) ? std::clamp(normalizedValue, 0.0f, 1.0f) : 0.0f;
    applyingAutomation.store(true, std::memory_order_release);
    param->setValue(clamped);
    applyingAutomation.store(false, std::memory_order_release);
}

bool HostedProcessor::beginMidi(bool panic, bool gateTail)
{
    if (hexionInstrument)
    {
        hexionInstrument->count = 0;
        const auto wasReprepared = reprepareMidi.exchange(false, std::memory_order_acquire);
        const auto recovering = std::exchange(recoverMidi, false);
        hexionInstrument->panic = panic || wasReprepared || recovering;
        return hexionInstrument->panic;
    }
    if (octaformInstrument)
    {
        octaformInstrument->count = 0;
        const auto wasReprepared = reprepareMidi.exchange(false, std::memory_order_acquire);
        const auto recovering = std::exchange(recoverMidi, false);
        octaformInstrument->panic = panic || wasReprepared || recovering;
        return octaformInstrument->panic;
    }
    if (kinetikInstrument)
    {
        kinetikInstrument->count = 0;
        const auto wasReprepared = reprepareMidi.exchange(false, std::memory_order_acquire);
        const auto recovering = std::exchange(recoverMidi, false);
        kinetikInstrument->panic = panic || wasReprepared || recovering;
        return kinetikInstrument->panic;
    }
    midi.clear();
    midiEvents = 0;
    const bool recover = std::exchange(recoverMidi, false);
    if ((panic || recover) && instance)
    {
        for (int ch = 1; ch <= 16; ++ch)
        {
            midi.addEvent(juce::MidiMessage::allSoundOff(ch), 0);
            midi.addEvent(juce::MidiMessage::allNotesOff(ch), 0);
        }
        if (panic)
            pendingReset.store(true, std::memory_order_release);
        if (gateTail)
        {
            vstTailGated = true;
            vstGateUntilFrame = -1;
            vstSilentBlocks = 0;
            const double sr = preparedRate > 0.0 ? preparedRate : 48000.0;
            vstDrainBlocksLeft = std::max(1, static_cast<int>(std::ceil(sr * 3.0 / static_cast<double>(blockSize))));
        }
        return true;
    }
    return false;
}

void HostedProcessor::resetDsp() noexcept
{
    if (builtIn)
    {
        int expected = 0;
        if (!nonVstState.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed))
        {
            pendingReset.store(true, std::memory_order_release);
            return;
        }
        pendingReset.store(false, std::memory_order_release);
        builtIn->reset();
        nonVstState.store(0, std::memory_order_release);
        return;
    }
    if (instance)
    {
        pendingReset.store(true, std::memory_order_release);
        const juce::ScopedTryLock lock(configuration);
        if (lock.isLocked() && preparedRate > 0.0 && pendingReset.exchange(false, std::memory_order_acq_rel))
            instance->reset();
    }
}

void HostedProcessor::note(int pitch, float velocity, int frame, std::uint32_t id, float pan,
                           double elapsedBeats, int midiChannel, float modX, float modY, float release,
                           float finePitchSemi, bool isPortamento, float portaFromPitch)
{
    if (hexionInstrument)
    {
        auto& h = *hexionInstrument;
        if (h.count < h.queue.size())
        {
            hexion::NoteEvent ev;
            ev.id = id != 0 ? id : static_cast<std::uint32_t>(pitch + 1);
            ev.pitch = pitch;
            ev.frame = frame;
            ev.velocity = velocity;
            ev.pan = pan;
            ev.elapsedBeats = elapsedBeats;
            ev.modX = modX;
            ev.modY = modY;
            ev.release = release;
            ev.colorGroup = static_cast<std::uint8_t>(std::clamp(midiChannel - 1, 0, 15));
            ev.finePitchSemi = finePitchSemi;
            ev.isSlide = false;
            ev.isPortamento = isPortamento;
            ev.portaFromPitch = portaFromPitch;
            ev.slideDurationSec = 0.055;
            h.queue[h.count++] = ev;
        }
        else
        {
            h.count = 0;
            h.panic = true;
            recoverMidi = true;
        }
        return;
    }
    if (octaformInstrument)
    {
        auto& o = *octaformInstrument;
        if (o.count < o.queue.size())
        {
            octaform::NoteEvent ev;
            ev.id = id != 0 ? id : static_cast<std::uint32_t>(pitch + 1);
            ev.pitch = pitch;
            ev.frame = frame;
            ev.velocity = velocity;
            ev.pan = pan;
            ev.elapsedBeats = elapsedBeats;
            ev.modX = modX;
            ev.modY = modY;
            ev.release = release;
            ev.colorGroup = static_cast<std::uint8_t>(std::clamp(midiChannel - 1, 0, 15));
            ev.finePitchSemi = finePitchSemi;
            ev.isSlide = false;
            ev.isPortamento = isPortamento;
            ev.portaFromPitch = portaFromPitch;
            ev.slideDurationSec = 0.055;
            o.queue[o.count++] = ev;
        }
        else
        {
            o.count = 0;
            o.panic = true;
            recoverMidi = true;
        }
        return;
    }
    if (kinetikInstrument)
    {
        auto& k = *kinetikInstrument;
        if (k.count < k.queue.size())
        {
            kinetik::NoteEvent ev;
            ev.id = id != 0 ? id : static_cast<std::uint32_t>(pitch + 1);
            ev.pitch = pitch;
            ev.frame = frame;
            ev.velocity = velocity;
            ev.pan = pan;
            ev.elapsedBeats = elapsedBeats;
            ev.modX = modX;
            ev.modY = modY;
            ev.release = release;
            ev.colorGroup = static_cast<std::uint8_t>(std::clamp(midiChannel - 1, 0, 15));
            ev.finePitchSemi = finePitchSemi;
            ev.isSlide = false;
            ev.isPortamento = isPortamento;
            ev.portaFromPitch = portaFromPitch;
            ev.slideDurationSec = 0.055;
            k.queue[k.count++] = ev;
        }
        else
        {
            k.count = 0;
            k.panic = true;
            recoverMidi = true;
        }
        return;
    }
    const int ch = std::clamp(midiChannel, 1, 16);
    if (instance && velocity > 0.0f && vstTailGated)
    {
        const int f = std::max(0, frame);
        if (vstGateUntilFrame < 0 || f < vstGateUntilFrame)
            vstGateUntilFrame = f;
    }
    if (++midiEvents <= 2400)
        midi.addEvent(velocity > 0.0f ? juce::MidiMessage::noteOn(ch, pitch, velocity)
                                     : juce::MidiMessage::noteOff(ch, pitch), frame);
}

void HostedProcessor::slide(int pitch, float finePitchSemi, float pan, float modX, float modY,
                            std::uint8_t colorGroup, double durationSec, int frame)
{
    if (hexionInstrument)
    {
        auto& h = *hexionInstrument;
        if (h.count < h.queue.size())
        {
            hexion::NoteEvent ev;
            ev.pitch = pitch;
            ev.frame = frame;
            ev.velocity = 1.0f;
            ev.pan = pan;
            ev.modX = modX;
            ev.modY = modY;
            ev.colorGroup = static_cast<std::uint8_t>(colorGroup & 0x0f);
            ev.finePitchSemi = finePitchSemi;
            ev.isSlide = true;
            ev.slideDurationSec = std::max(0.005, durationSec);
            h.queue[h.count++] = ev;
        }
        return;
    }
    if (octaformInstrument)
    {
        auto& o = *octaformInstrument;
        if (o.count < o.queue.size())
        {
            octaform::NoteEvent ev;
            ev.pitch = pitch;
            ev.frame = frame;
            ev.velocity = 1.0f;
            ev.pan = pan;
            ev.modX = modX;
            ev.modY = modY;
            ev.colorGroup = static_cast<std::uint8_t>(colorGroup & 0x0f);
            ev.finePitchSemi = finePitchSemi;
            ev.isSlide = true;
            ev.slideDurationSec = std::max(0.005, durationSec);
            o.queue[o.count++] = ev;
        }
    }
}

void HostedProcessor::pitchBend(int midiChannel, float semitones, int frame)
{
    if (hexionInstrument || octaformInstrument || kinetikInstrument || !instance)
        return;
    const int ch = std::clamp(midiChannel, 1, 16);
    const float norm = std::clamp(semitones / 12.0f, -1.0f, 1.0f);
    const int wheel = std::clamp(static_cast<int>(std::lround((norm * 0.5f + 0.5f) * 16383.0f)), 0, 16383);
    if (++midiEvents <= 2400)
        midi.addEvent(juce::MidiMessage::pitchWheel(ch, wheel), frame);
}

std::size_t HostedProcessor::copyOctaformScope(float* left, float* right, std::size_t maxFrames) const noexcept
{
    if (!octaformInstrument || left == nullptr || right == nullptr || maxFrames == 0)
        return 0;
    const auto limit = static_cast<int>(std::min<std::size_t>(maxFrames, static_cast<std::size_t>(octaform::scopeCapacity)));
    return static_cast<std::size_t>(octaformInstrument->synth.scope().copyLatest(left, right, limit));
}

const octaform::EngineTelemetry* HostedProcessor::octaformTelemetry() const noexcept
{
    return octaformInstrument ? &octaformInstrument->synth.telemetry() : nullptr;
}

std::size_t HostedProcessor::copyKinetikScope(float* left, float* right, std::size_t maxFrames) const noexcept
{
    if (!kinetikInstrument || left == nullptr || right == nullptr || maxFrames == 0)
        return 0;
    const auto limit = static_cast<int>(std::min<std::size_t>(maxFrames, static_cast<std::size_t>(kinetik::scopeCapacity)));
    return static_cast<std::size_t>(kinetikInstrument->synth.scope().copyLatest(left, right, limit));
}

const kinetik::EngineTelemetry* HostedProcessor::kinetikTelemetry() const noexcept
{
    return kinetikInstrument ? &kinetikInstrument->synth.telemetry() : nullptr;
}

std::shared_ptr<const kinetik::PadAudioSet> HostedProcessor::kinetikAudioSet() const noexcept
{
    return kinetikInstrument ? kinetikInstrument->synth.audioSet() : nullptr;
}

void HostedProcessor::setKinetikAudioSet(std::shared_ptr<const kinetik::PadAudioSet> audioSet) noexcept
{
    if (kinetikInstrument)
        kinetikInstrument->synth.setAudioSet(std::move(audioSet));
}

void HostedProcessor::reloadKinetikAudioSet(const kinetik::Patch& patch, double rate, bool sync)
{
    if (!kinetikInstrument || !std::isfinite(rate) || rate <= 0.0)
        return;
    auto* rt = kinetikInstrument.get();
    const auto sig = kinetikAudioSetSignature(patch, rate);
    const auto gen = rt->reloadGen.fetch_add(1, std::memory_order_acq_rel) + 1;
    rt->requestedAudioSig.store(sig, std::memory_order_release);
    if (sync)
    {
        std::lock_guard<std::mutex> lock(rt->loaderMutex);
        if (rt->asyncLoader.joinable())
        {
            rt->asyncLoader.request_stop();
            rt->asyncLoader.join();
        }
        rt->initialPatch = std::make_shared<const kinetik::Patch>(patch);
        auto audioSet = kinetik::SampleBankCache::instance().loadAudioSet(patch, rate);
        rt->synth.setAudioSet(std::move(audioSet));
        rt->loadedAudioSig.store(sig, std::memory_order_release);
        return;
    }

    auto patchCopy = std::make_shared<const kinetik::Patch>(patch);
    std::lock_guard<std::mutex> lock(rt->loaderMutex);
    rt->initialPatch = patchCopy;
    if (rt->asyncLoader.joinable())
    {
        rt->asyncLoader.request_stop();
        rt->asyncLoader.join();
    }
    rt->asyncLoader = std::jthread([rt, patchCopy, rate, gen, sig](std::stop_token stop)
    {
        auto audioSet = kinetik::SampleBankCache::instance().loadAudioSet(*patchCopy, rate, stop);
        if (!stop.stop_requested() && rt->reloadGen.load(std::memory_order_acquire) == gen)
        {
            rt->synth.setAudioSet(std::move(audioSet));
            rt->loadedAudioSig.store(sig, std::memory_order_release);
        }
    });
}

void HostedProcessor::syncKinetikAudioSet(const kinetik::Patch& patch, double rate, bool sync)
{
    if (!kinetikInstrument || !std::isfinite(rate) || rate <= 0.0)
        return;
    auto* rt = kinetikInstrument.get();
    const auto sig = kinetikAudioSetSignature(patch, rate);
    if (rt->requestedAudioSig.load(std::memory_order_acquire) == sig
        && (!sync || rt->loadedAudioSig.load(std::memory_order_acquire) == sig))
        return;
    reloadKinetikAudioSet(patch, rate, sync);
}

void HostedProcessor::process(float* left, float* right, int frames, double rate, double bpm,
                              double beat, bool playing, const engine::ProcessorSlot& slot, bool instrument,
                              DetectorInput detector) noexcept
{
    if (frames <= 0)
        return;

    if (instance)
    {
        const juce::ScopedTryLock lock(configuration);
        if (!lock.isLocked() || preparedRate != rate)
        {
            recoverMidi = true;
            return;
        }
        const auto mix = instrument ? 1.0f : slot.mix;
        const auto inputs = instance->getTotalNumInputChannels();
        const auto outputs = instance->getTotalNumOutputChannels();
        float* data[] { samples[0].data(), samples[1].data() };
        juce::AudioBuffer<float> block(data, std::max(inputs, outputs), frames);
        block.clear();
        if (inputs == 1)
            for (int i = 0; i < frames; ++i)
                data[0][i] = 0.5f * (left[i] + right[i]);
        else if (inputs == 2)
        {
            block.copyFrom(0, 0, left, frames);
            block.copyFrom(1, 0, right, frames);
        }
        position.setBpm(bpm);
        position.setPpqPosition(beat);
        position.setTimeSignature(juce::AudioPlayHead::TimeSignature { 4, 4 });
        position.setTimeInSamples(static_cast<juce::int64>(beat * 60.0 / bpm * rate));
        position.setIsPlaying(playing);
        if (pendingReset.exchange(false, std::memory_order_acq_rel))
            instance->reset();
        instance->processBlock(block, midi);
        if (vstTailGated)
        {
            if (vstGateUntilFrame >= 0)
            {
                const int start = std::min(vstGateUntilFrame, frames);
                for (int i = start; i < frames; ++i)
                {
                    const auto l = data[0][i];
                    const auto r = data[outputs > 1 ? 1 : 0][i];
                    if (std::isfinite(l) && std::isfinite(r))
                    {
                        left[i] += (l - left[i]) * mix;
                        right[i] += (r - right[i]) * mix;
                    }
                }
                vstTailGated = false;
                vstGateUntilFrame = -1;
                vstDrainBlocksLeft = 0;
                vstSilentBlocks = 0;
                return;
            }

            float peak = 0.0f;
            const int outCh = std::min(outputs, 2);
            for (int ch = 0; ch < outCh; ++ch)
                for (int i = 0; i < frames; ++i)
                    peak = std::max(peak, std::abs(data[ch][i]));

            if (peak < 1.0e-5f)
            {
                if (++vstSilentBlocks >= 16)
                {
                    vstTailGated = false;
                    vstDrainBlocksLeft = 0;
                }
            }
            else
            {
                vstSilentBlocks = 0;
            }
            if (vstDrainBlocksLeft > 0)
                --vstDrainBlocksLeft;
            return;
        }
        for (int i = 0; i < frames; ++i)
        {
            const auto l = data[0][i];
            const auto r = data[outputs > 1 ? 1 : 0][i];
            if (std::isfinite(l) && std::isfinite(r))
            {
                left[i] += (l - left[i]) * mix;
                right[i] += (r - right[i]) * mix;
            }
        }
        return;
    }

    int expected = 0;
    if (!nonVstState.compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed))
    {
        recoverMidi = hexionInstrument != nullptr || octaformInstrument != nullptr || kinetikInstrument != nullptr;
        return;
    }
    struct NonVstGuard
    {
        std::atomic<int>& state;
        ~NonVstGuard() noexcept { state.store(0, std::memory_order_release); }
    } guard { nonVstState };

    if (preparedRateAtomic.load(std::memory_order_acquire) != rate)
    {
        recoverMidi = hexionInstrument != nullptr || octaformInstrument != nullptr || kinetikInstrument != nullptr;
        return;
    }

    if (hexionInstrument && slot.hexionPatch)
    {
        auto& h = *hexionInstrument;
        sortAndClampEvents(h.queue.data(), h.count, frames);
        h.synth.render(left, right, frames, bpm, *slot.hexionPatch, offlineInstance,
                       std::span(h.queue.data(), h.count), h.panic);
        hexionActive.store(h.synth.sounding(), std::memory_order_relaxed);
        return;
    }
    if (octaformInstrument && slot.octaformPatch)
    {
        auto& o = *octaformInstrument;
        sortAndClampEvents(o.queue.data(), o.count, frames);
        o.synth.render(left, right, frames, bpm, *slot.octaformPatch, offlineInstance,
                       std::span(o.queue.data(), o.count), o.panic);
        octaformActive.store(o.synth.sounding(), std::memory_order_relaxed);
        return;
    }
    if (kinetikInstrument && slot.kinetikPatch)
    {
        auto& k = *kinetikInstrument;
        sortAndClampEvents(k.queue.data(), k.count, frames);
        k.synth.render(left, right, frames, bpm, *slot.kinetikPatch, offlineInstance,
                       std::span(k.queue.data(), k.count), k.panic);
        kinetikActive.store(k.synth.sounding(), std::memory_order_relaxed);
        return;
    }
    if (builtIn)
    {
        if (pendingReset.exchange(false, std::memory_order_acq_rel))
            builtIn->reset();
        builtIn->process(left, right, frames, bpm, slot, detector);
    }
}
}
