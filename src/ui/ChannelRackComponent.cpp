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
        if (timeline)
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
        const auto& palette = workspace::colours(*this);
        if (!timeline)
        {
            // The compact button opens the editor from a step row.
            const auto keys = juce::Rectangle<float>(16.0f, 12.0f).withCentre(getLocalBounds().toFloat().getCentre());
            g.setColour(over || down ? palette.accent : palette.muted);
            g.drawRoundedRectangle(keys, 2.0f, 1.25f);
            g.drawVerticalLine(static_cast<int>(keys.getX() + 5.0f), keys.getY(), keys.getBottom());
            g.drawVerticalLine(static_cast<int>(keys.getX() + 10.0f), keys.getY(), keys.getBottom());
            g.fillRect(keys.getX() + 4.0f, keys.getY(), 3.0f, 6.0f);
            g.fillRect(keys.getX() + 9.0f, keys.getY(), 3.0f, 6.0f);
        }
        if (over || down || hasKeyboardFocus(false))
        {
            g.setColour(palette.accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
        }
    }

    ChannelRackComponent& owner;
    int channel;
    std::optional<engine::Tick> clickedTick;
    bool timeline {};
};

struct ChannelRackComponent::RowControls
{
    RowControls(ChannelRackComponent& owner, int channel) : preview(owner, channel)
    {
        audible.setTooltip("Enable or mute this channel.");
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        pan.setRange(-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue(true, 0.0);
        pan.setTooltip("Channel pan. Drag left or right to pan. Double-click to centre.");
        owner.addAndMakeVisible(audible);
        owner.addAndMakeVisible(pan);
        owner.addAndMakeVisible(preview);

        audible.onClick = [&owner, channel, this]
        {
            owner.project.channels[static_cast<std::size_t>(channel)].mix.muted = !audible.getToggleState();
            if (owner.onMixEdit)
                owner.onMixEdit(channel, true);
        };
        pan.onDragStart = [this] { dragging = true; };
        pan.onValueChange = [&owner, channel, this]
        {
            auto& value = owner.project.channels[static_cast<std::size_t>(channel)].mix.pan;
            const auto next = static_cast<float>(pan.getValue());
            if (value != next)
            {
                value = next;
                changed = dragging;
                if (owner.onMixEdit)
                    owner.onMixEdit(channel, !dragging);
            }
        };
        pan.onDragEnd = [&owner, channel, this]
        {
            dragging = false;
            if (std::exchange(changed, false) && owner.onMixEdit)
                owner.onMixEdit(channel, true);
        };
    }

    juce::ToggleButton audible;
    juce::Slider pan;
    PreviewButton preview;
    bool dragging {}, changed {};
};

ChannelRackComponent::ChannelRackComponent(engine::Pattern& pattern, engine::Project& state)
    : currentPattern(pattern), project(state)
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
    const auto& row = currentPattern.getChannels()[static_cast<std::size_t>(channel)];
    const auto& notes = row.notes;
    const auto earliest = std::min_element(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    const auto& grid = row.steps;
    const auto legacy = std::find(grid.begin(), grid.end(), true);
    const auto legacyStart = static_cast<engine::Tick>(legacy - grid.begin()) * engine::ticksPerStep;
    const auto first = std::min(earliest == notes.end() ? currentPattern.length() : earliest->start, legacyStart);
    selectChannel(channel);
    onOpenPiano(channel, tick.value_or(first < currentPattern.length() ? first : 0));
}

void ChannelRackComponent::resized() { refreshRows(); }

void ChannelRackComponent::refreshRows()
{
    const auto& rows = currentPattern.getChannels();
    const auto count = std::min(rows.size(), project.channels.size());
    if (controls.size() > count)
        controls.resize(count);
    while (controls.size() < count)
        controls.push_back(std::make_unique<RowControls>(*this, static_cast<int>(controls.size())));
    for (std::size_t i = 0; i < count; ++i)
    {
        auto& row = *controls[i];
        const auto& name = rows[i].name;
        const auto& mix = project.channels[i].mix;
        const int y = 36 + static_cast<int>(i) * rowHeight;
        row.audible.setTitle("Enable " + name);
        row.audible.setToggleState(!mix.muted, juce::dontSendNotification);
        row.audible.setBounds(13, y + 14, 25, 24);
        row.pan.setTitle(name + " pan");
        row.pan.setValue(mix.pan, juce::dontSendNotification);
        row.pan.setBounds(37, y + 7, 36, 38);
        const auto previewName = "Open Piano Roll for " + name;
        row.preview.setTitle(previewName);
        row.preview.setTooltip(previewName);
        row.preview.timeline = !rows[i].rackSteps();
        if (row.preview.timeline)
            row.preview.setBounds(labelWidth, y + previewTop, timelineWidth(), previewHeight);
        else
            row.preview.setBounds(labelWidth - openButtonWidth - 3, y + 8, openButtonWidth, 36);
        row.preview.repaint();
    }
    repaint();
}

bool ChannelRackComponent::isEditingMix() const noexcept
{
    return std::any_of(controls.begin(), controls.end(), [](const auto& row) { return row->dragging; });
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
    g.drawText("Channel", nameX, 0, labelWidth - nameX, 30, juce::Justification::centredLeft);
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
        const auto grid = channel.rackSteps();

        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.28f) : palette.panel);
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 11), static_cast<float>(rowHeight - 6), 4.0f);

        g.setColour(palette.text);
        g.setFont(13.0f);
        const int nameWidth = labelWidth - nameX - (grid ? openButtonWidth + 6 : 9);
        g.drawFittedText(channel.name, { nameX, y, nameWidth, rowHeight - 6 }, juce::Justification::centredLeft, 1);

        if (grid)
        {
            for (int step = 0; step < currentPattern.stepCount(); ++step)
            {
                const float x = labelWidth + step * stepWidth + 2.0f;
                const bool active = (*grid)[static_cast<std::size_t>(step)];
                const bool isBeatGroup = (step / 4) % 2 == 0;
                g.setColour(active ? palette.accent : isBeatGroup ? palette.raised : palette.panel);
                g.fillRoundedRectangle(x, static_cast<float>(y + stepButtonTop), stepWidth - 4.0f,
                                       static_cast<float>(stepButtonHeight), 3.0f);
            }
            continue;
        }

        const auto preview = juce::Rectangle<int>(labelWidth, y + previewTop, stepAreaWidth, previewHeight).toFloat();
        g.setColour(palette.raised);
        g.fillRoundedRectangle(preview, 4.0f);
        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.55f) : palette.line);
        g.drawRoundedRectangle(preview.reduced(0.5f), 4.0f, 1.0f);
        for (int bar = 1; bar < currentPattern.getBars(); ++bar)
        {
            const float x = labelWidth + bar * engine::ticksPerBar * tickWidth;
            g.drawVerticalLine(static_cast<int>(x), preview.getY() + 2.0f, preview.getBottom() - 2.0f);
        }
        const auto [lowest, highest] = std::minmax_element(channel.notes.begin(), channel.notes.end(),
            [](const auto& a, const auto& b) { return a.noteNumber < b.noteNumber; });
        int lowPitch = lowest->noteNumber;
        int highPitch = highest->noteNumber;
        const bool hasLegacySteps = std::any_of(channel.steps.begin(), channel.steps.end(), [](bool active) { return active; });
        if (hasLegacySteps)
        {
            lowPitch = std::min(lowPitch, engine::legacyStepPitch);
            highPitch = std::max(highPitch, engine::legacyStepPitch);
        }
        const int pitchRange = highPitch - lowPitch;
        const auto trace = [&](int pitch, engine::Tick start, engine::Tick duration)
        {
            const float x = labelWidth + start * tickWidth;
            const float end = std::min(preview.getRight(), x + std::max(2.0f, duration * tickWidth));
            const float pitchOffset = pitchRange == 0 ? (previewHeight - 11.0f) * 0.5f
                : (previewHeight - 11.0f) * (highPitch - pitch) / pitchRange;
            if (end > visible.getX() && x < visible.getRight())
                g.fillRoundedRectangle(x, preview.getY() + 4.0f + pitchOffset, end - x, 3.0f, 1.0f);
        };
        g.setColour(palette.audio);
        for (const auto& note : channel.notes)
            trace(note.noteNumber, note.start, note.duration);
        if (hasLegacySteps)
            for (int step = 0; step < currentPattern.stepCount(); ++step)
                if (channel.steps[static_cast<std::size_t>(step)])
                    trace(engine::legacyStepPitch, step * engine::ticksPerStep, engine::ticksPerStep);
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

    if (e.x >= labelWidth + timelineWidth())
        return;

    const int rowY = (e.y - 36) % rowHeight;
    const auto tick = tickAt(e.x);
    if (!channels[static_cast<std::size_t>(ch)].rackSteps())
    {
        if (rowY >= previewTop && rowY < previewTop + previewHeight)
            openPiano(ch, tick);
        return;
    }

    if (rowY >= stepButtonTop && rowY < stepButtonTop + stepButtonHeight
        && currentPattern.toggleRackStep(ch, tick / engine::ticksPerStep))
    {
        if (onEdit) onEdit(ch);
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
