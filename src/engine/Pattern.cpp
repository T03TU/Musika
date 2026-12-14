// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Pattern.h"
#include <algorithm>

namespace musika::engine
{
bool ChannelData::hasSequence() const noexcept
{
    return !notes.empty() || std::any_of(steps.begin(), steps.end(), [](bool step) { return step; });
}

std::optional<ChannelData::StepGrid> ChannelData::rackSteps() const noexcept
{
    auto grid = steps;
    for (const auto& note : notes)
    {
        const int index = note.start / ticksPerStep;
        if (note.noteNumber != rackStepPitch || note.duration != ticksPerStep || note.start % ticksPerStep != 0
            || !juce::isPositiveAndBelow(index, static_cast<int>(grid.size())) || grid[static_cast<std::size_t>(index)])
            return std::nullopt;
        grid[static_cast<std::size_t>(index)] = true;
    }
    return grid;
}

bool ChannelData::setRackStep(int index, bool active)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(steps.size())))
        return false;
    const auto grid = rackSteps();
    if (!grid || (*grid)[static_cast<std::size_t>(index)] == active)
        return false;

    const auto start = index * ticksPerStep;
    if (active)
        notes.push_back({ rackStepPitch, start, ticksPerStep, 1.0f });
    else if (steps[static_cast<std::size_t>(index)])
        steps[static_cast<std::size_t>(index)] = false;
    else
        std::erase_if(notes, [start](const auto& note) { return note.start == start; });
    return true;
}

bool ChannelData::fillRackSteps(int stepCount, int interval)
{
    const auto grid = rackSteps();
    if (!grid || stepCount < 1 || stepCount > static_cast<int>(steps.size()) || interval < 1)
        return false;

    const auto previous = notes.size();
    for (int i = 0; i < stepCount; i += interval)
        if (!(*grid)[static_cast<std::size_t>(i)])
            notes.push_back({ rackStepPitch, i * ticksPerStep, ticksPerStep, 1.0f });
    return notes.size() != previous;
}

bool ChannelData::rotateRackSteps(int stepCount, int direction)
{
    if ((direction != -1 && direction != 1) || stepCount < 2 || stepCount > static_cast<int>(steps.size())
        || !rackSteps() || !hasSequence())
        return false;
    auto rotated = *this;
    const auto wrap = [stepCount, direction](int step) { return (step + stepCount + direction) % stepCount; };
    for (int i = 0; i < stepCount; ++i)
        rotated.steps[static_cast<std::size_t>(wrap(i))] = steps[static_cast<std::size_t>(i)];
    for (auto& note : rotated.notes)
        note.start = wrap(note.start / ticksPerStep) * ticksPerStep;
    if (rotated == *this)
        return false;
    *this = std::move(rotated);
    return true;
}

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

bool Pattern::toggleRackStep(int channelIndex, int stepIndex)
{
    if (!juce::isPositiveAndBelow(channelIndex, static_cast<int>(channels.size()))
        || !juce::isPositiveAndBelow(stepIndex, stepCount()))
        return false;

    auto& row = channels[static_cast<std::size_t>(channelIndex)];
    const auto grid = row.rackSteps();
    return grid && row.setRackStep(stepIndex, !(*grid)[static_cast<std::size_t>(stepIndex)]);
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

Pattern::MoveResult Pattern::moveChannelSequence(int from, int to)
{
    const auto count = static_cast<int>(channels.size());
    if (from == to || !juce::isPositiveAndBelow(from, count) || !juce::isPositiveAndBelow(to, count))
        return MoveResult::invalidChannel;

    auto& source = channels[static_cast<std::size_t>(from)];
    auto& destination = channels[static_cast<std::size_t>(to)];
    if (!source.hasSequence())
        return MoveResult::noSequence;
    if (destination.notes.size() + source.notes.size() > maxNotesPerChannel)
        return MoveResult::noteLimit;

    destination.notes.insert(destination.notes.end(), source.notes.begin(), source.notes.end());
    for (std::size_t i = 0; i < source.steps.size(); ++i)
        destination.steps[i] = destination.steps[i] || source.steps[i];
    source.notes.clear();
    source.steps.fill(false);
    return MoveResult::moved;
}
}
