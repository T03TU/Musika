// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "MainWindow.h"
#include "../engine/SamplerCache.h"
#include "../storage/MidiImporter.h"
#include <set>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
#endif

namespace musika::ui
{
using namespace engine;
namespace
{
constexpr std::array effectKinds { ProcessorKind::equalizer, ProcessorKind::filter, ProcessorKind::compressor,
                                   ProcessorKind::reverb, ProcessorKind::delay };
constexpr std::array effectNames { "Equalizer", "Low-pass filter", "Compressor", "Reverb", "Delay" };

ProcessorSlot vstSlot(const juce::PluginDescription& description)
{
    ProcessorSlot slot;
    slot.kind = ProcessorKind::vst3;
    slot.name = description.name;
    slot.description = description.createXml()->toString();
    return slot;
}

ProcessorSlot builtInSlot(const BuiltInGenerator& generator)
{
    ProcessorSlot slot;
    slot.kind = generator.kind;
    slot.name = generator.name;
    if (slot.kind == ProcessorKind::hexion)
        slot.hexionPatch = hexion::compile(hexion::factoryPatch(0));
    else if (slot.kind == ProcessorKind::octaform)
        slot.octaformPatch = octaform::compile(octaform::defaultPatch());
    else if (slot.kind == ProcessorKind::kinetik)
        slot.kinetikPatch = kinetik::compile(kinetik::defaultPatch());
    return slot;
}

bool validBus(const Project& project, int bus)
{
    return juce::isPositiveAndBelow(bus, static_cast<int>(project.buses.size()));
}

std::optional<std::size_t> processWorkingSet()
{
   #if JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS counters {};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, counters.cb))
        return counters.WorkingSetSize;
   #endif
    return std::nullopt;
}
}

double MainContentComponent::deviceRate()
{
    if (auto* device = audioEngine.getDeviceManager().getCurrentAudioDevice())
        if (const auto rate = device->getCurrentSampleRate(); rate > 0.0)
            return rate;
    return 44100.0;
}

juce::File MainContentComponent::pluginCatalog() const
{
    return libraryConfig().getSiblingFile("plugins.xml");
}

bool MainContentComponent::loadProcessor(ProcessorSlot& slot, bool offline, double rate)
{
    if (!offline && slot.kind == ProcessorKind::vst3)
        notifyRiskyOperation();
    juce::String error;
    auto runtime = plugins::HostedProcessor::create(slot, &pluginManager, rate > 0.0 ? rate : deviceRate(), offline, error);
    if (!runtime)
    {
        setStatus(slot.name + ": " + (error.isEmpty() ? juce::String("Could not load this plugin.") : error));
        return false;
    }
    slot.runtime = std::move(runtime);
    return true;
}

void MainContentComponent::hydrateProcessors()
{
    const auto rate = deviceRate();
    const auto hydrate = [&](ProcessorSlot& slot)
    {
        if (slot.kind == ProcessorKind::none || slot.kind == ProcessorKind::tone)
            return;
        if (slot.runtime)
        {
            slot.runtime->prepare(rate);
            if (slot.kind == ProcessorKind::kinetik && slot.kinetikPatch)
                slot.runtime->syncKinetikAudioSet(*slot.kinetikPatch, rate, false);
        }
        else
            loadProcessor(slot, false, rate);
    };
    for (auto& channel : project.channels)
        hydrate(channel.instrument);
    for (auto& bus : project.buses)
        for (auto& effect : bus.effects)
            hydrate(effect);
    preparedProcessorRate = rate;
}

void MainContentComponent::prepareProcessorRates()
{
    const auto rate = deviceRate();
    if (rate == preparedProcessorRate)
        return;
    for (auto& channel : project.channels)
        if (channel.instrument.runtime)
            channel.instrument.runtime->prepare(rate);
    for (auto& bus : project.buses)
        for (auto& effect : bus.effects)
            if (effect.runtime)
                effect.runtime->prepare(rate);
    preparedProcessorRate = rate;
}

int MainContentComponent::addInstrument(ProcessorSlot slot, bool commit)
{
    if (project.channels.size() >= maxChannels)
    {
        setStatus("This project already has 128 channels.");
        return -1;
    }
    if (isHostedInstrument(slot.kind) && !loadProcessor(slot))
        return -1;
    if (slot.runtime)
        slot.state = slot.runtime->saveState();
    const auto name = slot.name;
    const auto index = project.addChannel(name, {}, slot.kind == ProcessorKind::tone ? makeTone() : nullptr);
    project.channels[static_cast<std::size_t>(index)].instrument = std::move(slot);
    workingPattern.addChannel(name);
    refreshChannelPickers();
    selectChannel(index);
    if (rack.getFilter() == ChannelRackComponent::Filter::audio
        || rack.getFilter() == ChannelRackComponent::Filter::automation)
        setRackFilter(ChannelRackComponent::Filter::all);
    if (commit)
    {
        publishEdit();
        resized();
        setStatus("Added " + name + ". Draw notes in Piano Roll or turn on steps in Channel Rack.");
    }
    return index;
}

void MainContentComponent::addBrowserInstrument(const juce::String& payload)
{
    const auto builtIn = std::find_if(builtInGenerators.begin(), builtInGenerators.end(),
        [&](const auto& entry) { return payload == entry.payload; });
    if (builtIn != builtInGenerators.end())
    {
        if (addInstrument(builtInSlot(*builtIn), true) >= 0)
        {
            browser.recordRecentItem({
                builtIn->nodeId,
                builtIn->name,
                NodeKind::pluginEntry,
                IconType::gear,
                builtIn->thumbnail,
                {},
                {},
                { PayloadKind::instrument, builtIn->payload },
                { "Plugin", "Synth", "Generator" },
                juce::Time::getCurrentTime()
            });
            showEditor(Pane::rack);
            if (builtIn->kind == ProcessorKind::hexion || builtIn->kind == ProcessorKind::octaform
                || builtIn->kind == ProcessorKind::kinetik)
                openInstrument();
        }
        return;
    }
    if (payload.startsWith("vst3:"))
    {
        const auto identifier = payload.fromFirstOccurrenceOf("vst3:", false, false);
        for (const auto& desc : pluginManager.getInstruments())
        {
            if (desc.createIdentifierString() == identifier || desc.name == identifier)
            {
                if (addInstrument(vstSlot(desc), true) >= 0)
                {
                    browser.recordRecentItem({
                        "plugin:vst3:inst:" + desc.fileOrIdentifier + ":" + desc.name,
                        desc.name,
                        NodeKind::pluginEntry,
                        IconType::gear,
                        "vst3:inst:" + desc.name + "|" + desc.manufacturerName,
                        {},
                        {},
                        { PayloadKind::instrument, "vst3:" + desc.createIdentifierString() },
                        { "Plugin", "Synth", "Generator", "VST3" },
                        juce::Time::getCurrentTime()
                    });
                    openInstrument();
                }
                return;
            }
        }
        setStatus("VST3 instrument not found in the scanned plugin catalog.");
    }
}

void MainContentComponent::addBrowserEffect(int bus, const juce::String& payload)
{
    if (!validBus(project, bus))
        return;
    auto& effectsNow = project.buses[static_cast<std::size_t>(bus)].effects;
    if (effectsNow.size() >= maxEffects)
    {
        setStatus("This mixer track already has 10 effects.");
        return;
    }

    ProcessorSlot slot;
    juce::String thumbKey;
    juce::String recentId;
    if (payload.startsWith("builtin:"))
    {
        const auto key = payload.fromFirstOccurrenceOf("builtin:", false, false);
        const std::array<const char*, 5> keys { "equalizer", "filter", "compressor", "reverb", "delay" };
        for (std::size_t i = 0; i < keys.size(); ++i)
        {
            if (key == keys[i])
            {
                slot.kind = effectKinds[i];
                slot.name = effectNames[i];
                slot.parameters = defaultEffectParameters(slot.kind);
                if (slot.kind == ProcessorKind::reverb || slot.kind == ProcessorKind::delay)
                    slot.mix = 0.35f;
                thumbKey = "builtin:" + key;
                recentId = "plugin:builtin:" + key;
                break;
            }
        }
        if (slot.kind == ProcessorKind::none)
            return;
    }
    else if (payload.startsWith("vst3:"))
    {
        const auto identifier = payload.fromFirstOccurrenceOf("vst3:", false, false);
        bool found = false;
        for (const auto& desc : pluginManager.getEffects())
        {
            if (desc.createIdentifierString() == identifier || desc.name == identifier)
            {
                slot = vstSlot(desc);
                thumbKey = "vst3:fx:" + desc.name + "|" + desc.manufacturerName;
                recentId = "plugin:vst3:fx:" + desc.fileOrIdentifier + ":" + desc.name;
                found = true;
                break;
            }
        }
        if (!found)
        {
            setStatus("VST3 effect not found in the scanned plugin catalog.");
            return;
        }
    }
    else
        return;

    if (!loadProcessor(slot))
        return;
    if (slot.runtime && slot.runtime->plugin())
        slot.state = slot.runtime->saveState();
    const auto addedName = slot.name;
    const auto addedKind = slot.kind;
    effectsNow.push_back(std::move(slot));
    mixer.refreshEffects();
    publishEdit();
    browser.recordRecentItem({
        recentId,
        addedName,
        NodeKind::pluginEntry,
        IconType::plug,
        thumbKey,
        {},
        {},
        { PayloadKind::effect, payload },
        { "Plugin", "Effect" },
        juce::Time::getCurrentTime()
    });
    showEditor(Pane::mixer);
    if (addedKind != ProcessorKind::vst3)
        showBuiltInEffect(bus, effectsNow.back());
    else
        setStatus("Added " + addedName + " to the mixer.");
}

void MainContentComponent::showInstruments(juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.addItem(1, basicSynth.name);
    menu.addItem(4, hexionSynth.name);
    menu.addItem(5, octaformSynth.name);
    menu.addItem(6, kinetikSynth.name);
    const auto descriptions = pluginManager.getInstruments();
    juce::PopupMenu vst;
    for (std::size_t i = 0; i < descriptions.size(); ++i)
        vst.addItem(100 + static_cast<int>(i), descriptions[i].name);
    if (descriptions.empty())
        vst.addItem(3, "No VST3 instruments found", false);
    menu.addSubMenu("VST3 instruments", vst);
    menu.addItem(2, "Scan installed VST3 plugins", !mediaBusy);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), descriptions, epoch = projectEpoch](int id)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            if (id == 1)
                safe->addInstrument(builtInSlot(basicSynth), true);
            else if (id == 2)
                safe->scanPlugins(false);
            else if (id == 4)
            {
                if (safe->addInstrument(builtInSlot(hexionSynth), true) >= 0)
                    safe->openInstrument();
            }
            else if (id == 5)
            {
                if (safe->addInstrument(builtInSlot(octaformSynth), true) >= 0)
                    safe->openInstrument();
            }
            else if (id == 6)
            {
                if (safe->addInstrument(builtInSlot(kinetikSynth), true) >= 0)
                    safe->openInstrument();
            }
            else if (id >= 100 && static_cast<std::size_t>(id - 100) < descriptions.size())
            {
                const int index = safe->addInstrument(vstSlot(descriptions[static_cast<std::size_t>(id - 100)]), true);
                if (index >= 0)
                    safe->openInstrument();
            }
        });
}

void MainContentComponent::openInstrument()
{
    if (selectedChannel < 0)
        return;
    auto& channel = project.channels[static_cast<std::size_t>(selectedChannel)];
    auto& slot = channel.instrument;
    if (!isHostedInstrument(slot.kind))
        return;
    if (!slot.runtime)
    {
        if (!loadProcessor(slot))
            return;
        publishEdit(false);
        refreshChannel();
    }
    if (slot.kind == ProcessorKind::hexion)
        openHexion(channel.id, channel.name, slot.hexionPatch);
    else if (slot.kind == ProcessorKind::octaform)
        openOctaform(channel.id, channel.name, slot.octaformPatch);
    else if (slot.kind == ProcessorKind::kinetik)
        openKinetik(channel.id, channel.name, slot.kinetikPatch);
    else
        showPluginEditor(slot);
}

void MainContentComponent::openSampler(int channelIndex)
{
    if (!juce::isPositiveAndBelow(channelIndex, static_cast<int>(project.channels.size())))
        return;
    const auto& channel = project.channels[static_cast<std::size_t>(channelIndex)];
    if (channel.instrument.kind != ProcessorKind::none)
        return;

    const int channelId = channel.id;
    if (!samplerWindow || editingSamplerChannel != channelId)
    {
        if (samplerWindow)
            samplerWindow->editor().finishGesture();
        samplerWindow.reset();
        editingSamplerChannel = channelId;

        auto editor = std::make_unique<ChannelSamplerEditor>(
            channel.id, channel.name, channel.file, channel.sample, channel.cachedSample,
            channel.mix, channel.destination, static_cast<int>(project.buses.size()),
            project.bpm, channel.sampler);

        editor->onEdit = [safe = SafePointer(this), epoch = projectEpoch, channelId](
            const MixSettings& newMix, int newDest, const SamplerSettings& newSampler, bool commit)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto found = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (found == channels.end() || found->instrument.kind != ProcessorKind::none)
                return;

            const bool wasOffline = found->sampler.hasOfflineStretch();
            const bool isOfflineMode = newSampler.stretchMode != StretchMode::resample;
            const bool stretchChanged = found->sampler.stretchMode != newSampler.stretchMode
                || (isOfflineMode && (found->sampler.stretchMul != newSampler.stretchMul
                                      || found->sampler.stretchTimeBeats != newSampler.stretchTimeBeats
                                      || found->sampler.stretchPitchCents != newSampler.stretchPitchCents
                                      || found->sampler.formantShift != newSampler.formantShift));

            const bool cacheNeedsRebuild = found->sampler.keepOnDisk != newSampler.keepOnDisk
                || found->sampler.autoResample != newSampler.autoResample
                || found->sampler.tools != newSampler.tools
                || found->sampler.valve != newSampler.valve
                || (wasOffline && newSampler.stretchMode == StretchMode::resample)
                || stretchChanged;

            const int chIdx = static_cast<int>(found - channels.begin());
            const int prevDest = found->destination;
            found->mix = newMix;
            safe->project.setChannelDestination(chIdx, newDest);
            found->sampler = newSampler;
            if (found->file != juce::File())
                for (auto& clip : safe->project.clips)
                    if (clip.isAudio())
                        if (const auto* asset = safe->project.findAsset(clip.assetId); asset && asset->file == found->file)
                            clip.destination = found->destination;

            if (cacheNeedsRebuild && found->sample && commit)
            {
                const double rate = safe->deviceRate();
                const bool needsRateConv = found->sampler.autoResample && found->sample->sampleRate > 0.0 && rate > 0.0
                    && std::abs(found->sample->sampleRate - rate) > 1.0;
                const bool trivialClear = found->sampler.keepOnDisk
                    || (!needsRateConv && !found->sampler.hasPrecomputedFx() && !found->sampler.hasOfflineStretch());

                if (trivialClear)
                {
                    safe->stopSamplerCacheWorker();
                    found->cachedSample.reset();
                    if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
                    {
                        safe->samplerWindow->editor().setProcessing(false);
                        safe->samplerWindow->editor().syncFromChannel(
                            found->name, found->file, found->sample, found->cachedSample,
                            found->mix, found->destination, static_cast<int>(safe->project.buses.size()),
                            safe->project.bpm, found->sampler);
                    }
                }
                else if (found->sample->audio.getNumSamples() <= 262'144 && !found->sampler.hasOfflineStretch())
                {
                    safe->stopSamplerCacheWorker();
                    found->cachedSample = rebuildPrecomputedCache(*found->sample, found->sampler,
                                                                  safe->project.bpm, rate);
                    if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
                    {
                        safe->samplerWindow->editor().setProcessing(false);
                        safe->samplerWindow->editor().syncFromChannel(
                            found->name, found->file, found->sample, found->cachedSample,
                            found->mix, found->destination, static_cast<int>(safe->project.buses.size()),
                            safe->project.bpm, found->sampler);
                    }
                }
                else
                {
                    safe->scheduleSamplerCacheRebuild(channelId, true);
                }
            }
            if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
                safe->samplerWindow->updateTitle(found->name, found->destination,
                                                 safe->project.busDisplayName(found->destination));

            if (prevDest != found->destination)
            {
                safe->mixer.refresh();
                safe->refreshRouting();
            }
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
            if (commit)
                safe->refreshChannel();
        };

        editor->onLoadFile = [safe = SafePointer(this), epoch = projectEpoch, channelId](const juce::File& file)
        {
            if (!safe || safe->projectEpoch != epoch || safe->mediaBusy)
                return;
            safe->runMediaWork([safe, epoch, channelId, file](std::stop_token) -> Action
            {
                auto sample = storage::ProjectSerializer::decodeSample(file, 48'000'000);
                return [safe, epoch, channelId, file, sample = std::move(sample)]
                {
                    if (!safe || safe->projectEpoch != epoch)
                        return;
                    auto& channels = safe->project.channels;
                    const auto found = std::find_if(channels.begin(), channels.end(),
                        [channelId](const auto& item) { return item.id == channelId; });
                    if (found == channels.end() || !sample)
                    {
                        if (safe && !sample)
                            safe->setStatus("Could not decode " + file.getFileName());
                        return;
                    }
                    safe->stopSamplerCacheWorker();
                    found->file = file;
                    found->sample = sample;
                    found->cachedSample.reset();
                    if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
                    {
                        safe->samplerWindow->editor().syncFromChannel(
                            found->name, found->file, found->sample, found->cachedSample,
                            found->mix, found->destination, static_cast<int>(safe->project.buses.size()),
                            safe->project.bpm, found->sampler);
                        safe->samplerWindow->updateTitle(found->name, found->destination,
                                                         safe->project.busDisplayName(found->destination));
                    }
                    safe->publishEdit(true);
                    safe->refreshChannel();
                    if (found->sample->audio.getNumSamples() <= 262'144 && !found->sampler.hasOfflineStretch())
                    {
                        found->cachedSample = rebuildPrecomputedCache(*found->sample, found->sampler,
                                                                      safe->project.bpm, safe->deviceRate());
                        if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
                            safe->samplerWindow->editor().syncFromChannel(
                                found->name, found->file, found->sample, found->cachedSample,
                                found->mix, found->destination, static_cast<int>(safe->project.buses.size()),
                                safe->project.bpm, found->sampler);
                        safe->publishEdit(false);
                    }
                    else
                    {
                        safe->scheduleSamplerCacheRebuild(channelId, true);
                    }
                    safe->setStatus("Loaded " + file.getFileName());
                };
            });
        };

        editor->onLocateInBrowser = [safe = SafePointer(this)](const juce::File& file)
        {
            if (!safe)
                return;
            if (!safe->libraryExpanded)
                safe->togglePanel(safe->libraryExpanded);
            if (!safe->browser.revealFile(file))
                safe->setStatus("Could not locate " + file.getFileName() + " in Browser folders.");
        };

        editor->onOpenInExternalEditor = [safe = SafePointer(this)](const juce::File& file)
        {
            if (safe)
                safe->openFileInExternalEditor(file);
        };

        editor->onUnloadSample = [safe = SafePointer(this), epoch = projectEpoch, channelId]
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto found = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (found == channels.end())
                return;
            safe->stopSamplerCacheWorker();
            found->file = {};
            found->sample.reset();
            found->cachedSample.reset();
            if (safe->samplerWindow && safe->editingSamplerChannel == channelId)
            {
                safe->samplerWindow->editor().setProcessing(false);
                safe->samplerWindow->editor().syncFromChannel(
                    found->name, found->file, found->sample, found->cachedSample,
                    found->mix, found->destination, static_cast<int>(safe->project.buses.size()),
                    safe->project.bpm, found->sampler);
            }
            safe->publishEdit(true);
            safe->refreshChannel();
        };

        editor->onAuditionAt = [safe = SafePointer(this), channelId](float normalizedOffset)
        {
            if (!safe)
                return;
            const auto& channels = safe->project.channels;
            const auto found = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            const int pitch = found != channels.end() ? found->sampler.misc.rootNote : 60;
            safe->audioEngine.getLiveMidi().previewAt(channelId, pitch, 110, normalizedOffset);
        };

        editor->onStopAudition = [safe = SafePointer(this)]
        {
            if (safe)
                safe->audioEngine.getLiveMidi().reset();
        };
        editor->onCreateAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->createAutomationClipForTarget(target);
        };
        editor->onLinkToAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](int autoId, const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->linkTargetToAutomationClip(autoId, target);
        };
        editor->listAutomationClips = [safe = SafePointer(this)]
        {
            return safe ? safe->listAutomationClipSummaries() : std::vector<std::pair<int, juce::String>> {};
        };
        editor->queryAutomatedValue = [safe = SafePointer(this)](const AutomationTarget& target)
        {
            return safe ? safe->sequencer().getAutomatedTargetValue(target) : std::nullopt;
        };

        const juce::String busLabel = project.busDisplayName(channel.destination);
        samplerWindow = std::make_unique<ChannelSamplerWindow>(channel.name + " (" + busLabel + ")", std::move(editor),
                                                               &pluginWindowHost, &theme);
        samplerWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
        {
            if (!safe)
                return false;
            return safe->keyPressed(key);
        };
    }

    if (channel.sample && !channel.cachedSample && !channel.sampler.keepOnDisk)
    {
        const double rate = deviceRate();
        const bool needsRate = channel.sampler.autoResample && channel.sample->sampleRate > 0.0 && rate > 0.0
            && std::abs(channel.sample->sampleRate - rate) > 1.0;
        if (needsRate || channel.sampler.hasPrecomputedFx() || channel.sampler.hasOfflineStretch())
            scheduleSamplerCacheRebuild(channelId, true);
    }

    samplerWindow->setVisible(true);
    samplerWindow->toFront(true);
}

void MainContentComponent::openAudioAssetInSampler(int assetId)
{
    const auto* asset = project.findAsset(assetId);
    if (asset == nullptr || !asset->file.existsAsFile())
    {
        setStatus("Relink audio source before opening in Channel Sampler.");
        return;
    }

    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
    {
        const auto& ch = project.channels[static_cast<std::size_t>(i)];
        if (ch.instrument.kind == ProcessorKind::none && ch.file == asset->file)
        {
            selectChannel(i);
            openSampler(i);
            return;
        }
    }

    if (project.channels.size() >= maxChannels)
    {
        setStatus("This project already has 128 channels.");
        return;
    }

    const juce::File file = asset->file;
    runMediaWork([safe = SafePointer(this), file, epoch = projectEpoch](std::stop_token) -> Action
    {
        auto sample = storage::ProjectSerializer::decodeSample(file, 48'000'000);
        return [safe, file, sample = std::move(sample), epoch]
        {
            if (!safe || safe->projectEpoch != epoch || safe->project.channels.size() >= maxChannels)
                return;
            if (!sample)
            {
                safe->setStatus("Could not open " + file.getFileName() + " in Channel Sampler (max 48,000,000 samples).");
                return;
            }
            const auto name = file.getFileNameWithoutExtension();
            const int index = safe->project.addChannel(name, file, sample);
            safe->workingPattern.addChannel(name);
            safe->refreshChannelPickers();
            safe->selectChannel(index);
            if (safe->rack.getFilter() == ChannelRackComponent::Filter::instruments
                || safe->rack.getFilter() == ChannelRackComponent::Filter::automation)
                safe->setRackFilter(ChannelRackComponent::Filter::all);
            safe->publishEdit();
            safe->revealRackRow(safe->rack.instrumentRowY(index));
            safe->openSampler(index);
            safe->setStatus("Opened " + file.getFileName() + " in Channel Sampler.");
        };
    });
}

void MainContentComponent::openHexion(int channelId, const juce::String& name, std::shared_ptr<const hexion::Patch> patch)
{
    if (!patch)
        return;
    if (!hexionWindow || editingHexionChannel != channelId)
    {
        if (hexionWindow)
            hexionWindow->editor().finishGesture();
        hexionWindow.reset();
        editingHexionChannel = channelId;
        auto editor = std::make_unique<HexionEditor>(std::move(patch), deviceRate());
        editor->setChannelId(channelId);
        editor->onCreateAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->createAutomationClipForTarget(target);
        };
        editor->onLinkToAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](int autoId, const AutomationTarget& target)
        {
            if (safe && safe->projectEpoch == epoch)
                safe->linkTargetToAutomationClip(autoId, target);
        };
        editor->listAutomationClips = [safe = SafePointer(this)]
        {
            return safe ? safe->listAutomationClipSummaries() : std::vector<std::pair<int, juce::String>> {};
        };
        editor->queryAutomatedValue = [safe = SafePointer(this)](const AutomationTarget& target)
        {
            return safe ? safe->sequencer().getAutomatedTargetValue(target) : std::nullopt;
        };
        editor->onEdit = [safe = SafePointer(this), epoch = projectEpoch, channelId](auto current, bool commit)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || channel->instrument.kind != ProcessorKind::hexion)
                return;
            channel->instrument.hexionPatch = std::move(current);
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
        };
        editor->onPreview = [safe = SafePointer(this), channelId](int pitch, int velocity)
        {
            if (safe) safe->audioEngine.getLiveMidi().preview(channelId, pitch, velocity);
        };
        editor->readPerformance = [safe = SafePointer(this)]
        {
            HexionEditor::Performance result;
            if (safe)
            {
                const auto& audio = safe->audioEngine.getDeviceManager();
                if (audio.getCurrentAudioDevice() != nullptr)
                    result.audioLoad = audio.getCpuUsage();
                result.residentBytes = processWorkingSet();
            }
            return result;
        };
        hexionWindow = std::make_unique<HexionWindow>(L"HEXION  \u00b7  " + name, std::move(editor),
                                                       &pluginWindowHost, &theme);
        hexionWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
        {
            if (!safe) return false;
            if (key == juce::KeyPress::escapeKey)
            {
                if (safe->hexionWindow) safe->hexionWindow->closeButtonPressed();
                return true;
            }
            return safe->keyPressed(key);
        };
        hexionWindow->onDeactivate = [safe = SafePointer(this)]
        {
            if (safe)
                safe->capturePluginState();
        };
    }
    hexionWindow->setVisible(true);
    hexionWindow->toFront(true);
}

void MainContentComponent::openOctaform(int channelId, const juce::String& name,
                                        std::shared_ptr<const octaform::Patch> patch)
{
    if (!patch)
        patch = octaform::compile(octaform::defaultPatch());
    if (!octaformWindow || editingOctaformChannel != channelId)
    {
        if (octaformWindow)
            octaformWindow->editor().finishGesture();
        octaformWindow.reset();
        editingOctaformChannel = channelId;
        auto editor = std::make_unique<OctaformEditor>(std::move(patch), deviceRate());
        editor->setChannelId(channelId);
        editor->onEdit = [safe = SafePointer(this), epoch = projectEpoch, channelId](
            std::shared_ptr<const octaform::Patch> current, bool commit)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || channel->instrument.kind != ProcessorKind::octaform)
                return;
            channel->instrument.octaformPatch = std::move(current);
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
        };
        editor->onPreview = [safe = SafePointer(this), channelId](int pitch, int velocity)
        {
            if (safe)
                safe->audioEngine.getLiveMidi().preview(channelId, pitch, velocity);
        };
        editor->onPanic = [safe = SafePointer(this)]
        {
            if (safe)
                safe->audioEngine.getLiveMidi().reset();
        };
        editor->readScope = [safe = SafePointer(this), channelId](float* left, float* right, std::size_t maxFrames) -> std::size_t
        {
            if (!safe)
                return 0;
            const auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || !channel->instrument.runtime)
                return 0;
            return channel->instrument.runtime->copyOctaformScope(left, right, maxFrames);
        };
        editor->readTelemetry = [safe = SafePointer(this), channelId]() -> const octaform::EngineTelemetry*
        {
            if (!safe)
                return nullptr;
            const auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || !channel->instrument.runtime)
                return nullptr;
            return channel->instrument.runtime->octaformTelemetry();
        };
        editor->readPerformance = [safe = SafePointer(this)]
        {
            OctaformEditor::Performance result;
            if (safe)
            {
                const auto& audio = safe->audioEngine.getDeviceManager();
                if (audio.getCurrentAudioDevice() != nullptr)
                    result.audioLoad = audio.getCpuUsage();
                result.residentBytes = processWorkingSet();
            }
            return result;
        };
        editor->onSendNotesToPianoRoll = [safe = SafePointer(this), epoch = projectEpoch, channelId](
            std::vector<MidiNoteEvent> notes, bool isDrum)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            if (!juce::isPositiveAndBelow(safe->activePattern, static_cast<int>(safe->project.patterns.size())))
                return;
            int chIdx = -1;
            for (int i = 0; i < static_cast<int>(safe->project.channels.size()); ++i)
            {
                if (safe->project.channels[static_cast<std::size_t>(i)].id == channelId)
                {
                    chIdx = i;
                    break;
                }
            }
            if (chIdx < 0)
                return;

            auto& pat = safe->project.patterns[static_cast<std::size_t>(safe->activePattern)].data;
            while (static_cast<int>(pat.getChannels().size()) <= chIdx)
                pat.addChannel(safe->project.channels[pat.getChannels().size()].name);

            Tick maxEnd = ticksPerBar;
            for (const auto& n : notes)
                maxEnd = std::max(maxEnd, n.start + std::max(1, n.duration));
            const int neededBars = std::clamp((maxEnd + ticksPerBar - 1) / ticksPerBar, 1, maxPatternBars);
            if (neededBars > pat.getBars())
                pat.setBars(neededBars);

            auto& row = pat.getChannels()[static_cast<std::size_t>(chIdx)];
            if (notes.size() > static_cast<std::size_t>(maxNotesPerChannel))
                notes.resize(static_cast<std::size_t>(maxNotesPerChannel));
            const auto count = static_cast<int>(notes.size());
            row.steps.fill(false);
            row.notes = std::move(notes);

            safe->workingPattern = pat;
            const int barCount = safe->workingPattern.getBars();
            if (safe->bars.indexOfItemId(barCount) >= 0)
                safe->bars.setSelectedId(barCount, juce::dontSendNotification);
            else
                safe->bars.setText(juce::String(barCount) + (barCount == 1 ? " bar" : " bars"), juce::dontSendNotification);
            safe->refreshChannelPickers();
            safe->selectChannel(chIdx);
            safe->publishEdit(true);
            safe->setStatus("Sent " + juce::String(count) + (isDrum ? " drum" : " 808")
                            + " note(s) to " + pat.getName() + " Piano Roll.");
        };

        octaformWindow = std::make_unique<OctaformWindow>(L"OCTAFORM  \u00b7  " + name, std::move(editor),
                                                           &pluginWindowHost, &theme);
        octaformWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
        {
            if (!safe)
                return false;
            if (key == juce::KeyPress::escapeKey)
            {
                if (safe->octaformWindow)
                    safe->octaformWindow->closeButtonPressed();
                return true;
            }
            return safe->keyPressed(key);
        };
        octaformWindow->onDeactivate = [safe = SafePointer(this)]
        {
            if (safe)
                safe->capturePluginState();
        };
    }
    octaformWindow->setVisible(true);
    octaformWindow->toFront(true);
}

void MainContentComponent::openKinetik(int channelId, const juce::String& name,
                                       std::shared_ptr<const kinetik::Patch> patch)
{
    if (!patch)
        patch = kinetik::compile(kinetik::defaultPatch());
    if (!kinetikWindow || editingKinetikChannel != channelId)
    {
        if (kinetikWindow)
            kinetikWindow->editor().finishGesture();
        kinetikWindow.reset();
        editingKinetikChannel = channelId;
        auto editor = std::make_unique<KinetikEditor>(std::move(patch), deviceRate());
        editor->setChannelId(channelId);
        editor->onEdit = [safe = SafePointer(this), epoch = projectEpoch, channelId](
            std::shared_ptr<const kinetik::Patch> current, bool commit)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || channel->instrument.kind != ProcessorKind::kinetik)
                return;
            channel->instrument.kinetikPatch = std::move(current);
            if (channel->instrument.runtime && channel->instrument.kinetikPatch)
                channel->instrument.runtime->syncKinetikAudioSet(*channel->instrument.kinetikPatch, safe->deviceRate(), false);
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
        };
        editor->onPreview = [safe = SafePointer(this), channelId](int pitch, int velocity)
        {
            if (safe)
                safe->audioEngine.getLiveMidi().preview(channelId, pitch, velocity);
        };
        editor->onPanic = [safe = SafePointer(this)]
        {
            if (safe)
                safe->audioEngine.getLiveMidi().reset();
        };
        editor->onRequestAudioReload = [safe = SafePointer(this), epoch = projectEpoch, channelId](
            const kinetik::Patch& requested)
        {
            if (!safe || safe->projectEpoch != epoch)
                return;
            auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || channel->instrument.kind != ProcessorKind::kinetik
                || !channel->instrument.runtime)
                return;
            channel->instrument.runtime->syncKinetikAudioSet(requested, safe->deviceRate(), false);
        };
        editor->readScope = [safe = SafePointer(this), channelId](float* left, float* right, std::size_t maxFrames) -> std::size_t
        {
            if (!safe)
                return 0;
            const auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || !channel->instrument.runtime)
                return 0;
            return channel->instrument.runtime->copyKinetikScope(left, right, maxFrames);
        };
        editor->readTelemetry = [safe = SafePointer(this), channelId]() -> const kinetik::EngineTelemetry*
        {
            if (!safe)
                return nullptr;
            const auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || !channel->instrument.runtime)
                return nullptr;
            return channel->instrument.runtime->kinetikTelemetry();
        };
        editor->readAudioSet = [safe = SafePointer(this), channelId]() -> std::shared_ptr<const kinetik::PadAudioSet>
        {
            if (!safe)
                return nullptr;
            const auto& channels = safe->project.channels;
            const auto channel = std::find_if(channels.begin(), channels.end(),
                [channelId](const auto& item) { return item.id == channelId; });
            if (channel == channels.end() || !channel->instrument.runtime)
                return nullptr;
            return channel->instrument.runtime->kinetikAudioSet();
        };
        editor->readPerformance = [safe = SafePointer(this), channelId]
        {
            KinetikEditor::Performance result;
            if (safe)
            {
                const auto& audio = safe->audioEngine.getDeviceManager();
                if (audio.getCurrentAudioDevice() != nullptr)
                    result.audioLoad = audio.getCpuUsage();
                result.residentBytes = processWorkingSet();
                const auto& channels = safe->project.channels;
                const auto channel = std::find_if(channels.begin(), channels.end(),
                    [channelId](const auto& item) { return item.id == channelId; });
                if (channel != channels.end() && channel->instrument.runtime)
                    if (const auto* telemetry = channel->instrument.runtime->kinetikTelemetry())
                        result.sampleBytes = telemetry->sampleMemoryBytes.load(std::memory_order_relaxed);
            }
            return result;
        };

        kinetikWindow = std::make_unique<KinetikWindow>(L"KINETIK  \u00b7  " + name, std::move(editor),
                                                         &pluginWindowHost, &theme);
        kinetikWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
        {
            if (!safe)
                return false;
            if (key == juce::KeyPress::escapeKey)
            {
                if (safe->kinetikWindow)
                    safe->kinetikWindow->closeButtonPressed();
                return true;
            }
            return safe->keyPressed(key);
        };
        kinetikWindow->onDeactivate = [safe = SafePointer(this)]
        {
            if (safe)
                safe->capturePluginState();
        };
    }
    for (auto& channel : project.channels)
        if (channel.id == channelId && channel.instrument.kind == ProcessorKind::kinetik
            && channel.instrument.runtime && channel.instrument.kinetikPatch)
        {
            channel.instrument.runtime->syncKinetikAudioSet(*channel.instrument.kinetikPatch, deviceRate(), false);
            break;
        }
    kinetikWindow->setVisible(true);
    kinetikWindow->toFront(true);
}

void MainContentComponent::importMidiFile()
{
    if (mediaBusy || chooser != nullptr)
        return;
    chooser = std::make_unique<juce::FileChooser>("Import Standard MIDI File", projectFolder(), "*.mid;*.midi");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = SafePointer(this), epoch = projectEpoch](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->chooser.reset();
            if (!file.existsAsFile() || safe->projectEpoch != epoch)
                return;

            const auto result = storage::parseMidiFile(file, safe->project.bpm);
            if (!result.ok)
            {
                safe->setStatus("MIDI import failed: " + result.error);
                return;
            }

            bool projectIsEmpty = safe->project.clips.empty();
            if (projectIsEmpty)
            {
                for (const auto& pat : safe->project.patterns)
                {
                    for (const auto& chData : pat.data.getChannels())
                    {
                        if (chData.hasSequence())
                        {
                            projectIsEmpty = false;
                            break;
                        }
                    }
                    if (!projectIsEmpty)
                        break;
                }
            }

            const bool applyBpm = projectIsEmpty && result.hasTempoEvent;
            std::vector<int> createdIds;
            if (!storage::applyMidiImport(safe->project, result, applyBpm, createdIds))
            {
                safe->setStatus("Could not import MIDI file (check channel limit of 128).");
                return;
            }

            safe->hydrateProcessors();
            if (!safe->project.patterns.empty())
            {
                // applyMidiImport() always writes imported notes into patterns.front().
                safe->activePattern = 0;
                safe->workingPattern = safe->project.patterns[0].data;
                safe->refreshPatterns();
                const int barCount = safe->workingPattern.getBars();
                if (safe->bars.indexOfItemId(barCount) >= 0)
                    safe->bars.setSelectedId(barCount, juce::dontSendNotification);
                else
                    safe->bars.setText(juce::String(barCount) + (barCount == 1 ? " bar" : " bars"),
                                       juce::dontSendNotification);
                safe->playlist.patternId = safe->project.patterns[0].id;
            }
            safe->refreshChannelPickers();
            if (!createdIds.empty())
            {
                for (int i = 0; i < static_cast<int>(safe->project.channels.size()); ++i)
                {
                    if (safe->project.channels[static_cast<std::size_t>(i)].id == createdIds.front())
                    {
                        safe->selectChannel(i);
                        break;
                    }
                }
            }
            safe->bpm.setValue(safe->project.bpm, juce::dontSendNotification);
            safe->refreshRouting();
            safe->mixer.refresh();
            safe->publishEdit(true);
            safe->rack.repaint();
            safe->playlist.repaint();
            safe->piano.repaint();

            int melodicCount = 0;
            int drumCount = 0;
            for (const auto& t : result.tracks)
                (t.isDrum ? drumCount : melodicCount)++;
            const int skipped = static_cast<int>(result.tracks.size()) - static_cast<int>(createdIds.size());
            juce::String msg = "Imported " + file.getFileName() + ": "
                             + juce::String(melodicCount) + " melodic, "
                             + juce::String(drumCount) + " drum track(s)";
            if (skipped > 0)
                msg += " (" + juce::String(skipped) + " skipped — channel limit reached)";
            if (result.hasTempoEvent)
                msg += applyBpm ? (" · BPM set to " + juce::String(safe->project.bpm, 1))
                                : (" · BPM preserved (" + juce::String(safe->project.bpm, 1) + ")");
            safe->setStatus(msg + ".");
        });
}

void MainContentComponent::showPluginEditor(ProcessorSlot& slot)
{
    if (!slot.runtime || !slot.runtime->plugin())
        return;
    if (editingPlugin != slot.runtime || !pluginWindow)
    {
        capturePluginState();
        pluginWindow.reset();
        editingPlugin = slot.runtime;
        pluginWindow = std::make_unique<ExternalPluginWindow>(*editingPlugin->plugin(), &pluginWindowHost, &theme);
    }
    pluginWindow->setVisible(true);
    pluginWindow->toFront(true);
}

void MainContentComponent::capturePluginState()
{
    if (hexionWindow)
        hexionWindow->editor().finishGesture();
    if (octaformWindow)
        octaformWindow->editor().finishGesture();
    if (kinetikWindow)
        kinetikWindow->editor().finishGesture();
    if (editingPlugin)
    {
        const auto capture = [&](ProcessorSlot& slot)
        {
            if (slot.runtime == editingPlugin)
                slot.state = editingPlugin->saveState();
        };
        for (auto& channel : project.channels)
            capture(channel.instrument);
        for (auto& bus : project.buses)
            for (auto& effect : bus.effects)
                capture(effect);
    }
    if (history.hasUncommittedChanges(project))
        publishEdit();
    else if (std::exchange(pendingSequencerPublish, false)
             && juce::isPositiveAndBelow(activePattern, static_cast<int>(project.patterns.size())))
        sequencer().publish(project, project.patterns[static_cast<std::size_t>(activePattern)].id,
                            mixer.soloTracks(), projectEpoch);
}

void MainContentComponent::showEffects(int bus, int selectedSlot, juce::Component& anchor)
{
    if (!validBus(project, bus))
        return;
    const auto& effects = project.buses[static_cast<std::size_t>(bus)].effects;
    juce::PopupMenu menu;
    std::vector<juce::PluginDescription> descriptions;
    if (selectedSlot >= 0)
    {
        const auto i = static_cast<std::size_t>(selectedSlot);
        if (i >= effects.size())
            return;
        const auto& slot = effects[i];
        const auto base = 100 + static_cast<int>(i) * 10;
        menu.addSectionHeader(slot.name);
        if (slot.kind == ProcessorKind::vst3)
            menu.addItem(base, "Open plugin");
        menu.addItem(base + 1, slot.kind == ProcessorKind::vst3 ? "Wet mix" : "Open controls");
        menu.addItem(base + 3, "Move up", i > 0);
        menu.addItem(base + 4, "Move down", i + 1 < effects.size());
        menu.addItem(base + 5, "Remove effect");
    }
    else
    {
        if (effects.size() >= maxEffects)
            return;
        descriptions = pluginManager.getEffects();
        juce::PopupMenu builtIn;
        for (std::size_t i = 0; i < effectNames.size(); ++i)
            builtIn.addItem(10 + static_cast<int>(i), effectNames[i]);
        menu.addSubMenu("Built-in effects", builtIn);
        juce::PopupMenu vst;
        for (std::size_t i = 0; i < descriptions.size(); ++i)
            vst.addItem(1000 + static_cast<int>(i), descriptions[i].name);
        if (descriptions.empty())
            vst.addItem(3, "No VST3 effects found", false);
        menu.addSubMenu("VST3 effects", vst);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), bus, descriptions, epoch = projectEpoch](int id)
        {
            if (!safe || safe->projectEpoch != epoch || !validBus(safe->project, bus))
                return;
            auto& effectsNow = safe->project.buses[static_cast<std::size_t>(bus)].effects;
            if ((id >= 10 && id < 10 + static_cast<int>(effectKinds.size())) || id >= 1000)
            {
                if (effectsNow.size() >= maxEffects)
                    return;
                ProcessorSlot slot;
                if (id < 1000)
                {
                    const auto index = static_cast<std::size_t>(id - 10);
                    slot.kind = effectKinds[index];
                    slot.name = effectNames[index];
                    slot.parameters = defaultEffectParameters(slot.kind);
                    if (slot.kind == ProcessorKind::reverb || slot.kind == ProcessorKind::delay)
                        slot.mix = 0.35f;
                }
                else
                {
                    const auto index = static_cast<std::size_t>(id - 1000);
                    if (index >= descriptions.size())
                        return;
                    slot = vstSlot(descriptions[index]);
                }
                if (!safe->loadProcessor(slot))
                    return;
                if (slot.runtime->plugin())
                    slot.state = slot.runtime->saveState();
                effectsNow.push_back(std::move(slot));
                safe->mixer.refreshEffects();
                safe->publishEdit();
                if (effectsNow.back().kind != ProcessorKind::vst3)
                    safe->showBuiltInEffect(bus, effectsNow.back());
                else
                    safe->setStatus("Added " + effectsNow.back().name + " to the mixer.");
                return;
            }
            if (id < 100)
                return;
            const auto index = static_cast<std::size_t>((id - 100) / 10);
            if (index >= effectsNow.size())
                return;
            auto& slot = effectsNow[index];
            const auto swapBusEffectTargets = [&](int slotA, int slotB)
            {
                const auto remap = [bus, slotA, slotB](AutomationTarget& t)
                {
                    if ((t.domain == AutomationDomain::busEffect || t.domain == AutomationDomain::vst3Effect)
                        && t.objectId == bus)
                    {
                        if (t.slotIndex == slotA)
                            t.slotIndex = slotB;
                        else if (t.slotIndex == slotB)
                            t.slotIndex = slotA;
                    }
                };
                for (auto& ch : safe->project.channels)
                    if (ch.automation)
                        for (auto& link : ch.automation->targets)
                            remap(link.target);
                for (auto& ic : safe->project.initializedControls)
                    remap(ic.target);
            };
            switch ((id - 100) % 10)
            {
                case 0:
                    if (slot.runtime || safe->loadProcessor(slot))
                    {
                        safe->publishEdit(false);
                        safe->showPluginEditor(slot);
                    }
                    return;
                case 1: safe->editEffect(bus, index); return;
                case 3:
                    if (index > 0)
                    {
                        std::swap(slot, effectsNow[index - 1]);
                        swapBusEffectTargets(static_cast<int>(index), static_cast<int>(index - 1));
                    }
                    break;
                case 4:
                    if (index + 1 < effectsNow.size())
                    {
                        std::swap(slot, effectsNow[index + 1]);
                        swapBusEffectTargets(static_cast<int>(index), static_cast<int>(index + 1));
                    }
                    break;
                case 5:
                    if (slot.runtime && slot.runtime == safe->editingPlugin)
                    {
                        safe->capturePluginState();
                        safe->pluginWindow.reset();
                        safe->editingPlugin.reset();
                    }
                    effectsNow.erase(effectsNow.begin() + static_cast<std::ptrdiff_t>(index));
                    {
                        const int removedSlot = static_cast<int>(index);
                        const auto matchesRemoved = [bus, removedSlot](const AutomationTarget& t)
                        {
                            return (t.domain == AutomationDomain::busEffect || t.domain == AutomationDomain::vst3Effect)
                                && t.objectId == bus && t.slotIndex == removedSlot;
                        };
                        const auto shiftRemaining = [bus, removedSlot](AutomationTarget& t)
                        {
                            if ((t.domain == AutomationDomain::busEffect || t.domain == AutomationDomain::vst3Effect)
                                && t.objectId == bus && t.slotIndex > removedSlot)
                            {
                                --t.slotIndex;
                            }
                        };
                        for (auto& ch : safe->project.channels)
                        {
                            if (!ch.automation)
                                continue;
                            std::erase_if(ch.automation->targets, [&](const auto& link) { return matchesRemoved(link.target); });
                            for (auto& link : ch.automation->targets)
                                shiftRemaining(link.target);
                        }
                        std::erase_if(safe->project.initializedControls, [&](const auto& ic) { return matchesRemoved(ic.target); });
                        for (auto& ic : safe->project.initializedControls)
                            shiftRemaining(ic.target);
                    }
                    break;
                default: return;
            }
            safe->mixer.refreshEffects();
            safe->publishEdit();
        });
}

void MainContentComponent::editEffect(int bus, std::size_t index)
{
    const auto& slot = project.buses[static_cast<std::size_t>(bus)].effects[index];
    if (slot.kind != ProcessorKind::vst3)
    {
        showBuiltInEffect(bus, slot);
        return;
    }
    auto* dialog = new juce::AlertWindow(slot.name, "Enter values from 0 to 100%.", juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("mix", juce::String(slot.mix * 100.0f, 1), "Wet mix (%)");
    dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), dialog, bus, index, epoch = projectEpoch](int choice)
        {
            if (!safe || choice != 1 || safe->projectEpoch != epoch || !validBus(safe->project, bus))
                return;
            auto& slots = safe->project.buses[static_cast<std::size_t>(bus)].effects;
            if (index >= slots.size())
                return;
            const auto percent = [dialog](const char* field)
            {
                const auto input = dialog->getTextEditorContents(field).trim();
                if (!input.containsAnyOf("0123456789") || !input.containsOnly("0123456789.")
                    || input.retainCharacters(".").length() > 1)
                    return -1.0f;
                return input.getFloatValue() / 100.0f;
            };
            const auto mix = percent("mix");
            if (mix < 0.0f || mix > 1.0f)
            {
                safe->setStatus("Enter numbers from 0 to 100% in the effect settings.");
                return;
            }
            slots[index].mix = mix;
            safe->mixer.refreshEffects();
            safe->publishEdit();
        }), true);
}

void MainContentComponent::showBuiltInEffect(int bus, const ProcessorSlot& slot)
{
    if (!slot.runtime || effectParameters(slot.kind).empty())
        return;

    const auto locate = [safe = SafePointer(this), bus, runtime = std::weak_ptr(slot.runtime)]() -> ProcessorSlot*
    {
        const auto instance = runtime.lock();
        if (!safe || !instance || !validBus(safe->project, bus))
            return nullptr;
        auto& chain = safe->project.buses[static_cast<std::size_t>(bus)].effects;
        const auto found = std::find_if(chain.begin(), chain.end(),
                                        [&instance](const auto& item) { return item.runtime == instance; });
        return found == chain.end() ? nullptr : &*found;
    };
    const auto read = [safe = SafePointer(this), locate, bus]() -> std::optional<EffectEditor::State>
    {
        if (const auto* effect = locate())
        {
            const auto enabled = !effect->bypass && !safe->project.buses[static_cast<std::size_t>(bus)].bypassEffects;
            const auto reduction = safe->sequencer().isPlaying() && enabled ? effect->runtime->gainReduction() : 0.0f;
            return EffectEditor::State { effect->parameters, effect->amount, effect->mix, reduction,
                                         effect->bypass, safe->deviceRate(), safe->project.bpm };
        }
        return std::nullopt;
    };
    const auto channel = bus == 0 ? juce::String("Master") : "Insert " + juce::String(bus);
    auto panel = std::make_unique<EffectEditor>(slot.kind, slot.name, channel, *read());
    int slotIndex = -1;
    if (validBus(project, bus))
    {
        const auto& chain = project.buses[static_cast<std::size_t>(bus)].effects;
        for (int i = 0; i < static_cast<int>(chain.size()); ++i)
        {
            if (&chain[static_cast<std::size_t>(i)] == &slot
                || (slot.runtime && chain[static_cast<std::size_t>(i)].runtime == slot.runtime))
            {
                slotIndex = i;
                break;
            }
        }
    }
    panel->setTargetContext(bus, slotIndex);
    panel->readState = read;
    panel->onEdit = [safe = SafePointer(this), locate](const EffectEditor::State& state, bool commit)
    {
        if (auto* effect = locate())
        {
            effect->parameters = state.parameters;
            effect->mix = state.mix;
            effect->bypass = state.bypass;
            if (commit)
                safe->mixer.refreshEffects();
            safe->publishEdit(commit, commit ? EditKind::full : EditKind::liveParam);
        }
    };
    panel->onCreateAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](const AutomationTarget& target)
    {
        if (safe && safe->projectEpoch == epoch)
            safe->createAutomationClipForTarget(target);
    };
    panel->onLinkToAutomationClip = [safe = SafePointer(this), epoch = projectEpoch](int autoId, const AutomationTarget& target)
    {
        if (safe && safe->projectEpoch == epoch)
            safe->linkTargetToAutomationClip(autoId, target);
    };
    panel->listAutomationClips = [safe = SafePointer(this)]
    {
        return safe ? safe->listAutomationClipSummaries() : std::vector<std::pair<int, juce::String>> {};
    };
    panel->queryAutomatedValue = [safe = SafePointer(this)](const AutomationTarget& target)
    {
        return safe ? safe->sequencer().getAutomatedTargetValue(target) : std::nullopt;
    };
    if (effectWindow)
        effectWindow->closeButtonPressed();
    effectWindow = std::make_unique<EffectWindow>(slot.name + "  /  " + channel, std::move(panel),
                                                   &pluginWindowHost, &theme);
    effectWindow->onShortcut = [safe = SafePointer(this)](const juce::KeyPress& key)
    {
        if (!safe)
            return false;
        const auto pressed = normaliseShortcut(key);
        for (const auto action : { Shortcut::play, Shortcut::save, Shortcut::undo, Shortcut::redo, Shortcut::redoAlternate })
            if (safe->keyBindings[static_cast<std::size_t>(action)] == pressed)
                return safe->keyPressed(key);
        return false;
    };
}

void MainContentComponent::scanPlugins(bool chooseFolder)
{
    if (mediaBusy || chooser)
        return;
    if (!chooseFolder)
    {
        scanPluginFolder("installed");
        return;
    }
    chooser = std::make_unique<juce::FileChooser>("Choose a VST3 folder", projectFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = SafePointer(this)](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto folder = dialog.getResult();
            safe->chooser.reset();
            if (folder.isDirectory())
                safe->scanPluginFolder(folder.getFullPathName());
        });
}

void MainContentComponent::scanPluginFolder(const juce::String& folder)
{
    notifyRiskyOperation();
    setStatus("Scanning VST3 plugins...");
    runMediaWork([safe = SafePointer(this), folder](std::stop_token stop) -> Action
    {
        juce::TemporaryFile result(".xml");
        juce::ChildProcess scanner;
        const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        auto failure = juce::String("The VST3 scanner could not start.");
        std::shared_ptr<juce::XmlElement> catalog;
        if (scanner.start({ executable, "--scan-vst3", folder, result.getFile().getFullPathName() }, 0))
        {
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 120000.0;
            while (!stop.stop_requested() && juce::Time::getMillisecondCounterHiRes() < deadline
                   && !scanner.waitForProcessToFinish(150)) {}
            if (scanner.isRunning())
            {
                scanner.kill();
                scanner.waitForProcessToFinish(2000);
                failure = "The VST3 scan was stopped.";
            }
            else if (scanner.getExitCode() == 0)
            {
                catalog = juce::XmlDocument::parse(result.getFile());
                failure = "The VST3 scan did not return a catalog.";
            }
            else
                failure = "A plugin interrupted the scan. Scan its folder separately to isolate the problem.";
        }
        return [safe, catalog, failure]
        {
            if (!safe)
                return;
            if (!catalog)
            {
                safe->setStatus(failure);
                return;
            }
            juce::KnownPluginList found;
            found.recreateFromXml(*catalog);
            for (const auto& desc : found.getTypes())
                safe->pluginManager.getKnownPlugins().addType(desc);
            const bool saved = safe->pluginManager.saveKnownPlugins(safe->pluginCatalog());
            safe->hydrateProcessors();
            safe->publishEdit(false);
            safe->mixer.refresh();
            safe->refreshChannel();
            safe->syncBrowser();
            safe->setStatus("VST3 scan found " + juce::String(found.getNumTypes()) + " plugin(s)."
                            + (saved ? juce::String() : " The catalog could not be saved."));
        };
    });
}

bool MainContentComponent::prepareExportProcessors(Project& offline, double rate)
{
    std::array<bool, maxChannels> used {};
    for (const auto& clip : offline.clips)
        if (const auto* pattern = offline.findPattern(clip.patternId); !clip.isAudio() && pattern)
        {
            const auto& rows = pattern->data.getChannels();
            for (std::size_t i = 0; i < rows.size(); ++i)
                used[i] = used[i] || !rows[i].notes.empty()
                    || std::any_of(rows[i].steps.begin(), rows[i].steps.end(), [](bool step) { return step; });
        }
    for (std::size_t i = 0; i < offline.channels.size(); ++i)
    {
        auto& instrument = offline.channels[i].instrument;
        if (instrument.kind != ProcessorKind::vst3)
            continue;
        instrument.runtime.reset();
        if (used[i] && !loadProcessor(instrument, true, rate))
            return false;
    }
    std::set<std::pair<int, int>> automatedBusEffects;
    const auto trackAutomatedTarget = [&](const AutomationTarget& target)
    {
        if (target.domain == AutomationDomain::busEffect || target.domain == AutomationDomain::vst3Effect)
            automatedBusEffects.insert({ target.objectId, target.slotIndex });
    };
    for (const auto& ch : offline.channels)
        if (ch.isAutomation())
            for (const auto& link : ch.automation->targets)
                trackAutomatedTarget(link.target);
    for (const auto& ic : offline.initializedControls)
        trackAutomatedTarget(ic.target);

    for (int busIdx = 0; busIdx < static_cast<int>(offline.buses.size()); ++busIdx)
    {
        auto& bus = offline.buses[static_cast<std::size_t>(busIdx)];
        for (int slotIdx = 0; slotIdx < static_cast<int>(bus.effects.size()); ++slotIdx)
        {
            auto& effect = bus.effects[static_cast<std::size_t>(slotIdx)];
            if (effect.kind != ProcessorKind::vst3)
                continue;
            const bool automated = automatedBusEffects.contains({ busIdx, slotIdx });
            effect.runtime.reset();
            if (((!bus.bypassEffects && !effect.bypass) || automated) && !loadProcessor(effect, true, rate))
                return false;
        }
    }
    return true;
}

void MainContentComponent::openInstrumentById(int channelId)
{
    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
    {
        if (project.channels[static_cast<std::size_t>(i)].id == channelId)
        {
            selectChannel(i);
            openInstrument();
            return;
        }
    }
}

void MainContentComponent::closeChannelEditorWindows(int channelId)
{
    if (samplerWindow && editingSamplerChannel == channelId)
    {
        samplerWindow->editor().finishGesture();
        samplerWindow.reset();
        editingSamplerChannel = 0;
    }
    if (hexionWindow && editingHexionChannel == channelId)
    {
        hexionWindow->editor().finishGesture();
        hexionWindow.reset();
        editingHexionChannel = 0;
    }
    if (octaformWindow && editingOctaformChannel == channelId)
    {
        octaformWindow->editor().finishGesture();
        octaformWindow.reset();
        editingOctaformChannel = 0;
    }
    if (kinetikWindow && editingKinetikChannel == channelId)
    {
        kinetikWindow->editor().finishGesture();
        kinetikWindow.reset();
        editingKinetikChannel = 0;
    }
    if (automationWindow && editingAutomationChannel == channelId)
    {
        automationWindow->finishGesture();
        automationWindow.reset();
        editingAutomationChannel = 0;
    }
    for (const auto& ch : project.channels)
    {
        if (ch.id == channelId && ch.instrument.runtime && ch.instrument.runtime == editingPlugin)
        {
            pluginWindow.reset();
            editingPlugin.reset();
            break;
        }
    }
}

std::vector<std::pair<juce::String, juce::String>> MainContentComponent::listReplaceableInstruments() const
{
    std::vector<std::pair<juce::String, juce::String>> items;
    items.emplace_back(basicSynth.name, basicSynth.payload);
    items.emplace_back(hexionSynth.name, hexionSynth.payload);
    items.emplace_back(octaformSynth.name, octaformSynth.payload);
    items.emplace_back(kinetikSynth.name, kinetikSynth.payload);
    items.emplace_back("Sampler", "builtin:sampler");
    for (const auto& desc : pluginManager.getInstruments())
        items.emplace_back(desc.name + " (VST3)", "vst3:" + desc.createIdentifierString());
    return items;
}

void MainContentComponent::removeChannelById(int channelId)
{
    int idx = -1;
    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
        if (project.channels[static_cast<std::size_t>(i)].id == channelId)
        {
            idx = i;
            break;
        }
    if (idx < 0)
        return;

    const auto name = project.channels[static_cast<std::size_t>(idx)].name;
    closeChannelEditorWindows(channelId);
    if (cachedFormulaChannelId == channelId)
    {
        cachedAutomationFormulas.clear();
        cachedFormulaChannelId = 0;
    }
    if (!project.removeChannel(channelId))
        return;

    workingPattern = project.patterns[static_cast<std::size_t>(activePattern)].data;
    refreshChannelPickers();
    if (selectedChannel == idx)
        selectedChannel = project.channels.empty() ? -1 : std::min(idx, static_cast<int>(project.channels.size()) - 1);
    else if (selectedChannel > idx)
        --selectedChannel;

    selectChannel(selectedChannel);
    refreshRouting();
    mixer.refresh();
    publishEdit();
    repaintAllAutomationIndicators();
    setStatus("Removed " + name + ".");
}

void MainContentComponent::duplicateChannelById(int channelId)
{
    if (project.channels.size() >= maxChannels)
    {
        setStatus("This project already has 128 channels.");
        return;
    }
    int idx = -1;
    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
        if (project.channels[static_cast<std::size_t>(i)].id == channelId)
        {
            idx = i;
            break;
        }
    if (idx < 0)
        return;

    capturePluginState();
    const juce::String srcName = project.channels[static_cast<std::size_t>(idx)].name;
    SamplerChannel clone = project.channels[static_cast<std::size_t>(idx)];
    clone.id = nextId(project.channels);
    clone.name = (srcName.substring(0, 75) + " (2)").substring(0, 80);
    clone.diskStream.reset();
    if (clone.automation)
        clone.automation->targets.clear();
    if (clone.instrument.kind == ProcessorKind::vst3)
    {
        clone.instrument.runtime.reset();
        if (!loadProcessor(clone.instrument))
            return;
    }
    else if (clone.instrument.kind == ProcessorKind::hexion)
    {
        clone.instrument.runtime.reset();
        clone.instrument.hexionPatch = clone.instrument.hexionPatch
            ? std::make_shared<const hexion::Patch>(*clone.instrument.hexionPatch)
            : hexion::compile(hexion::Patch {});
        if (!loadProcessor(clone.instrument))
            return;
    }
    else if (clone.instrument.kind == ProcessorKind::octaform)
    {
        clone.instrument.runtime.reset();
        clone.instrument.octaformPatch = clone.instrument.octaformPatch
            ? std::make_shared<const octaform::Patch>(*clone.instrument.octaformPatch)
            : octaform::compile(octaform::defaultPatch());
        if (!loadProcessor(clone.instrument))
            return;
    }
    else if (clone.instrument.kind == ProcessorKind::kinetik)
    {
        clone.instrument.runtime.reset();
        clone.instrument.kinetikPatch = clone.instrument.kinetikPatch
            ? std::make_shared<const kinetik::Patch>(*clone.instrument.kinetikPatch)
            : kinetik::compile(kinetik::defaultPatch());
        if (!loadProcessor(clone.instrument))
            return;
    }
    else if (clone.instrument.kind == ProcessorKind::tone && !clone.sample)
    {
        clone.sample = makeTone();
    }

    const int newIdx = project.insertChannelAt(idx + 1, std::move(clone));
    if (newIdx < 0)
        return;

    workingPattern = project.patterns[static_cast<std::size_t>(activePattern)].data;
    refreshChannelPickers();
    selectChannel(newIdx);
    refreshRouting();
    mixer.refresh();
    publishEdit();
    revealRackRow(rack.instrumentRowY(newIdx));
    setStatus("Duplicated " + srcName + ".");
}

void MainContentComponent::replaceChannelById(int channelId, const juce::String& payload)
{
    int idx = -1;
    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
        if (project.channels[static_cast<std::size_t>(i)].id == channelId)
        {
            idx = i;
            break;
        }
    if (idx < 0 || project.channels[static_cast<std::size_t>(idx)].isAutomation())
        return;

    ProcessorSlot newSlot;
    std::shared_ptr<const Sample> newSample;
    if (payload == "builtin:sampler")
    {
        newSlot.kind = ProcessorKind::none;
        newSlot.name = "Sampler";
    }
    else
    {
        const auto builtIn = std::find_if(builtInGenerators.begin(), builtInGenerators.end(),
            [&](const auto& entry) { return payload == entry.payload; });
        if (builtIn != builtInGenerators.end())
        {
            newSlot = builtInSlot(*builtIn);
            if (newSlot.kind == ProcessorKind::tone)
                newSample = makeTone();
        }
        else if (payload.startsWith("vst3:"))
        {
            const auto identifier = payload.fromFirstOccurrenceOf("vst3:", false, false);
            bool found = false;
            for (const auto& desc : pluginManager.getInstruments())
            {
                if (desc.createIdentifierString() == identifier || desc.name == identifier)
                {
                    newSlot = vstSlot(desc);
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                setStatus("VST3 instrument not found in the scanned plugin catalog.");
                return;
            }
        }
        else
            return;

        if (isHostedInstrument(newSlot.kind) && !loadProcessor(newSlot))
            return;
        if (newSlot.runtime)
            newSlot.state = newSlot.runtime->saveState();
    }

    closeChannelEditorWindows(channelId);
    auto& ch = project.channels[static_cast<std::size_t>(idx)];
    const auto newName = newSlot.name;
    ch.instrument = std::move(newSlot);
    ch.file = {};
    ch.sample = std::move(newSample);
    ch.cachedSample.reset();
    ch.diskStream.reset();
    ch.automation.reset();
    project.renameChannel(idx, newName);

    workingPattern = project.patterns[static_cast<std::size_t>(activePattern)].data;
    refreshChannelPickers();
    selectChannel(idx);
    refreshRouting();
    mixer.refresh();
    publishEdit();
    setStatus("Replaced channel with " + newName + ".");
}

void MainContentComponent::customizeChannelById(int channelId, const juce::String& name,
                                                  std::uint32_t colourArgb, std::uint16_t iconId)
{
    int idx = -1;
    for (int i = 0; i < static_cast<int>(project.channels.size()); ++i)
        if (project.channels[static_cast<std::size_t>(i)].id == channelId)
        {
            idx = i;
            break;
        }
    if (idx < 0)
        return;

    project.renameChannel(idx, name);
    auto& ch = project.channels[static_cast<std::size_t>(idx)];
    ch.colourArgb = colourArgb;
    ch.iconId = iconId;
    if (ch.isAutomation() && ch.automation && colourArgb != 0)
        ch.automation->colourArgb = colourArgb;

    if (static_cast<std::size_t>(idx) < workingPattern.getChannels().size())
        workingPattern.getChannels()[static_cast<std::size_t>(idx)].name = ch.name;

    refreshChannelPickers();
    if (selectedChannel == idx)
    {
        editorsWorkspace.setCaption(Pane::piano, "Piano Roll - " + ch.name);
        if (editorsWorkspace.isOpen(Pane::piano))
            editorsWorkspace.resized();
    }
    if (samplerWindow && editingSamplerChannel == channelId)
        samplerWindow->updateTitle(ch.name, ch.destination, project.busDisplayName(ch.destination));
    if (hexionWindow && editingHexionChannel == channelId)
        hexionWindow->setName(L"HEXION  \u00b7  " + ch.name);
    if (octaformWindow && editingOctaformChannel == channelId)
        octaformWindow->setName(L"OCTAFORM  \u00b7  " + ch.name);
    if (kinetikWindow && editingKinetikChannel == channelId)
        kinetikWindow->setName(L"KINETIK  \u00b7  " + ch.name);
    if (automationWindow && editingAutomationChannel == channelId)
        automationWindow->updateTitle(ch.name);

    refreshRouting();
    mixer.refresh();
    publishEdit();
    refreshChannel();
    setStatus("Updated " + ch.name + ".");
}
}
