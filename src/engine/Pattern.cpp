#include "Pattern.h"
#include <algorithm>

namespace musika::engine
{
Pattern::Pattern(juce::String patternName) : name(std::move(patternName)) {}

bool Pattern::setBars(int newBars) noexcept
{
    if (newBars < 1 || newBars > maxPatternBars)
        return false;
    const auto end = newBars * ticksPerBar;
    for (const auto& row : channels)
    {
        if (std::any_of(row.steps.begin() + newBars * 16, row.steps.end(), [](bool step) { return step; })
            || std::any_of(row.notes.begin(), row.notes.end(),
                           [end](const auto& note) { return note.start + note.duration > end; }))
            return false;
    }
    bars = newBars;
    return true;
}

int Pattern::addChannel(const juce::String& channelName)
{
    channels.emplace_back().name = channelName;
    return static_cast<int>(channels.size()) - 1;
}

void Pattern::toggleStep(int channelIndex, int stepIndex)
{
    if (juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size()))
        && juce::isPositiveAndBelow(stepIndex, stepCount()))
    {
        auto& step = channels[static_cast<std::size_t>(channelIndex)].steps[static_cast<std::size_t>(stepIndex)];
        step = !step;
    }
}

void Pattern::addNote(int channelIndex, const MidiNoteEvent& note)
{
    if (juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size()))
        && note.start >= 0 && note.duration > 0 && note.start + note.duration <= length())
        channels[static_cast<std::size_t>(channelIndex)].notes.push_back(note);
}

void Pattern::removeNoteAt(int channelIndex, int noteNumber, Tick tick)
{
    if (juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size())))
        std::erase_if(channels[static_cast<std::size_t>(channelIndex)].notes, [&](const auto& note)
        {
            return note.noteNumber == noteNumber && tick >= note.start && tick < note.start + note.duration;
        });
}
}
