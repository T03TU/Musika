#include "ProjectSerializer.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <set>

namespace musika::storage
{
namespace
{
using Object = juce::DynamicObject;
using Array = juce::Array<juce::var>;

juce::var object(std::initializer_list<std::pair<const char*, juce::var>> properties)
{
    auto* result = new Object();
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

int integer(const juce::var& value, int min, int max, int fallback)
{
    if (!(value.isInt() || value.isInt64() || value.isDouble()))
        return fallback;
    const auto n = number(value, min, max, fallback);
    return n == std::floor(n) ? static_cast<int>(n) : fallback;
}

bool readEvents(const juce::var& item, engine::ChannelData& row)
{
    const auto steps = item.getProperty("steps", {});
    const auto notes = item.getProperty("notes", {});
    const auto* stepArray = steps.getArray();
    const auto* noteArray = notes.getArray();
    if (stepArray == nullptr || stepArray->size() != 16 || noteArray == nullptr)
        return false;

    for (int i = 0; i < stepArray->size(); ++i)
    {
        if (!(*stepArray)[i].isBool())
            return false;
        row.steps[static_cast<std::size_t>(i)] = static_cast<bool>((*stepArray)[i]);
    }

    for (const auto& value : *noteArray)
    {
        engine::MidiNoteEvent note;
        note.noteNumber = integer(value.getProperty("noteNumber", {}), 0, 127, -1);
        note.startBeat = number(value.getProperty("startBeat", {}), 0.0, 4.0, -1.0);
        note.lengthBeats = number(value.getProperty("lengthBeats", {}), 0.0, 4.0, -1.0);
        note.velocity = static_cast<float>(number(value.getProperty("velocity", {}), 0.0, 1.0, -1.0));
        if (note.noteNumber < 0 || note.startBeat < 0.0 || note.startBeat >= 4.0
            || note.lengthBeats <= 0.0 || note.startBeat + note.lengthBeats > 4.0 || note.velocity < 0.0f)
            return false;
        row.notes.push_back(note);
    }
    return true;
}

engine::ChannelData readChannel(const juce::var& entry)
{
    engine::ChannelData row;
    row.name = entry.getProperty("name", "Channel").toString();
    row.muted = static_cast<bool>(entry.getProperty("muted", false));
    row.volume = static_cast<float>(number(entry.getProperty("volume", {}), 0, 1.25, 0.8));
    row.pan = static_cast<float>(number(entry.getProperty("pan", {}), -1, 1, 0));
    row.mixerTrack = integer(entry.getProperty("mixerTrack", {}), 0, engine::busCount - 1, 0);
    return row;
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
    Array channels, patterns, clips, buses;
    const auto parent = file.getParentDirectory();
    const auto& rows = state.patterns.front().data.getChannels();
    for (std::size_t i = 0; i < state.channels.size(); ++i)
    {
        const auto& source = state.channels[i];
        const auto path = source.file.isAChildOf(parent) ? source.file.getRelativePathFrom(parent)
                                                        : source.file.getFullPathName();
        const auto& row = rows[i];
        channels.add(object({ { "id", source.id }, { "file", path }, { "name", row.name },
                              { "muted", row.muted }, { "volume", row.volume }, { "pan", row.pan },
                              { "mixerTrack", row.mixerTrack } }));
    }

    for (const auto& pattern : state.patterns)
    {
        Array sequences;
        const auto& patternRows = pattern.data.getChannels();
        for (std::size_t i = 0; i < patternRows.size(); ++i)
        {
            Array steps, notes;
            for (bool step : patternRows[i].steps)
                steps.add(step);
            for (const auto& note : patternRows[i].notes)
                notes.add(object({ { "noteNumber", note.noteNumber }, { "startBeat", note.startBeat },
                                   { "lengthBeats", note.lengthBeats }, { "velocity", note.velocity } }));
            sequences.add(object({ { "channelId", state.channels[i].id }, { "steps", steps }, { "notes", notes } }));
        }
        patterns.add(object({ { "id", pattern.id }, { "name", pattern.data.getName() }, { "sequences", sequences } }));
    }

    for (const auto& clip : state.clips)
        clips.add(object({ { "lane", clip.lane }, { "bar", clip.bar }, { "patternId", clip.patternId } }));
    for (const auto& bus : state.buses)
        buses.add(object({ { "gain", bus.gain }, { "pan", bus.pan }, { "muted", bus.muted } }));

    const auto root = object({ { "schemaVersion", 1 }, { "bpm", state.bpm }, { "channels", channels },
                               { "patterns", patterns }, { "clips", clips }, { "buses", buses } });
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
    if (!legacy && integer(root.getProperty("schemaVersion", {}), 1, 1, -1) != 1)
        return juce::Result::fail("Unsupported Musika project format.");

    engine::Project loaded;
    loaded.bpm = number(root.getProperty("bpm", {}), 20, 999, -1);
    const auto channels = root.getProperty("channels", {});
    if (loaded.bpm < 0 || channels.getArray() == nullptr || channels.size() > 128)
        return invalid;

    std::vector<engine::ChannelData> baseRows;
    int lastChannelId = 0;
    for (const auto& entry : *channels.getArray())
    {
        if (!entry.isObject())
            return invalid;
        const int id = legacy ? lastChannelId + 1 : integer(entry.getProperty("id", {}), lastChannelId + 1, 1'000'000, -1);
        if (id < 0)
            return invalid;
        lastChannelId = id;
        auto row = readChannel(entry);
        if (legacy && !readEvents(entry, row))
            return invalid;
        baseRows.push_back(std::move(row));
        const auto path = legacy ? juce::String() : entry.getProperty("file", {}).toString();
        const auto sampleFile = path.isEmpty() ? juce::File() : file.getParentDirectory().getChildFile(path);
        loaded.channels.push_back({ id, sampleFile, {} });
    }

    if (legacy)
    {
        loaded.patterns.front().data.setName(root.getProperty("patternName", "Pattern 1").toString());
        loaded.patterns.front().data.getChannels() = std::move(baseRows);
    }
    else
    {
        const auto patterns = root.getProperty("patterns", {});
        const auto clips = root.getProperty("clips", {});
        const auto buses = root.getProperty("buses", {});
        if (patterns.getArray() == nullptr || patterns.size() == 0 || patterns.size() > 128
            || clips.getArray() == nullptr || buses.getArray() == nullptr || buses.size() != engine::busCount)
            return invalid;

        loaded.patterns.clear();
        std::set<int> patternIds;
        for (const auto& item : *patterns.getArray())
        {
            const int id = integer(item.getProperty("id", {}), 1, 1'000'000, -1);
            const auto sequences = item.getProperty("sequences", {});
            if (id < 0 || !patternIds.insert(id).second || sequences.getArray() == nullptr || sequences.size() != channels.size())
                return invalid;

            engine::NamedPattern pattern { id, engine::Pattern(item.getProperty("name", "Pattern").toString()) };
            pattern.data.getChannels() = baseRows;
            for (int i = 0; i < sequences.size(); ++i)
            {
                const auto& sequence = (*sequences.getArray())[i];
                const auto index = static_cast<std::size_t>(i);
                if (integer(sequence.getProperty("channelId", {}), 1, 1'000'000, -1) != loaded.channels[index].id
                    || !readEvents(sequence, pattern.data.getChannels()[index]))
                    return invalid;
            }
            loaded.patterns.push_back(std::move(pattern));
        }

        std::set<std::pair<int, int>> occupied;
        for (const auto& item : *clips.getArray())
        {
            const int lane = integer(item.getProperty("lane", {}), 0, engine::laneCount - 1, -1);
            const int bar = integer(item.getProperty("bar", {}), 0, engine::barCount - 1, -1);
            const int id = integer(item.getProperty("patternId", {}), 1, 1'000'000, -1);
            if (lane < 0 || bar < 0 || !patternIds.contains(id) || !occupied.emplace(lane, bar).second)
                return invalid;
            loaded.clips.push_back({ lane, bar, id });
        }

        for (int i = 0; i < buses.size(); ++i)
        {
            const auto& item = (*buses.getArray())[i];
            const auto gain = number(item.getProperty("gain", {}), 0, 1.25, -1);
            const auto pan = number(item.getProperty("pan", {}), -1, 1, -2);
            const auto mute = item.getProperty("muted", {});
            if (gain < 0 || pan < -1 || !mute.isBool())
                return invalid;
            loaded.buses[static_cast<std::size_t>(i)] = { static_cast<float>(gain), static_cast<float>(pan),
                                                          static_cast<bool>(mute) };
        }
    }

    for (auto& channel : loaded.channels)
        if (channel.file != juce::File())
            channel.sample = decodeSample(channel.file);
    state = std::move(loaded);
    return juce::Result::ok();
}
}
