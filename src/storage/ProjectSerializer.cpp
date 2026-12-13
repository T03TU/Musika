#include "ProjectSerializer.h"
#include "../engine/StreamSource.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace musika::storage
{
namespace
{
using namespace engine;
using Array = juce::Array<juce::var>;

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> properties)
{
    auto* result = new juce::DynamicObject();
    for (const auto& [name, value] : properties)
        result->setProperty(name, value);
    return juce::var(result);
}

double number(const juce::var& value, double min, double max, double fallback)
{
    if (!(value.isDouble() || value.isInt() || value.isInt64()))
        return fallback;
    const auto n = static_cast<double>(value);
    return std::isfinite(n) && n >= min && n <= max ? n : fallback;
}

int integer(const juce::var& value, int min, int max, int fallback = -1)
{
    const auto n = number(value, min, max, fallback);
    return n == std::floor(n) ? static_cast<int>(n) : fallback;
}

juce::String relativePath(const juce::File& source, const juce::File& parent)
{
    return source.isAChildOf(parent) ? source.getRelativePathFrom(parent) : source.getFullPathName();
}

juce::File resolvePath(const juce::var& path, const juce::File& parent)
{
    const auto name = path.toString();
    return name.isNotEmpty() ? parent.getChildFile(name) : juce::File();
}

juce::var parameterData(ProcessorKind kind, const EffectParameters& values)
{
    auto parameters = object({});
    const auto specs = effectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
        parameters.getDynamicObject()->setProperty(specs[i].id, values[i]);
    return parameters;
}

bool readParameters(const juce::var& parameters, ProcessorKind kind, std::optional<EffectParameters>& output)
{
    const auto specs = effectParameters(kind);
    if (!parameters.isObject() || specs.empty())
        return false;
    auto values = defaultEffectParameters(kind);
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        const auto& spec = specs[i];
        const auto value = number(parameters.getProperty(spec.id, spec.initial), spec.minimum, spec.maximum, -1000.0);
        const bool discrete = (kind == ProcessorKind::filter && i == lowpass::slope)
            || (kind == ProcessorKind::delay && (i == delay::sync || i == delay::division));
        if (value < spec.minimum || (discrete && value != std::floor(value)))
            return false;
        values[i] = static_cast<float>(value);
    }
    output = values;
    return true;
}

bool readMidiAssignments(const juce::var& root, Project& project, const std::set<int>& channels)
{
    const auto routes = root.getProperty("midiRoutes", Array {});
    const auto links = root.getProperty("midiLinks", Array {});
    if (!routes.isArray() || routes.size() > maxMidiAssignments || !links.isArray() || links.size() > maxMidiAssignments)
        return false;
    for (const auto& item : *routes.getArray())
    {
        MidiRoute route { item.getProperty("device", {}).toString(), integer(item.getProperty("channel", {}), 0, 16),
                          integer(item.getProperty("target", {}), 1, maxId) };
        if (!item.isObject() || route.device.isEmpty() || route.device.length() > 1024 || route.channel < 0
            || !channels.contains(route.target) || std::any_of(project.midiRoutes.begin(), project.midiRoutes.end(),
                [&](const auto& other) { return other.device == route.device && other.channel == route.channel; }))
            return false;
        project.midiRoutes.push_back(std::move(route));
    }
    for (const auto& item : *links.getArray())
    {
        const MidiControl control { item.getProperty("device", {}).toString(),
            integer(item.getProperty("channel", {}), 1, 16), integer(item.getProperty("cc", {}), 0, 119) };
        const auto parameter = integer(item.getProperty("parameter", {}), 0, static_cast<int>(MidiParameter::masterGain));
        const auto target = integer(item.getProperty("target", {}), 0, maxId);
        if (!item.isObject() || control.device.isEmpty() || control.device.length() > 1024 || control.channel < 1
            || control.number < 0 || parameter < 0 || (parameter == static_cast<int>(MidiParameter::masterGain)
                ? target != 0 : !channels.contains(target))
            || std::any_of(project.midiLinks.begin(), project.midiLinks.end(),
                [&](const auto& other) { return other.control == control; }))
            return false;
        project.midiLinks.push_back({ control, static_cast<MidiParameter>(parameter), target });
    }
    return true;
}

juce::var processorData(const ProcessorSlot& slot)
{
    auto entry = object({ { "kind", static_cast<int>(slot.kind) }, { "name", slot.name }, { "description", slot.description },
                          { "state", slot.state }, { "amount", slot.amount }, { "mix", slot.mix }, { "bypass", slot.bypass } });
    if (slot.parameters)
        entry.getDynamicObject()->setProperty("parameters", parameterData(slot.kind, *slot.parameters));
    if (slot.sidechainSource >= 0)
        entry.getDynamicObject()->setProperty("sidechainSource", slot.sidechainSource);
    if (slot.hexionPatch)
        entry.getDynamicObject()->setProperty("hexionPatch", hexion::encode(*slot.hexionPatch));
    return entry;
}

bool readProcessor(const juce::var& item, ProcessorSlot& slot, bool instrument, int version)
{
    const auto lastKind = version >= 8 ? ProcessorKind::hexion : version >= 4 ? ProcessorKind::equalizer : ProcessorKind::vst3;
    const auto kind = integer(item.getProperty("kind", {}), 1, static_cast<int>(lastKind));
    const auto amount = number(item.getProperty("amount", {}), 0, 1, -1);
    const auto mix = number(item.getProperty("mix", {}), 0, 1, -1);
    const auto bypass = item.getProperty("bypass", {});
    if (kind < 1 || amount < 0 || mix < 0 || !bypass.isBool())
        return false;
    slot.kind = static_cast<ProcessorKind>(kind);
    if (slot.kind != ProcessorKind::vst3 && instrument != (slot.kind == ProcessorKind::tone || slot.kind == ProcessorKind::hexion))
        return false;
    slot.name = item.getProperty("name", {}).toString().substring(0, 200);
    slot.description = item.getProperty("description", {}).toString();
    slot.state = item.getProperty("state", {}).toString();
    slot.amount = static_cast<float>(amount);
    slot.mix = static_cast<float>(mix);
    slot.bypass = static_cast<bool>(bypass);
    if (version >= 6 && item.hasProperty("sidechainSource"))
    {
        slot.sidechainSource = integer(item.getProperty("sidechainSource", {}), 1, maxBusCount - 1);
        if (instrument || slot.kind != ProcessorKind::compressor || slot.sidechainSource < 0)
            return false;
    }
    if (item.hasProperty("parameters"))
    {
        if (version < 4 || !readParameters(item.getProperty("parameters", {}), slot.kind, slot.parameters))
            return false;
    }
    else if (slot.kind == ProcessorKind::equalizer)
        return false;
    if (slot.kind == ProcessorKind::hexion)
    {
        slot.hexionPatch = hexion::decode(item.getProperty("hexionPatch", {}));
        if (!slot.hexionPatch)
            return false;
    }
    return slot.name.isNotEmpty() && (slot.kind != ProcessorKind::vst3 || slot.description.isNotEmpty());
}

bool readEvents(const juce::var& item, Pattern& pattern, ChannelData& row, int version)
{
    const auto steps = item.getProperty("steps", {});
    const auto notes = item.getProperty("notes", {});
    if (!steps.isArray() || steps.size() != pattern.stepCount() || !notes.isArray() || notes.size() > maxNotesPerChannel)
        return false;

    for (int i = 0; i < steps.size(); ++i)
    {
        if (!steps[i].isBool())
            return false;
        row.steps[static_cast<std::size_t>(i)] = static_cast<bool>(steps[i]);
    }

    for (const auto& value : *notes.getArray())
    {
        MidiNoteEvent note;
        note.noteNumber = integer(value.getProperty("noteNumber", {}), 0, 127);
        note.velocity = static_cast<float>(number(value.getProperty("velocity", {}), 0.0, 1.0, -1.0));
        note.pan = static_cast<float>(number(value.getProperty("pan", 0.0), -1.0, 1.0, 2.0));
        if (version >= 2)
        {
            note.start = integer(value.getProperty("start", {}), 0, pattern.length() - 1);
            note.duration = integer(value.getProperty("duration", {}), 1, pattern.length());
        }
        else
        {
            const auto start = number(value.getProperty("startBeat", {}), 0.0, 4.0, -1.0);
            const auto duration = number(value.getProperty("lengthBeats", {}), 0.0, 4.0, -1.0);
            if (start < 0.0 || start >= 4.0 || duration <= 0.0 || start + duration > 4.0)
                return false;
            note.start = std::clamp(toTicks(start), 0, pattern.length() - 1);
            note.duration = std::clamp(toTicks(duration), 1, pattern.length() - note.start);
        }
        if (note.noteNumber < 0 || note.velocity < 0.0f || note.pan > 1.0f || note.start < 0 || note.duration < 1
            || note.start + note.duration > pattern.length())
            return false;
        row.notes.push_back(note);
    }
    return true;
}

bool readBuses(const juce::var& array, Project& project, int version)
{
    if (!array.isArray() || array.size() < 1 || array.size() > maxBusCount
        || (version == 1 && array.size() != defaultBusCount))
        return false;
    project.buses.resize(static_cast<std::size_t>(array.size()));
    for (int i = 0; i < array.size(); ++i)
    {
        const auto& item = array[i];
        const auto gain = number(item.getProperty("gain", {}), 0, version >= 6 ? maxBusGain : 1.25, -1);
        const auto pan = number(item.getProperty("pan", {}), -1, 1, -2);
        const auto mute = item.getProperty("muted", {});
        if (gain < 0 || pan < -1 || !mute.isBool())
            return false;

        auto& bus = project.buses[static_cast<std::size_t>(i)];
        static_cast<MixSettings&>(bus) = { static_cast<float>(gain), static_cast<float>(pan), static_cast<bool>(mute) };
        if (version >= 2)
        {
            const auto sends = item.getProperty("sends", {});
            if (!sends.isArray() || sends.size() >= array.size())
                return false;
            bus.sends.clear();
            for (const auto& send : *sends.getArray())
            {
                const auto sidechain = version >= 6 ? send.getProperty("sidechain", false) : juce::var(false);
                if (!sidechain.isBool())
                    return false;
                bus.sends.push_back({ integer(send.getProperty("destination", {}), 0, array.size() - 1),
                                      static_cast<float>(number(send.getProperty("gain", {}), 0, 1.25, -1)),
                                      static_cast<bool>(sidechain) });
            }
        }
        if (version >= 3)
        {
            const auto effects = item.getProperty("effects", {});
            if (!effects.isArray() || effects.size() > maxEffects)
                return false;
            for (const auto& effect : *effects.getArray())
                if (!readProcessor(effect, bus.effects.emplace_back(), false, version))
                    return false;
        }
        if (version >= 6)
        {
            for (const auto& [key, field] : std::initializer_list<std::pair<const char*, bool Bus::*>> {
                     { "invertPolarity", &Bus::invertPolarity }, { "swapStereo", &Bus::swapStereo },
                     { "circularPan", &Bus::circularPan }, { "bypassEffects", &Bus::bypassEffects } })
            {
                const auto flag = item.getProperty(key, false);
                if (!flag.isBool())
                    return false;
                bus.*field = static_cast<bool>(flag);
            }
            bus.stereoWidth = static_cast<float>(number(item.getProperty("stereoWidth", 1.0), 0, 2, -1));
            if (bus.stereoWidth < 0 || (item.hasProperty("trackEQ")
                && !readParameters(item.getProperty("trackEQ", {}), ProcessorKind::equalizer, bus.trackEQ)))
                return false;
        }
        if (version >= 9 && item.hasProperty("inputBinding"))
        {
            const auto binding = item.getProperty("inputBinding", {});
            if (!binding.isObject())
                return false;
            const int leftChannel = integer(binding.getProperty("leftChannel", -1), -1, maxInputChannels - 1, -2);
            const int rightChannel = integer(binding.getProperty("rightChannel", -1), -1, maxInputChannels - 1, -2);
            const auto recordArmed = binding.getProperty("recordArmed", false);
            const int pickup = integer(binding.getProperty("pickup", 0), 0, 4, -1);
            const int monitorMode = integer(binding.getProperty("monitorMode", 1), 0, 2, -1);
            const auto alwaysMeterExt = binding.getProperty("alwaysMeterExt", false);
            const int manualIdcSamples = integer(binding.getProperty("manualIdcSamples", 0),
                                                 -maxManualIdcSamples, maxManualIdcSamples, maxManualIdcSamples + 1);
            if (leftChannel < -1 || rightChannel < -1
                || (leftChannel == -1 && rightChannel != -1)
                || (i == 0 && (leftChannel != -1 || rightChannel != -1))
                || !recordArmed.isBool() || pickup < 0 || monitorMode < 0 || !alwaysMeterExt.isBool()
                || std::abs(manualIdcSamples) > maxManualIdcSamples)
                return false;
            bus.inputBinding = {
                leftChannel,
                rightChannel,
                static_cast<bool>(recordArmed),
                static_cast<RecordingPickup>(pickup),
                static_cast<MonitorMode>(monitorMode),
                static_cast<bool>(alwaysMeterExt),
                manualIdcSamples
            };
        }
    }
    std::vector<int> order;
    if (!routingOrder(project.buses, order))
        return false;
    for (int i = 0; i < array.size(); ++i)
        for (const auto& effect : project.buses[static_cast<std::size_t>(i)].effects)
            if (effect.sidechainSource >= 0 && !hasSidechain(project.buses, effect.sidechainSource, i))
                return false;
    return true;
}

bool readArrangement(const juce::var& root, const juce::File& parent, Project& project, int version)
{
    const auto clips = root.getProperty("clips", {});
    if (!clips.isArray() || clips.size() > maxClips)
        return false;

    if (version >= 2)
    {
        const auto lanes = root.getProperty("lanes", {});
        const auto assets = root.getProperty("assets", {});
        if (!lanes.isArray() || lanes.size() < 1 || lanes.size() > maxLanes
            || !assets.isArray() || assets.size() > maxAudioAssets)
            return false;
        project.lanes.clear();
        for (const auto& lane : *lanes.getArray())
        {
            if (!lane.isString() || lane.toString().trim().isEmpty() || lane.toString().length() > 80)
                return false;
            project.lanes.add(lane.toString());
        }

        std::set<int> ids;
        for (const auto& asset : *assets.getArray())
        {
            const auto id = integer(asset.getProperty("id", {}), 1, maxId);
            const auto file = resolvePath(asset.getProperty("file", {}), parent);
            const auto sampleRate = number(asset.getProperty("sampleRate", {}), 1000, 384000, -1.0);
            const auto frames = integer(asset.getProperty("frames", {}), 1, 2'000'000'000);
            if (id < 1 || !ids.insert(id).second || file == juce::File() || sampleRate < 0.0 || frames < 1)
                return false;
            const auto keepInRack = version >= 5 ? asset.getProperty("keepInRack", false) : juce::var(false);
            if (!keepInRack.isBool())
                return false;
            project.assets.push_back({ id, file, sampleRate, frames, {}, static_cast<bool>(keepInRack) });
        }
    }

    std::set<int> ids;
    std::set<std::pair<int, int>> legacyCells;
    for (const auto& item : *clips.getArray())
    {
        Clip clip;
        clip.id = version == 1 ? static_cast<int>(project.clips.size()) + 1 : integer(item.getProperty("id", {}), 1, maxId);
        clip.lane = integer(item.getProperty("lane", {}), 0, project.lanes.size() - 1);
        clip.start = version == 1 ? integer(item.getProperty("bar", {}), 0, 15) * ticksPerBar
                                   : integer(item.getProperty("start", {}), 0, timelineLimit - 1);
        if (clip.id < 1 || !ids.insert(clip.id).second || clip.lane < 0 || clip.start < 0)
            return false;
        if (version == 1 && !legacyCells.emplace(clip.lane, clip.start).second)
            return false;

        const auto kind = version == 1 ? juce::String("pattern") : item.getProperty("kind", {}).toString();
        if (kind == "pattern")
        {
            clip.patternId = integer(item.getProperty("patternId", {}), 1, maxId);
            const auto* pattern = project.findPattern(clip.patternId);
            if (pattern == nullptr || clip.start + pattern->data.length() > timelineLimit)
                return false;
        }
        else if (kind == "audio")
        {
            clip.assetId = integer(item.getProperty("assetId", {}), 1, maxId);
            const auto* asset = project.findAsset(clip.assetId);
            if (asset == nullptr)
                return false;
            const auto assetFrames = static_cast<int>(asset->frames);
            clip.sourceStart = integer(item.getProperty("sourceStart", {}), 0, assetFrames - 1);
            clip.sourceLength = integer(item.getProperty("sourceLength", {}), 1, assetFrames);
            clip.fadeIn = integer(item.getProperty("fadeIn", {}), 0, assetFrames);
            clip.fadeOut = integer(item.getProperty("fadeOut", {}), 0, assetFrames);
            clip.fadeInOffset = integer(item.getProperty("fadeInOffset", 0), 0, assetFrames);
            clip.fadeOutOffset = integer(item.getProperty("fadeOutOffset", 0), 0, assetFrames);
            clip.destination = integer(item.getProperty("destination", {}), 0, static_cast<int>(project.buses.size()) - 1);
            if (clip.sourceStart < 0 || clip.sourceLength < 1 || clip.sourceStart + clip.sourceLength > asset->frames
                || clip.fadeIn < 0 || clip.fadeOut < 0 || clip.fadeInOffset < 0 || clip.fadeOutOffset < 0 || clip.destination < 0
                || toBeats(clip.start) + project.clipBeats(clip) > toBeats(timelineLimit) + 1.0e-9)
                return false;
        }
        else
            return false;

        project.clips.push_back(clip);
    }
    return true;
}
}

std::shared_ptr<const engine::Sample> ProjectSerializer::decodeSample(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    constexpr juce::int64 sampleLimit = 8'000'000;
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > sampleLimit
        || reader->numChannels == 0 || !std::isfinite(reader->sampleRate) || reader->sampleRate <= 0.0)
        return {};

    auto sample = std::make_shared<engine::Sample>();
    sample->sampleRate = reader->sampleRate;
    sample->audio.setSize(reader->numChannels == 1 ? 1 : 2, static_cast<int>(reader->lengthInSamples));
    if (!reader->read(&sample->audio, 0, sample->audio.getNumSamples(), 0, true, true))
        return {};
    for (int channel = 0; channel < sample->audio.getNumChannels(); ++channel)
        for (int frame = 0; frame < sample->audio.getNumSamples(); ++frame)
            if (!std::isfinite(sample->audio.getSample(channel, frame)))
                sample->audio.setSample(channel, frame, 0.0f);
    return sample;
}

juce::Result ProjectSerializer::saveProject(const juce::File& file, const engine::Project& state)
{
    Array channels, patterns, lanes, assets, clips, buses;
    const auto parent = file.getParentDirectory();
    int version = 2;
    for (const auto& channel : state.channels)
    {
        auto entry = object({ { "id", channel.id }, { "file", relativePath(channel.file, parent) }, { "name", channel.name },
                              { "muted", channel.mix.muted }, { "volume", channel.mix.gain }, { "pan", channel.mix.pan },
                              { "mixerTrack", channel.destination } });
        if (channel.instrument.kind != ProcessorKind::none)
        {
            entry.getDynamicObject()->setProperty("instrument", processorData(channel.instrument));
            version = 3;
        }
        channels.add(entry);
    }

    for (const auto& pattern : state.patterns)
    {
        Array sequences;
        const auto& rows = pattern.data.getChannels();
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            Array steps, notes;
            for (int step = 0; step < pattern.data.stepCount(); ++step)
                steps.add(rows[i].steps[static_cast<std::size_t>(step)]);
            for (const auto& note : rows[i].notes)
            {
                auto entry = object({ { "noteNumber", note.noteNumber }, { "start", note.start },
                                      { "duration", note.duration }, { "velocity", note.velocity } });
                if (note.pan != 0.0f)
                    entry.getDynamicObject()->setProperty("pan", note.pan);
                notes.add(entry);
            }
            sequences.add(object({ { "channelId", state.channels[i].id }, { "steps", steps }, { "notes", notes } }));
        }
        patterns.add(object({ { "id", pattern.id }, { "name", pattern.data.getName() }, { "bars", pattern.data.getBars() },
                              { "sequences", sequences } }));
    }

    for (const auto& lane : state.lanes)
        lanes.add(lane);
    for (const auto& asset : state.assets)
    {
        auto entry = object({ { "id", asset.id }, { "file", relativePath(asset.file, parent) },
                              { "sampleRate", asset.sampleRate }, { "frames", asset.frames } });
        if (asset.keepInRack)
        {
            entry.getDynamicObject()->setProperty("keepInRack", true);
            version = 5;
        }
        assets.add(entry);
    }
    for (const auto& clip : state.clips)
    {
        auto entry = object({ { "id", clip.id }, { "lane", clip.lane }, { "start", clip.start },
                              { "kind", clip.isAudio() ? "audio" : "pattern" } });
        auto& details = *entry.getDynamicObject();
        if (clip.isAudio())
        {
            details.setProperty("assetId", clip.assetId);
            details.setProperty("sourceStart", clip.sourceStart);
            details.setProperty("sourceLength", clip.sourceLength);
            details.setProperty("fadeIn", clip.fadeIn);
            details.setProperty("fadeOut", clip.fadeOut);
            details.setProperty("fadeInOffset", clip.fadeInOffset);
            details.setProperty("fadeOutOffset", clip.fadeOutOffset);
            details.setProperty("destination", clip.destination);
        }
        else
            details.setProperty("patternId", clip.patternId);
        clips.add(entry);
    }
    bool usesInputBinding = false;
    for (const auto& bus : state.buses)
    {
        Array sends;
        for (const auto& send : bus.sends)
        {
            auto data = object({ { "destination", send.destination }, { "gain", send.gain } });
            if (send.sidechain)
            {
                data.getDynamicObject()->setProperty("sidechain", true);
                version = 6;
            }
            sends.add(data);
        }
        Array effects;
        for (const auto& effect : bus.effects)
        {
            effects.add(processorData(effect));
            if (effect.parameters)
                version = std::max(version, 4);
            if (effect.sidechainSource >= 0)
                version = 6;
        }
        if (!bus.effects.empty())
            version = std::max(version, 3);
        auto data = object({ { "gain", bus.gain }, { "pan", bus.pan }, { "muted", bus.muted },
                             { "sends", sends }, { "effects", effects } });
        if (bus.invertPolarity || bus.swapStereo || bus.circularPan || bus.bypassEffects
            || bus.stereoWidth != 1.0f || bus.trackEQ || bus.gain > 1.25f)
        {
            version = 6;
            auto& properties = *data.getDynamicObject();
            properties.setProperty("invertPolarity", bus.invertPolarity);
            properties.setProperty("swapStereo", bus.swapStereo);
            properties.setProperty("circularPan", bus.circularPan);
            properties.setProperty("bypassEffects", bus.bypassEffects);
            properties.setProperty("stereoWidth", bus.stereoWidth);
            if (bus.trackEQ)
                properties.setProperty("trackEQ", parameterData(ProcessorKind::equalizer, *bus.trackEQ));
        }
        if (bus.inputBinding != MixerInputBinding{})
        {
            usesInputBinding = true;
            data.getDynamicObject()->setProperty("inputBinding", object({
                { "leftChannel", bus.inputBinding.leftChannel },
                { "rightChannel", bus.inputBinding.rightChannel },
                { "recordArmed", bus.inputBinding.recordArmed },
                { "pickup", static_cast<int>(bus.inputBinding.pickup) },
                { "monitorMode", static_cast<int>(bus.inputBinding.monitorMode) },
                { "alwaysMeterExt", bus.inputBinding.alwaysMeterExt },
                { "manualIdcSamples", bus.inputBinding.manualIdcSamples }
            }));
        }
        buses.add(data);
    }

    const bool usesMidi = !state.midiRoutes.empty() || !state.midiLinks.empty();
    const bool usesHexion = std::any_of(state.channels.begin(), state.channels.end(),
        [](const auto& channel) { return channel.instrument.kind == ProcessorKind::hexion; });
    const int schemaVersion = usesInputBinding ? 9 : usesHexion ? 8 : usesMidi ? 7 : version;
    const auto root = object({ { "schemaVersion", schemaVersion }, { "bpm", state.bpm }, { "channels", channels },
                               { "patterns", patterns }, { "lanes", lanes }, { "assets", assets },
                               { "clips", clips }, { "buses", buses } });
    if (usesMidi || usesHexion)
    {
        Array routes, links;
        for (const auto& route : state.midiRoutes)
            routes.add(object({ { "device", route.device }, { "channel", route.channel }, { "target", route.target } }));
        for (const auto& link : state.midiLinks)
            links.add(object({ { "device", link.control.device }, { "channel", link.control.channel },
                { "cc", link.control.number }, { "parameter", static_cast<int>(link.parameter) }, { "target", link.target } }));
        root.getDynamicObject()->setProperty("midiRoutes", routes);
        root.getDynamicObject()->setProperty("midiLinks", links);
    }
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithText(juce::JSON::toString(root)) || !temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not save " + file.getFileName());
    return juce::Result::ok();
}

juce::Result ProjectSerializer::loadProject(const juce::File& file, engine::Project& state)
{
    const auto invalid = juce::Result::fail("The project is incomplete or contains invalid data.");
    const auto root = juce::JSON::parse(file);
    if (!root.isObject())
        return invalid;

    const bool legacy = !root.hasProperty("schemaVersion") && root.getProperty("version", {}).toString() == "0.1.0";
    const int version = legacy ? 0 : integer(root.getProperty("schemaVersion", {}), 1, 9);
    if (version < 0)
        return juce::Result::fail("Unsupported Musika project format.");

    Project loaded;
    loaded.bpm = number(root.getProperty("bpm", {}), 20, 999, -1);
    const auto channels = root.getProperty("channels", {});
    if (loaded.bpm < 0 || !channels.isArray() || channels.size() > maxChannels
        || (!legacy && !readBuses(root.getProperty("buses", {}), loaded, version)))
        return invalid;

    std::set<int> channelIds;
    const auto parent = file.getParentDirectory();
    for (const auto& entry : *channels.getArray())
    {
        if (!entry.isObject())
            return invalid;
        const int id = legacy ? static_cast<int>(loaded.channels.size()) + 1 : integer(entry.getProperty("id", {}), 1, maxId);
        if (id < 1 || !channelIds.insert(id).second)
            return invalid;
        auto& channel = loaded.channels.emplace_back();
        channel.id = id;
        channel.name = entry.getProperty("name", "Channel").toString();
        channel.file = legacy ? juce::File() : resolvePath(entry.getProperty("file", {}), parent);
        channel.mix.muted = static_cast<bool>(entry.getProperty("muted", false));
        channel.mix.gain = static_cast<float>(number(entry.getProperty("volume", {}), 0, 1.25, 0.8));
        channel.mix.pan = static_cast<float>(number(entry.getProperty("pan", {}), -1, 1, 0));
        channel.destination = integer(entry.getProperty("mixerTrack", {}), 0, static_cast<int>(loaded.buses.size()) - 1, 0);
        if (version >= 3 && entry.hasProperty("instrument")
            && !readProcessor(entry.getProperty("instrument", {}), channel.instrument, true, version))
            return invalid;
    }

    if (version >= 7 && !readMidiAssignments(root, loaded, channelIds))
        return invalid;

    if (legacy)
    {
        auto& pattern = loaded.patterns.front().data;
        pattern.setName(root.getProperty("patternName", "Pattern 1").toString());
        for (int i = 0; i < channels.size(); ++i)
        {
            pattern.addChannel(loaded.channels[static_cast<std::size_t>(i)].name);
            if (!readEvents(channels[i], pattern, pattern.getChannels().back(), version))
                return invalid;
        }
    }
    else
    {
        const auto patterns = root.getProperty("patterns", {});
        if (!patterns.isArray() || patterns.size() == 0 || patterns.size() > maxPatterns)
            return invalid;

        loaded.patterns.clear();
        std::set<int> patternIds;
        for (const auto& item : *patterns.getArray())
        {
            const int id = integer(item.getProperty("id", {}), 1, maxId);
            const auto sequences = item.getProperty("sequences", {});
            if (id < 1 || !patternIds.insert(id).second || !sequences.isArray() || sequences.size() != channels.size())
                return invalid;

            NamedPattern pattern { id, Pattern(item.getProperty("name", "Pattern").toString()) };
            if (version >= 2 && !pattern.data.setBars(integer(item.getProperty("bars", {}), 1, maxPatternBars)))
                return invalid;
            for (const auto& channel : loaded.channels)
                pattern.data.addChannel(channel.name);

            std::set<int> referencedChannels;
            for (const auto& sequence : *sequences.getArray())
            {
                const auto channelId = integer(sequence.getProperty("channelId", {}), 1, maxId);
                const auto found = std::find_if(loaded.channels.begin(), loaded.channels.end(),
                                                [channelId](const auto& channel) { return channel.id == channelId; });
                if (found == loaded.channels.end() || !referencedChannels.insert(channelId).second)
                    return invalid;
                auto& row = pattern.data.getChannels()[static_cast<std::size_t>(found - loaded.channels.begin())];
                if (!readEvents(sequence, pattern.data, row, version))
                    return invalid;
            }
            loaded.patterns.push_back(std::move(pattern));
        }
        if (!readArrangement(root, parent, loaded, version))
            return invalid;
    }

    for (auto& channel : loaded.channels)
        if (channel.instrument.kind == ProcessorKind::tone)
            channel.sample = makeTone();
        else if (channel.instrument.kind == ProcessorKind::none && channel.file != juce::File())
            channel.sample = decodeSample(channel.file);
    for (auto& asset : loaded.assets)
        if (auto stream = StreamSource::open(asset.file);
            stream && stream->sampleRate() == asset.sampleRate && stream->length() >= asset.frames)
            asset.stream = std::move(stream);

    state = std::move(loaded);
    return juce::Result::ok();
}
}
