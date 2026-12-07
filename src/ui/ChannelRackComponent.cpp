#include "ChannelRackComponent.h"

namespace musika::ui
{

ChannelRackComponent::ChannelRackComponent(musika::engine::Pattern& pattern)
    : currentPattern(pattern)
{
}

void ChannelRackComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF23252C));

    const auto& channels = currentPattern.getChannels();
    const int stepAreaWidth = juce::jmax(1, getWidth() - labelWidth - 16);
    const float stepWidth = static_cast<float>(stepAreaWidth) / static_cast<float>(numSteps);

    g.setColour(juce::Colour(0xFFB8C7CC));
    g.drawText("Channel", 16, 0, labelWidth - 20, 30, juce::Justification::centredLeft);
    for (int beat = 0; beat < 4; ++beat)
        g.drawText(juce::String(beat + 1), labelWidth + static_cast<int>(beat * 4 * stepWidth), 0,
                   static_cast<int>(stepWidth * 4), 30, juce::Justification::centred);
    if (channels.empty())
        g.drawText("Add a sample from the Browser to start sequencing.", getLocalBounds().withTrimmedTop(36),
                   juce::Justification::centredTop);

    if (playhead >= 0.0)
    {
        const auto x = labelWidth + static_cast<float>(playhead * 4.0) * stepWidth;
        g.setColour(juce::Colour(0xFF80EADF));
        g.fillRect(x, 24.0f, 2.0f, 10.0f);
    }

    for (int ch = 0; ch < static_cast<int>(channels.size()); ++ch)
    {
        const int y = 36 + ch * rowHeight;
        const auto& channel = channels[static_cast<size_t>(ch)];

        // Channel label
        g.setColour(ch == selectedChannel ? juce::Colour(0xFF315653) : juce::Colour(0xFF2D303A));
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 8), static_cast<float>(rowHeight - 6), 4.0f);

        g.setColour(juce::Colours::white);
        g.setFont(13.0f);
        g.drawText(channel.name, 16, y, labelWidth - 20, rowHeight - 6, juce::Justification::centredLeft);

        // 16 step buttons
        for (int s = 0; s < numSteps; ++s)
        {
            const float x = static_cast<float>(labelWidth) + static_cast<float>(s) * stepWidth + 2.0f;
            const bool active = channel.steps[static_cast<size_t>(s)];
            const bool isBeatGroup = (s / 4) % 2 == 0;

            if (active)
                g.setColour(juce::Colour(0xFF48C8B5));
            else
                g.setColour(isBeatGroup ? juce::Colour(0xFF343742) : juce::Colour(0xFF2B2D36));

            g.fillRoundedRectangle(x, static_cast<float>(y + 2), stepWidth - 4.0f, static_cast<float>(rowHeight - 10), 3.0f);
        }
    }
}

void ChannelRackComponent::mouseDown(const juce::MouseEvent& e)
{
    if (e.y < 36)
        return;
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

    const int stepAreaWidth = juce::jmax(1, getWidth() - labelWidth - 16);
    const float stepWidth = static_cast<float>(stepAreaWidth) / static_cast<float>(numSteps);
    const int step = static_cast<int>((static_cast<float>(e.x - labelWidth)) / stepWidth);

    if (step >= 0 && step < numSteps)
    {
        currentPattern.toggleStep(ch, step);
        if (onEdit) onEdit();
        repaint();
    }
}

} // namespace musika::ui
