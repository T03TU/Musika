#include "HostedProcessor.h"

namespace musika::plugins
{
using engine::ProcessorKind;

std::shared_ptr<HostedProcessor> HostedProcessor::create(const engine::ProcessorSlot& slot,
                                                         PluginManager* manager, double rate, bool offline,
                                                         juce::String& error)
{
    auto runtime = std::shared_ptr<HostedProcessor>(new HostedProcessor(slot.kind));
    runtime->offlineInstance = offline;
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
        runtime->midi.ensureSize(32768);
    }
    runtime->prepare(rate);
    return runtime;
}

HostedProcessor::~HostedProcessor()
{
    if (instance != nullptr && preparedRate > 0.0)
    {
        instance->setPlayHead(nullptr);
        instance->releaseResources();
    }
}

void HostedProcessor::prepare(double rate)
{
    if (!std::isfinite(rate) || rate <= 0.0 || rate == preparedRate)
        return;
    const juce::ScopedLock lock(configuration);
    if (instance)
    {
        if (preparedRate > 0.0)
            instance->releaseResources();
        instance->setRateAndBufferSizeDetails(rate, blockSize);
        instance->prepareToPlay(rate, blockSize);
    }
    else if (kind == ProcessorKind::delay)
    {
        delay.setSize(2, static_cast<int>(rate) + 1);
        delay.clear();
    }
    else if (kind == ProcessorKind::reverb)
    {
        reverb.setSampleRate(rate);
        reverb.reset();
    }
    filtered.fill(0.0f);
    delayWrite = 0;
    envelope = 0.0f;
    preparedRate = rate;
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
        instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    }
}

void HostedProcessor::beginMidi(bool panic)
{
    midi.clear();
    midiEvents = 0;
    if ((panic || std::exchange(recoverMidi, false)) && instance)
    {
        midi.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    }
}

void HostedProcessor::note(int pitch, float velocity, int frame)
{
    if (++midiEvents <= 2400)
        midi.addEvent(velocity > 0.0f ? juce::MidiMessage::noteOn(1, pitch, velocity)
                                     : juce::MidiMessage::noteOff(1, pitch), frame);
}

void HostedProcessor::process(float* left, float* right, int frames, double rate, double bpm,
                              double beat, bool playing, float amount, float mix) noexcept
{
    const juce::ScopedTryLock lock(configuration);
    if (!lock.isLocked() || preparedRate != rate || frames <= 0)
    {
        recoverMidi = instance != nullptr;
        return;
    }

    if (instance)
    {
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
        instance->processBlock(block, midi);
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

    if (kind == ProcessorKind::reverb)
    {
        std::copy_n(left, frames, samples[0].data());
        std::copy_n(right, frames, samples[1].data());
        juce::Reverb::Parameters params;
        params.roomSize = amount;
        params.dryLevel = 0.0f;
        params.wetLevel = 0.5f;
        reverb.setParameters(params);
        reverb.processStereo(samples[0].data(), samples[1].data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            left[i] += (samples[0][i] - left[i]) * mix;
            right[i] += (samples[1][i] - right[i]) * mix;
        }
        return;
    }

    const auto filter = kind == ProcessorKind::filter
        ? static_cast<float>(1.0 - std::exp(-6.2831853 * std::min(rate * 0.45, 80.0 * std::pow(180.0, amount)) / rate)) : 0.0f;
    const auto attack = kind == ProcessorKind::compressor ? static_cast<float>(std::exp(-1.0 / (rate * 0.005))) : 0.0f;
    const auto release = kind == ProcessorKind::compressor ? static_cast<float>(std::exp(-1.0 / (rate * 0.080))) : 0.0f;
    const auto threshold = 0.85f - 0.75f * amount;
    const auto delayFrames = kind == ProcessorKind::delay ? std::max(1, static_cast<int>(rate * (0.025 + amount * 0.725))) : 0;
    for (int i = 0; i < frames; ++i)
    {
        if (kind == ProcessorKind::filter)
        {
            filtered[0] += (left[i] - filtered[0]) * filter;
            filtered[1] += (right[i] - filtered[1]) * filter;
            left[i] += (filtered[0] - left[i]) * mix;
            right[i] += (filtered[1] - right[i]) * mix;
        }
        else if (kind == ProcessorKind::compressor)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            const auto smoothing = peak > envelope ? attack : release;
            envelope = peak + smoothing * (envelope - peak);
            const auto gain = envelope > threshold
                ? 1.0f + ((threshold + (envelope - threshold) * 0.25f) / envelope - 1.0f) * mix : 1.0f;
            left[i] *= gain;
            right[i] *= gain;
        }
        else if (kind == ProcessorKind::delay)
        {
            const auto size = delay.getNumSamples();
            const auto read = (delayWrite + size - delayFrames) % size;
            const auto echoL = delay.getSample(0, read);
            const auto echoR = delay.getSample(1, read);
            delay.setSample(0, delayWrite, left[i] + echoL * 0.35f);
            delay.setSample(1, delayWrite, right[i] + echoR * 0.35f);
            left[i] += (echoL - left[i]) * mix;
            right[i] += (echoR - right[i]) * mix;
            delayWrite = (delayWrite + 1) % size;
        }
    }
}
}
