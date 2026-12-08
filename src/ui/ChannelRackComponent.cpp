#include "ChannelRackComponent.h"
#include "WorkspaceTheme.h"

namespace musika::ui
{

ChannelRackComponent::ChannelRackComponent(musika::engine::Pattern& pattern)
    : currentPattern(pattern)
{
}

void ChannelRackComponent::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.canvas);

    const auto& channels = currentPattern.getChannels();
    const float stepWidth = static_cast<float>(stepAreaWidth()) / static_cast<float>(currentPattern.stepCount());

    g.setColour(palette.muted);
    g.drawText("Channel", 16, 0, labelWidth - 20, 30, juce::Justification::centredLeft);
    for (int beat = 0; beat < currentPattern.getBars() * 4; ++beat)
        g.drawText(juce::String(beat + 1), labelWidth + static_cast<int>(beat * 4 * stepWidth), 0,
                   static_cast<int>(stepWidth * 4), 30, juce::Justification::centred);
    if (channels.empty())
        g.drawText("Add a sample from the Browser to start sequencing.", getLocalBounds().withTrimmedTop(36),
                   juce::Justification::centredTop);

    if (playhead >= 0.0)
    {
        const auto x = labelWidth + static_cast<float>(playhead * 4.0) * stepWidth;
        g.setColour(palette.signal);
        g.fillRect(x, 24.0f, 2.0f, 10.0f);
        juce::Path marker;
        marker.addTriangle(x - 4.0f, 23.0f, x + 6.0f, 23.0f, x + 1.0f, 29.0f);
        g.fillPath(marker);
    }

    for (int ch = 0; ch < static_cast<int>(channels.size()); ++ch)
    {
        const int y = 36 + ch * rowHeight;
        const auto& channel = channels[static_cast<size_t>(ch)];

        // Channel label
        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.28f) : palette.panel);
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 8), static_cast<float>(rowHeight - 6), 4.0f);

        g.setColour(palette.text);
        g.setFont(13.0f);
        g.drawText(channel.name, 16, y, labelWidth - 20, rowHeight - 6, juce::Justification::centredLeft);

        for (int s = 0; s < currentPattern.stepCount(); ++s)
        {
            const float x = static_cast<float>(labelWidth) + static_cast<float>(s) * stepWidth + 2.0f;
            const bool active = channel.steps[static_cast<size_t>(s)];
            const bool isBeatGroup = (s / 4) % 2 == 0;

            if (active)
                g.setColour(palette.accent);
            else
                g.setColour(isBeatGroup ? palette.raised : palette.panel);

            g.fillRoundedRectangle(x, static_cast<float>(y + 2), stepWidth - 4.0f, static_cast<float>(rowHeight - 10), 3.0f);
        }
    }
}

void ChannelRackComponent::mouseDown(const juce::MouseEvent& e)
{
    if (e.y < 36)
    {
        seeking = e.x >= labelWidth && e.mods.isLeftButtonDown();
        if (seeking)
            seekFromHeader(e.x);
        return;
    }
    const int ch = (e.y - 36) / rowHeight;
    const auto& channels = currentPattern.getChannels();
    if (ch < 0 || ch >= static_cast<int>(channels.size()))
        return;

    if (e.x < labelWidth)
    {
        selectedChannel = ch;
        if (onChannelSelected)
            onChannelSelected(selectedChannel);
        repaint();
        return;
    }

    const float stepWidth = static_cast<float>(stepAreaWidth()) / static_cast<float>(currentPattern.stepCount());
    const int step = static_cast<int>((static_cast<float>(e.x - labelWidth)) / stepWidth);

    if (step >= 0 && step < currentPattern.stepCount())
    {
        currentPattern.toggleStep(ch, step);
        if (onEdit) onEdit();
        repaint();
    }
}

void ChannelRackComponent::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(e.y < 36 && e.x >= labelWidth ? juce::MouseCursor::LeftRightResizeCursor
                                                : juce::MouseCursor::NormalCursor);
}

void ChannelRackComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (seeking)
        seekFromHeader(e.x);
}

void ChannelRackComponent::seekFromHeader(int x)
{
    if (onSeek)
    {
        const double beat = (x - labelWidth) * engine::toBeats(currentPattern.length()) / stepAreaWidth();
        onSeek(std::clamp(beat, 0.0, engine::toBeats(currentPattern.length() - 1)));
    }
}

bool ChannelRackComponent::isInterestedInDragSource(const SourceDetails& details)
{
    return details.description.toString().startsWith("musika-file:");
}

void ChannelRackComponent::itemDropped(const SourceDetails& details)
{
    if (onImport)
        onImport(juce::File(details.description.toString().fromFirstOccurrenceOf("musika-file:", false, false)));
}

bool ChannelRackComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1;
}

void ChannelRackComponent::filesDropped(const juce::StringArray& files, int, int)
{
    if (onImport && files.size() == 1)
        onImport(juce::File(files[0]));
}

} // namespace musika::ui
