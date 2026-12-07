#include "Pattern.h"
#include <algorithm>

namespace musika::engine
{

Pattern::Pattern(juce::String patternName)
    : name(std::move(patternName))
{
    addChannel("Kick");
    addChannel("Clap");
    addChannel("HiHat");
    addChannel("Synth");
}

int Pattern::addChannel(const juce::String& channelName)
{
    ChannelData ch;
    ch.name = channelName;
    channels.push_back(std::move(ch));
    return static_cast<int>(channels.size()) - 1;
}

void Pattern::toggleStep(int channelIndex, int stepIndex)
{
    if (channelIndex < 0 || channelIndex >= static_cast<int>(channels.size()))
        return;
    if (stepIndex < 0 || stepIndex >= 16)
        return;

    auto& step = channels[static_cast<size_t>(channelIndex)].steps[static_cast<size_t>(stepIndex)];
    step = !step;
}

void Pattern::addNote(int channelIndex, const MidiNoteEvent& note)
{
    if (channelIndex < 0 || channelIndex >= static_cast<int>(channels.size()))
        return;

    channels[static_cast<size_t>(channelIndex)].notes.push_back(note);
}

void Pattern::removeNoteAt(int channelIndex, int noteNumber, double beat)
{
    if (channelIndex < 0 || channelIndex >= static_cast<int>(channels.size()))
        return;

    auto& notes = channels[static_cast<size_t>(channelIndex)].notes;
    notes.erase(
        std::remove_if(notes.begin(), notes.end(),
                       [noteNumber, beat](const MidiNoteEvent& n)
                       {
                           return n.noteNumber == noteNumber &&
                                  beat >= n.startBeat &&
                                  beat < (n.startBeat + n.lengthBeats);
                       }),
        notes.end());
}

} // namespace musika::engine
