#include "ChannelRackComponent.h"
#include "WorkspaceTheme.h"
#include <algorithm>

namespace musika::ui
{
struct ChannelRackComponent::PreviewButton : juce::Button
{
    PreviewButton(ChannelRackComponent& rack, int row) : Button("Open Piano Roll"), owner(rack), channel(row)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        onClick = [this] { owner.openPiano(channel, clickedTick); };
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!e.mods.isLeftButtonDown())
            return;
        clickedTick = owner.tickAt(getX() + e.x);
        Button::mouseDown(e);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        Button::mouseUp(e);
        clickedTick.reset();
    }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        if (over || down || hasKeyboardFocus(false))
        {
            g.setColour(workspace::colours(*this).accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
        }
    }

    ChannelRackComponent& owner;
    int channel;
    std::optional<engine::Tick> clickedTick;
};

ChannelRackComponent::ChannelRackComponent(musika::engine::Pattern& pattern)
    : currentPattern(pattern)
{
}

ChannelRackComponent::~ChannelRackComponent() = default;

int ChannelRackComponent::timelineWidth() const { return std::max(1, getWidth() - labelWidth - 16); }

engine::Tick ChannelRackComponent::tickAt(int x) const
{
    return std::clamp(static_cast<int>(static_cast<double>(x - labelWidth) * currentPattern.length() / timelineWidth()),
                      0, currentPattern.length() - 1);
}

void ChannelRackComponent::openPiano(int channel, std::optional<engine::Tick> tick)
{
    if (!onOpenPiano || !juce::isPositiveAndBelow(channel, static_cast<int>(currentPattern.getChannels().size())))
        return;
    const auto& notes = currentPattern.getChannels()[static_cast<std::size_t>(channel)].notes;
    const auto earliest = std::min_element(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    selectChannel(channel);
    onOpenPiano(channel, tick.value_or(earliest == notes.end() ? 0 : earliest->start));
}

void ChannelRackComponent::resized() { refreshRows(); }

void ChannelRackComponent::refreshRows()
{
    const auto& rows = currentPattern.getChannels();
    if (previews.size() > rows.size())
        previews.resize(rows.size());
    while (previews.size() < rows.size())
    {
        auto preview = std::make_unique<PreviewButton>(*this, static_cast<int>(previews.size()));
        addAndMakeVisible(*preview);
        previews.push_back(std::move(preview));
    }
    for (std::size_t i = 0; i < previews.size(); ++i)
    {
        auto& preview = *previews[i];
        const auto name = "Open Piano Roll for " + rows[i].name;
        if (preview.getTitle() != name)
        {
            preview.setTitle(name);
            preview.setTooltip(name);
        }
        preview.setBounds(labelWidth, 36 + static_cast<int>(i) * rowHeight + previewTop, timelineWidth(), previewHeight);
    }
}

void ChannelRackComponent::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.canvas);

    const auto& channels = currentPattern.getChannels();
    const auto visible = g.getClipBounds();
    const int stepAreaWidth = timelineWidth();
    const float stepWidth = static_cast<float>(stepAreaWidth) / static_cast<float>(currentPattern.stepCount());
    const float tickWidth = stepWidth / engine::ticksPerStep;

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
        if (y + rowHeight <= visible.getY() || y >= visible.getBottom())
            continue;
        const auto& channel = channels[static_cast<size_t>(ch)];

        // Channel label
        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.28f) : palette.panel);
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 8), static_cast<float>(rowHeight - 6), 4.0f);

        g.setColour(palette.text);
        g.setFont(13.0f);
        g.drawText(channel.name, 16, y, labelWidth - 20, rowHeight - 6, juce::Justification::centredLeft);

        const juce::Rectangle<float> preview(static_cast<float>(labelWidth), static_cast<float>(y + previewTop),
                                               static_cast<float>(stepAreaWidth), static_cast<float>(previewHeight));
        g.setColour(palette.raised);
        g.fillRoundedRectangle(preview, 4.0f);
        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.55f) : palette.line);
        g.drawRoundedRectangle(preview.reduced(0.5f), 4.0f, 1.0f);
        for (int bar = 1; bar < currentPattern.getBars(); ++bar)
        {
            const float x = labelWidth + bar * engine::ticksPerBar * tickWidth;
            g.drawVerticalLine(static_cast<int>(x), preview.getY() + 2.0f, preview.getBottom() - 2.0f);
        }
        if (!channel.notes.empty())
        {
            const auto [lowest, highest] = std::minmax_element(channel.notes.begin(), channel.notes.end(),
                [](const auto& a, const auto& b) { return a.noteNumber < b.noteNumber; });
            const int pitchRange = highest->noteNumber - lowest->noteNumber;
            g.setColour(palette.audio);
            for (const auto& note : channel.notes)
            {
                const float x = labelWidth + note.start * tickWidth;
                const float end = std::min(static_cast<float>(labelWidth + stepAreaWidth),
                                           x + std::max(2.0f, note.duration * tickWidth));
                const float pitchOffset = pitchRange == 0 ? 10.0f
                    : 19.0f * (highest->noteNumber - note.noteNumber) / pitchRange;
                if (end > visible.getX() && x < visible.getRight())
                    g.fillRoundedRectangle(x, preview.getY() + 2.0f + pitchOffset, end - x, 3.0f, 1.0f);
            }
        }

        for (int s = 0; s < currentPattern.stepCount(); ++s)
        {
            const float x = static_cast<float>(labelWidth) + static_cast<float>(s) * stepWidth + 2.0f;
            const bool active = channel.steps[static_cast<size_t>(s)];
            const bool isBeatGroup = (s / 4) % 2 == 0;

            if (active)
                g.setColour(palette.accent);
            else
                g.setColour(isBeatGroup ? palette.raised : palette.panel);

            g.fillRoundedRectangle(x, static_cast<float>(y + stepButtonTop), stepWidth - 4.0f,
                                   static_cast<float>(stepButtonBottom - stepButtonTop), 3.0f);
        }
    }
}

void ChannelRackComponent::mouseDown(const juce::MouseEvent& e)
{
    if (!e.mods.isLeftButtonDown())
        return;
    if (e.y < 36)
    {
        seeking = e.x >= labelWidth;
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

    const int rowY = (e.y - 36) % rowHeight;
    if (rowY >= previewTop && rowY < previewTop + previewHeight && e.x < labelWidth + timelineWidth())
    {
        openPiano(ch, tickAt(e.x));
        return;
    }
    if (rowY < stepButtonTop || rowY >= stepButtonBottom)
        return;

    const int stepAreaWidth = timelineWidth();
    const float stepWidth = static_cast<float>(stepAreaWidth) / static_cast<float>(currentPattern.stepCount());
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
        const double beat = (x - labelWidth) * engine::toBeats(currentPattern.length()) / timelineWidth();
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
