#include "Sequencer.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace musika::engine
{
namespace
{
void appendEvents(std::vector<PlaybackEvent>& events, const Pattern& pattern, double start)
{
    const auto& channels = pattern.getChannels();
    for (std::size_t index = 0; index < channels.size(); ++index)
    {
        const auto& channel = channels[index];
        for (std::size_t step = 0; step < channel.steps.size(); ++step)
            if (channel.steps[step])
                events.push_back({ start + static_cast<double>(step) * 0.25, index });

        for (const auto& note : channel.notes)
            events.push_back({ start + note.startBeat, index, note.noteNumber, note.velocity, note.lengthBeats });
    }
}

struct Stereo
{
    float left {};
    float right {};

    void add(const Stereo& other) noexcept
    {
        left += other.left;
        right += other.right;
    }

    void apply(const MixSettings& mix) noexcept
    {
        const float gain = mix.muted ? 0.0f : mix.gain;
        left *= gain * (1.0f - std::max(0.0f, mix.pan));
        right *= gain * (1.0f + std::min(0.0f, mix.pan));
    }

    float peak() const noexcept { return std::max(std::abs(left), std::abs(right)); }
};
}

PlaybackSnapshot::PlaybackSnapshot(const Project& project, int activePatternId)
    : bpm(project.bpm), buses(project.buses)
{
    const auto findPattern = [&](int id)
    {
        return std::find_if(project.patterns.begin(), project.patterns.end(),
                            [id](const NamedPattern& pattern) { return pattern.id == id; });
    };
    const auto active = findPattern(activePatternId);
    if (active != project.patterns.end())
    {
        appendEvents(patternEvents, active->data, 0.0);
        const auto& rows = active->data.getChannels();
        for (std::size_t index = 0; index < project.channels.size(); ++index)
        {
            const auto& row = rows[index];
            channels.push_back({ project.channels[index].sample, { row.volume, row.pan, row.muted }, row.mixerTrack });
        }
    }

    for (const auto& clip : project.clips)
    {
        const auto pattern = findPattern(clip.patternId);
        if (pattern != project.patterns.end())
        {
            appendEvents(songEvents, pattern->data, clip.bar * 4.0);
            songEnd = std::max(songEnd, (clip.bar + 1) * 4.0);
        }
    }

    const auto byBeat = [](const PlaybackEvent& a, const PlaybackEvent& b) { return a.beat < b.beat; };
    std::stable_sort(patternEvents.begin(), patternEvents.end(), byBeat);
    std::stable_sort(songEvents.begin(), songEvents.end(), byBeat);
}

Sequencer::~Sequencer()
{
    delete current;
    delete pending.exchange(nullptr);
    collectRetired();
}

void Sequencer::publish(const Project& project, int activePatternId)
{
    collectRetired();
    delete pending.exchange(new PlaybackSnapshot(project, activePatternId));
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
    auto previous = command.load();
    while (!command.compare_exchange_weak(previous, ((previous & ~playingBit) + resetIncrement))) {}
    displayBeat.store(0.0);
}

void Sequencer::setSongMode(bool song) noexcept
{
    auto previous = command.load();
    while (!command.compare_exchange_weak(previous, ((previous & ~(playingBit | songBit)) + resetIncrement)
                                                       | (song ? songBit : 0u))) {}
    displayBeat.store(0.0);
}

void Sequencer::render(float* const* output, int outputChannels, int frames, double sampleRate) noexcept
{
    // The message thread owns destruction. Adopt only when the previous retirement was collected.
    if (retired.load() == nullptr)
    {
        if (auto* next = pending.exchange(nullptr))
        {
            for (auto& voice : voices)
                if (voice.channel >= next->channels.size() || voice.sample != next->channels[voice.channel].sample.get())
                    voice.sample = nullptr;

            auto* previous = current;
            current = next;
            retired.store(previous);
        }
    }

    const auto requested = command.load();
    if ((requested & ~(playingBit | songBit)) != (lastCommand & ~(playingBit | songBit)))
    {
        beat = 0.0;
        previousFrameBeat = -1.0;
        voices.fill({});
    }
    lastCommand = requested;

    const bool song = (requested & songBit) != 0;
    bool playing = current != nullptr && (requested & playingBit) != 0;
    const double end = current == nullptr ? 0.0 : song ? current->songEnd : 4.0;
    const double step = current == nullptr ? 0.0 : current->bpm / (60.0 * sampleRate);
    const auto* events = current == nullptr ? nullptr : song ? &current->songEvents : &current->patternEvents;
    constexpr double epsilon = 1.0e-9;
    std::size_t eventIndex = 0;
    if (events != nullptr)
        eventIndex = static_cast<std::size_t>(std::upper_bound(events->begin(), events->end(), previousFrameBeat + epsilon,
            [](double position, const PlaybackEvent& event) { return position < event.beat; }) - events->begin());

    if (!playing)
        voices.fill({});

    std::array<float, busCount> peaks {};
    for (int frame = 0; frame < frames; ++frame)
    {
        std::array<Stereo, busCount> buses {};
        if (playing && beat + epsilon >= end)
        {
            if (song)
            {
                auto expected = requested;
                command.compare_exchange_strong(expected, requested & ~playingBit);
                playing = false;
                beat = 0.0;
                previousFrameBeat = -1.0;
                voices.fill({});
            }
            else
            {
                beat = std::max(0.0, beat - end);
                eventIndex = 0;
            }
        }

        if (playing)
        {
            while (eventIndex < events->size() && (*events)[eventIndex].beat <= beat + epsilon)
            {
                const auto& event = (*events)[eventIndex++];
                const auto* sample = current->channels[event.channel].sample.get();
                if (sample == nullptr)
                    continue;

                auto freeVoice = std::find_if(voices.begin(), voices.end(), [](const Voice& voice) { return voice.sample == nullptr; });
                auto& voice = freeVoice == voices.end() ? voices[nextVoice++ % voices.size()] : *freeVoice;
                voice = { sample, event.channel, 0.0, sample->sampleRate / sampleRate * std::exp2((event.pitch - 60) / 12.0),
                          event.duration == 0.0 ? std::numeric_limits<double>::infinity() : event.duration, event.velocity };
            }

            for (auto& voice : voices)
            {
                if (voice.sample == nullptr)
                    continue;

                const auto& audio = voice.sample->audio;
                if (voice.position >= audio.getNumSamples() || voice.remainingBeats <= epsilon)
                {
                    voice.sample = nullptr;
                    continue;
                }

                const int index = static_cast<int>(voice.position);
                const int next = std::min(index + 1, audio.getNumSamples() - 1);
                const float fraction = static_cast<float>(voice.position - index);
                const auto interpolate = [&](int channel)
                {
                    const auto* samples = audio.getReadPointer(channel);
                    return (samples[index] + (samples[next] - samples[index]) * fraction) * voice.velocity;
                };
                const auto& channel = current->channels[voice.channel];
                Stereo level { interpolate(0), interpolate(audio.getNumChannels() - 1) };
                level.apply(channel.mix);
                buses[static_cast<std::size_t>(channel.destination)].add(level);
                voice.position += voice.increment;
                voice.remainingBeats -= step;
            }

            for (std::size_t bus = 1; bus < buses.size(); ++bus)
            {
                buses[bus].apply(current->buses[bus]);
                peaks[bus] = std::max(peaks[bus], buses[bus].peak());
                buses.front().add(buses[bus]);
            }
            buses.front().apply(current->buses.front());
            peaks.front() = std::max(peaks.front(), buses.front().peak());
            previousFrameBeat = beat;
            beat += step;
        }

        for (int channel = 0; channel < outputChannels; ++channel)
            if (output[channel] != nullptr)
            {
                const auto level = buses.front();
                const float value = outputChannels == 1 ? (level.left + level.right) * 0.5f
                                                        : channel % 2 == 0 ? level.left : level.right;
                output[channel][frame] = std::clamp(value, -1.0f, 1.0f);
            }
    }

    for (std::size_t bus = 0; bus < peaks.size(); ++bus)
        meters[bus].store(std::max(peaks[bus], meters[bus].load() * 0.94f));
    displayBeat.store(beat);
}
}
