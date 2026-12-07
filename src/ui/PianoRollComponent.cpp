#include "PianoRollComponent.h"
#include <cmath>

namespace musika::ui
{

PianoRollComponent::PianoRollComponent(musika::engine::Pattern& pattern)
    : currentPattern(pattern)
{
}

void PianoRollComponent::setChannelIndex(int channelIndex)
{
    resizingNote = -1;
    activeChannel = channelIndex;
    repaint();
}

void PianoRollComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF1B1D23));

    const int numRows = highestNote - lowestNote + 1;
    const float rowHeight = static_cast<float>(getHeight()) / static_cast<float>(numRows);
    const float gridWidth = static_cast<float>(juce::jmax(1, getWidth() - keyWidth));
    const float beatWidth = gridWidth / static_cast<float>(totalBeats);

    // Draw piano keys and horizontal rows
    for (int i = 0; i < numRows; ++i)
    {
        const int note = highestNote - i;
        const float y = static_cast<float>(i) * rowHeight;
        const int pitchClass = note % 12;
        const bool isBlackKey = (pitchClass == 1 || pitchClass == 3 || pitchClass == 6 || pitchClass == 8 || pitchClass == 10);

        g.setColour(isBlackKey ? juce::Colour(0xFF15161B) : juce::Colour(0xFF202229));
        g.fillRect(static_cast<float>(keyWidth), y, gridWidth, rowHeight);

        g.setColour(isBlackKey ? juce::Colour(0xFF22242B) : juce::Colour(0xFFD0D3DC));
        g.fillRect(0.0f, y, static_cast<float>(keyWidth - 2), rowHeight - 1.0f);

        if (pitchClass == 0)
        {
            g.setColour(juce::Colour(0xFF20262A));
            g.setFont(12.0f);
            g.drawText(juce::String("C") + juce::String(note / 12 - 1), 4, static_cast<int>(y),
                       keyWidth - 9, static_cast<int>(rowHeight), juce::Justification::centredRight);
        }

        g.setColour(juce::Colour(0xFF2B2E38));
        g.drawHorizontalLine(static_cast<int>(y), static_cast<float>(keyWidth), static_cast<float>(getWidth()));
    }

    // Draw vertical beat/subdivision lines
    for (int b = 0; b <= totalBeats * 4; ++b)
    {
        const float x = static_cast<float>(keyWidth) + (static_cast<float>(b) * 0.25f) * beatWidth;
        g.setColour(b % 4 == 0 ? juce::Colour(0xFF3E424F) : juce::Colour(0xFF262932));
        g.drawVerticalLine(static_cast<int>(x), 0.0f, static_cast<float>(getHeight()));
    }

    // Draw MIDI notes for active channel
    const auto& channels = currentPattern.getChannels();
    if (activeChannel >= 0 && activeChannel < static_cast<int>(channels.size()))
    {
        for (const auto& note : channels[static_cast<size_t>(activeChannel)].notes)
        {
            if (note.noteNumber < lowestNote || note.noteNumber > highestNote)
                continue;

            const int row = highestNote - note.noteNumber;
            const float x = static_cast<float>(keyWidth) + static_cast<float>(note.startBeat) * beatWidth;
            const float y = static_cast<float>(row) * rowHeight + 1.0f;
            const float w = static_cast<float>(note.lengthBeats) * beatWidth - 2.0f;

            g.setColour(juce::Colour(0xFF48C8B5));
            g.fillRoundedRectangle(x, y, juce::jmax(6.0f, w), juce::jmax(4.0f, rowHeight - 2.0f), 3.0f);
        }
    }
    if (playhead >= 0.0)
    {
        g.setColour(juce::Colour(0xFF80EADF));
        g.drawVerticalLine(keyWidth + static_cast<int>(playhead * beatWidth), 0.0f, static_cast<float>(getHeight()));
    }
}

void PianoRollComponent::mouseDown(const juce::MouseEvent& e)
{
    resizingNote = -1;
    auto& channels = currentPattern.getChannels();
    if (e.x < keyWidth || e.x >= getWidth() || !juce::isPositiveAndBelow(activeChannel, static_cast<int>(channels.size())))
        return;

    constexpr int numRows = highestNote - lowestNote + 1;
    const auto row = juce::jlimit(0, numRows - 1, e.y * numRows / getHeight());
    const int pitch = highestNote - row;
    const double beatWidth = static_cast<double>(getWidth() - keyWidth) / totalBeats;
    const double rawBeat = (e.x - keyWidth) / beatWidth;
    auto& notes = channels[static_cast<std::size_t>(activeChannel)].notes;

    if (e.mods.isRightButtonDown())
    {
        const auto oldSize = notes.size();
        currentPattern.removeNoteAt(activeChannel, pitch, rawBeat);
        if (notes.size() == oldSize)
            return;
    }
    else if (e.mods.isLeftButtonDown())
    {
        for (std::size_t i = notes.size(); i > 0; --i)
        {
            const auto& note = notes[i - 1];
            if (note.noteNumber != pitch || rawBeat < note.startBeat || rawBeat >= note.startBeat + note.lengthBeats)
                continue;
            if ((note.startBeat + note.lengthBeats - rawBeat) * beatWidth <= 8.0)
                resizingNote = static_cast<int>(i - 1);
            return;
        }

        const double start = std::floor(rawBeat / snapBeats) * snapBeats;
        currentPattern.addNote(activeChannel, { pitch, start, snapBeats, 0.8f });
        resizingNote = static_cast<int>(notes.size()) - 1;
    }
    else
    {
        return;
    }

    if (onEdit) onEdit();
    repaint();
}

void PianoRollComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (resizingNote < 0)
        return;

    auto& notes = currentPattern.getChannels()[static_cast<std::size_t>(activeChannel)].notes;
    if (!juce::isPositiveAndBelow(resizingNote, static_cast<int>(notes.size())))
        return;

    auto& note = notes[static_cast<std::size_t>(resizingNote)];
    const double rawBeat = totalBeats * static_cast<double>(e.x - keyWidth) / (getWidth() - keyWidth);
    const double end = juce::jlimit(note.startBeat + snapBeats, static_cast<double>(totalBeats),
                                    std::round(rawBeat / snapBeats) * snapBeats);
    if (note.lengthBeats != end - note.startBeat)
    {
        note.lengthBeats = end - note.startBeat;
        if (onEdit) onEdit();
        repaint();
    }
}
}
