#include "PlaylistComponent.h"
#include <algorithm>

namespace musika::ui
{
void PlaylistComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF1B2025));
    g.setFont(14.0f);
    for (int lane = 0; lane < engine::laneCount; ++lane)
    {
        const int y = rulerHeight + lane * laneHeight;
        g.setColour(juce::Colour(lane % 2 == 0 ? 0xFF222930 : 0xFF1E252B));
        g.fillRect(0, y, getWidth(), laneHeight - 1);
        g.setColour(juce::Colour(0xFFB8C7CC));
        g.drawText("Lane " + juce::String(lane + 1), 10, y, headerWidth - 16, laneHeight, juce::Justification::centredLeft);
    }

    for (int bar = 0; bar <= engine::barCount; ++bar)
    {
        const int x = headerWidth + bar * barWidth;
        g.setColour(juce::Colour(bar % 4 == 0 ? 0xFF495761 : 0xFF343E47));
        g.drawVerticalLine(x, 0.0f, static_cast<float>(rulerHeight + engine::laneCount * laneHeight));
        if (bar < engine::barCount)
        {
            g.setColour(juce::Colour(0xFFB8C7CC));
            g.drawText(juce::String(bar + 1), x + 8, 0, barWidth - 8, rulerHeight, juce::Justification::centredLeft);
        }
    }

    for (const auto& clip : project.clips)
    {
        const auto pattern = std::find_if(project.patterns.begin(), project.patterns.end(),
                                          [&](const auto& candidate) { return candidate.id == clip.patternId; });
        if (pattern == project.patterns.end())
            continue;

        const juce::Rectangle<int> bounds(headerWidth + clip.bar * barWidth + 3, rulerHeight + clip.lane * laneHeight + 5,
                                          barWidth - 6, laneHeight - 10);
        g.setColour(juce::Colour(clip.patternId == patternId ? 0xFF286B64 : 0xFF3B586A));
        g.fillRoundedRectangle(bounds.toFloat(), 5.0f);
        g.setColour(juce::Colours::white);
        g.drawFittedText(pattern->data.getName(), bounds.reduced(8, 3), juce::Justification::centredLeft, 1);
    }

    if (playhead >= 0.0)
    {
        g.setColour(juce::Colour(0xFF80EADF));
        const int x = headerWidth + static_cast<int>(playhead * barWidth / 4.0);
        g.fillRect(x, 0, 2, rulerHeight + engine::laneCount * laneHeight);
    }
}

void PlaylistComponent::mouseDown(const juce::MouseEvent& e)
{
    if (e.x < headerWidth || e.y < rulerHeight)
        return;

    const int bar = (e.x - headerWidth) / barWidth;
    const int lane = (e.y - rulerHeight) / laneHeight;
    if (bar >= engine::barCount || lane >= engine::laneCount)
        return;

    auto& clips = project.clips;
    const auto existing = std::find_if(clips.begin(), clips.end(),
                                       [&](const auto& clip) { return clip.lane == lane && clip.bar == bar; });
    if (e.mods.isRightButtonDown() && existing != clips.end())
        clips.erase(existing);
    else if (e.mods.isLeftButtonDown() && existing == clips.end())
        clips.push_back({ lane, bar, patternId });
    else if (e.mods.isLeftButtonDown() && existing->patternId != patternId)
        existing->patternId = patternId;
    else
        return;

    if (onEdit) onEdit();
    repaint();
}
}
