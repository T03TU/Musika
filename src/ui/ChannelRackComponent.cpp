#include "ChannelRackComponent.h"
#include "WorkspaceTheme.h"
#include "../engine/StreamSource.h"
#include <algorithm>

namespace musika::ui
{
struct ChannelRackComponent::PreviewButton : juce::Button
{
    PreviewButton(ChannelRackComponent& rack, int id) : Button("Open Piano Roll"), owner(rack), channelId(id)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        onClick = [this] { owner.openPiano(owner.channelIndex(channelId), clickedTick); };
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
    int channelId;
    std::optional<engine::Tick> clickedTick;
    bool timeline {};
};

struct ChannelRackComponent::RowControls
{
    RowControls(ChannelRackComponent& rack, int id) : owner(rack), channelId(id), preview(rack, id)
    {
        audible.setTooltip("Enable or mute this channel.");
        configureKnob(pan, &engine::MixSettings::pan, -1.0, 1.0, 0.0,
                      "Channel pan. Drag left or right to pan. Double-click to centre.");
        configureKnob(gain, &engine::MixSettings::gain, 0.0, 1.25, 0.8,
                      "Channel gain. Double-click to reset to 80%.");
        routing.setTooltip("Mixer destination");
        actions.setTooltip("Fill or rotate the channel's steps");
        owner.addAndMakeVisible(audible);
        owner.addAndMakeVisible(routing);
        owner.addAndMakeVisible(actions);
        owner.addAndMakeVisible(preview);

        audible.onClick = [this]
        {
            if (const auto ch = owner.channelIndex(channelId); ch >= 0)
            {
                owner.project.channels[static_cast<std::size_t>(ch)].mix.muted = !audible.getToggleState();
                notifyMix(ch, true);
            }
        };
        routing.onChange = [this]
        {
            const auto ch = owner.channelIndex(channelId);
            const auto bus = routing.getSelectedId() - 1;
            if (ch < 0 || !juce::isPositiveAndBelow(bus, static_cast<int>(owner.project.buses.size())))
                return;
            auto& destination = owner.project.channels[static_cast<std::size_t>(ch)].destination;
            if (destination != bus)
            {
                destination = bus;
                notifyMix(ch, true);
            }
        };
        actions.onClick = [this] { owner.showStepActions(channelId, actions); };
    }

    void notifyMix(int channel, bool commit)
    {
        if (owner.onMixEdit)
            owner.onMixEdit(channel, commit);
    }

    void configureKnob(juce::Slider& slider, float engine::MixSettings::* member,
                       double min, double max, double reset, const juce::String& tooltip)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(min, max, 0.01);
        slider.setDoubleClickReturnValue(true, reset);
        slider.setTooltip(tooltip);
        slider.onDragStart = [this] { dragging = true; };
        slider.onValueChange = [this, &slider, member]
        {
            const auto ch = owner.channelIndex(channelId);
            if (ch < 0)
                return;
            auto& value = owner.project.channels[static_cast<std::size_t>(ch)].mix.*member;
            const auto next = static_cast<float>(slider.getValue());
            if (value == next)
                return;
            value = next;
            changed = dragging;
            notifyMix(ch, !dragging);
        };
        slider.onDragEnd = [this]
        {
            dragging = false;
            const auto ch = owner.channelIndex(channelId);
            if (std::exchange(changed, false) && ch >= 0)
                notifyMix(ch, true);
        };
        owner.addAndMakeVisible(slider);
    }

    ChannelRackComponent& owner;
    int channelId;
    juce::ToggleButton audible;
    juce::Slider pan, gain;
    juce::ComboBox routing;
    juce::TextButton actions { "..." };
    PreviewButton preview;
    bool dragging {}, changed {};
};

ChannelRackComponent::ChannelRackComponent(engine::Pattern& pattern, engine::Project& state)
    : currentPattern(pattern), project(state)
{
}

ChannelRackComponent::~ChannelRackComponent() = default;

void ChannelRackComponent::cancelInteraction()
{
    ++interactionRevision;
    seeking = false;
    audioDragId = 0;
    sequenceDrag.reset();
    repaint();
}

void ChannelRackComponent::setFilter(Filter next)
{
    if (filter != next)
    {
        cancelInteraction();
        filter = next;
        refreshRows();
    }
}

void ChannelRackComponent::selectChannel(int index)
{
    if (selectedChannel != index)
    {
        cancelInteraction();
        selectedChannel = index;
        refreshRows();
    }
}

void ChannelRackComponent::setStepParameters(bool expanded, StepParameter parameter)
{
    if (stepParametersExpanded != expanded || stepParameter != parameter)
    {
        cancelInteraction();
        stepParametersExpanded = expanded;
        stepParameter = parameter;
        refreshRows();
    }
}

bool ChannelRackComponent::canEditStepPan() const noexcept
{
    return juce::isPositiveAndBelow(selectedChannel, static_cast<int>(project.channels.size()))
        && project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind != engine::ProcessorKind::vst3;
}

int ChannelRackComponent::channelIndex(int id) const
{
    const auto found = std::find_if(project.channels.begin(), project.channels.end(),
                                    [id](const auto& source) { return source.id == id; });
    return found == project.channels.end() ? -1 : static_cast<int>(found - project.channels.begin());
}

int ChannelRackComponent::instrumentCount() const noexcept
{
    return filter == Filter::audio ? 0 : static_cast<int>(std::min(project.channels.size(), currentPattern.getChannels().size()));
}

int ChannelRackComponent::parameterY() const
{
    if (!stepParametersExpanded || !juce::isPositiveAndBelow(selectedChannel, instrumentCount())
        || !currentPattern.getChannels()[static_cast<std::size_t>(selectedChannel)].rackSteps())
        return -1;
    return headerHeight + (selectedChannel + 1) * rowHeight;
}

int ChannelRackComponent::instrumentRowY(int index) const
{
    if (!juce::isPositiveAndBelow(index, instrumentCount()))
        return -1;
    return headerHeight + index * rowHeight + (index > selectedChannel && parameterY() >= 0 ? parameterHeight : 0);
}

int ChannelRackComponent::audioStartY() const
{
    return headerHeight + instrumentCount() * rowHeight + (parameterY() >= 0 ? parameterHeight : 0);
}

int ChannelRackComponent::audioRowY(int id) const
{
    if (filter == Filter::instruments)
        return -1;
    const auto found = std::find_if(project.assets.begin(), project.assets.end(), [id](const auto& asset) { return asset.id == id; });
    return found == project.assets.end() ? -1 : audioStartY() + static_cast<int>(found - project.assets.begin()) * rowHeight;
}

int ChannelRackComponent::contentHeight() const
{
    return audioStartY() + (filter == Filter::instruments ? 0 : static_cast<int>(project.assets.size()) * rowHeight) + 10;
}

int ChannelRackComponent::contentWidth() const
{
    return filter == Filter::audio ? labelWidth : labelWidth + currentPattern.stepCount() * 30 + 16;
}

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
    const auto count = static_cast<std::size_t>(instrumentCount());
    if (controls.size() > count)
        controls.resize(count);
    while (controls.size() < count)
        controls.push_back(std::make_unique<RowControls>(*this, project.channels[controls.size()].id));
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& source = project.channels[i];
        if (controls[i]->channelId != source.id)
            controls[i] = std::make_unique<RowControls>(*this, source.id);
        auto& row = *controls[i];
        const auto& name = rows[i].name;
        const auto& mix = source.mix;
        const int y = instrumentRowY(static_cast<int>(i));
        row.audible.setTitle("Enable " + name);
        row.audible.setToggleState(!mix.muted, juce::dontSendNotification);
        row.audible.setBounds(13, y + 14, 25, 24);
        row.pan.setTitle(name + " pan");
        row.pan.setValue(mix.pan, juce::dontSendNotification);
        row.pan.setBounds(37, y + 7, 36, 38);
        row.gain.setTitle(name + " gain");
        row.gain.setValue(mix.gain, juce::dontSendNotification);
        row.gain.setBounds(73, y + 7, 36, 38);
        if (row.routing.getNumItems() != static_cast<int>(project.buses.size()))
        {
            row.routing.clear(juce::dontSendNotification);
            row.routing.addItem("Master", 1);
            for (int bus = 1; bus < static_cast<int>(project.buses.size()); ++bus)
                row.routing.addItem("Insert " + juce::String(bus), bus + 1);
        }
        row.routing.setTitle(name + " mixer destination");
        row.routing.setSelectedId(source.destination + 1, juce::dontSendNotification);
        row.routing.setBounds(111, y + 12, 78, 27);
        row.actions.setTitle("Step actions for " + name);
        row.actions.setBounds(labelWidth - 66, y + 12, 28, 27);
        const auto previewName = "Open Piano Roll for " + name;
        row.preview.setTitle(previewName);
        row.preview.setTooltip(previewName);
        row.preview.timeline = !rows[i].rackSteps();
        row.actions.setVisible(!row.preview.timeline);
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
    if (filter != Filter::audio)
    {
        g.drawText("Channel", nameX, 0, labelWidth - nameX, 30, juce::Justification::centredLeft);
        for (int beat = 0; beat < currentPattern.getBars() * 4; ++beat)
            g.drawText(juce::String(beat + 1), labelWidth + static_cast<int>(beat * 4 * stepWidth), 0,
                       static_cast<int>(stepWidth * 4), 30, juce::Justification::centred);
    }
    else
        g.drawText("Audio sources", 12, 0, labelWidth - 24, 30, juce::Justification::centredLeft);
    if (instrumentCount() == 0 && (filter == Filter::instruments || project.assets.empty()))
        g.drawText(filter == Filter::audio ? "Add audio to start arranging."
                                           : "Add an instrument or a sample to start sequencing.",
                   getLocalBounds().withTrimmedTop(headerHeight).withHeight(30), juce::Justification::centredTop);

    if (filter != Filter::audio && playhead >= 0.0)
    {
        const auto x = labelWidth + static_cast<float>(playhead * 4.0) * stepWidth;
        g.setColour(palette.signal);
        g.fillRect(x, 24.0f, 2.0f, 10.0f);
        juce::Path marker;
        marker.addTriangle(x - 4.0f, 23.0f, x + 6.0f, 23.0f, x + 1.0f, 29.0f);
        g.fillPath(marker);
    }

    const int draggedChannel = sequenceDrag ? channelIndex(sequenceDrag->channelId) : -1;
    for (int ch = 0; ch < instrumentCount(); ++ch)
    {
        const int y = instrumentRowY(ch);
        if (y + rowHeight <= visible.getY() || y >= visible.getBottom())
            continue;
        const auto& channel = ch == draggedChannel ? sequenceDrag->draft : channels[static_cast<std::size_t>(ch)];
        const auto grid = channel.rackSteps();

        g.setColour(ch == selectedChannel ? palette.audio.withAlpha(0.28f) : palette.panel);
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 11), static_cast<float>(rowHeight - 6), 4.0f);

        g.setColour(palette.text);
        g.setFont(13.0f);
        const int nameWidth = labelWidth - nameX - (grid ? 70 : 9);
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
    drawStepParameters(g);
    drawAudioRows(g);
}

void ChannelRackComponent::drawStepParameters(juce::Graphics& g) const
{
    const int y = parameterY();
    if (y < 0)
        return;
    const auto& palette = workspace::colours(*this);
    const auto& row = sequenceDrag && channelIndex(sequenceDrag->channelId) == selectedChannel
        ? sequenceDrag->draft : currentPattern.getChannels()[static_cast<std::size_t>(selectedChannel)];
    const bool pan = stepParameter == StepParameter::pan && canEditStepPan();
    const int top = y + 7, bottom = y + parameterHeight - 9;
    const int baseline = pan ? (top + bottom) / 2 : bottom;
    const auto stepWidth = static_cast<float>(timelineWidth()) / currentPattern.stepCount();
    g.setColour(palette.panel);
    g.fillRect(8, y, getWidth() - 24, parameterHeight - 5);
    g.setColour(palette.line);
    g.drawHorizontalLine(baseline, static_cast<float>(labelWidth), static_cast<float>(labelWidth + timelineWidth()));
    g.setColour(palette.text);
    g.drawText(pan ? "Note pan" : "Velocity", nameX, top, labelWidth - nameX - 6, 20, juce::Justification::centredLeft);
    g.setColour(palette.muted);
    g.drawText(pan ? "Left / Centre / Right" : "0 to 127", nameX, top + 20, labelWidth - nameX - 6, 18,
               juce::Justification::centredLeft);
    const auto bar = [&](int step, float value, juce::Colour colour)
    {
        const float x = labelWidth + step * stepWidth + 3.0f;
        const float level = pan ? baseline + value * (bottom - baseline) : bottom - value * (bottom - top);
        g.setColour(colour);
        g.fillRect(x, std::min(level, static_cast<float>(baseline)), stepWidth - 6.0f,
                   std::max(2.0f, std::abs(level - baseline)));
    };
    for (int step = 0; step < currentPattern.stepCount(); ++step)
        if (row.steps[static_cast<std::size_t>(step)])
            bar(step, pan ? 0.0f : 1.0f, palette.muted);
    for (const auto& note : row.notes)
        bar(note.start / engine::ticksPerStep, pan ? note.pan : note.velocity, palette.accent);
}

void ChannelRackComponent::drawAudioRows(juce::Graphics& g) const
{
    if (filter == Filter::instruments)
        return;
    const auto& palette = workspace::colours(*this);
    const auto visible = g.getClipBounds();
    int y = audioStartY();
    for (const auto& asset : project.assets)
    {
        if (y + rowHeight > visible.getY() && y < visible.getBottom())
        {
            const bool missing = !asset.stream || asset.stream->failed();
            g.setColour(palette.panel);
            g.fillRoundedRectangle(8.0f, static_cast<float>(y), labelWidth - 16.0f, rowHeight - 6.0f, 4.0f);
            g.setColour(palette.audio);
            g.fillRoundedRectangle(8.0f, static_cast<float>(y), 3.0f, rowHeight - 6.0f, 1.5f);
            g.setColour(palette.text);
            g.setFont(13.0f);
            g.drawFittedText(asset.file.getFileName(), { 20, y + 3, labelWidth - 63, 21 },
                             juce::Justification::centredLeft, 1);
            g.setColour(missing ? palette.accent : palette.muted);
            g.drawText(juce::String(static_cast<double>(asset.frames) / asset.sampleRate, 1) + " s   |   "
                           + (missing ? "Missing audio" : "Drag to Playlist"),
                       20, y + 25, labelWidth - 63, 19, juce::Justification::centredLeft);
            g.setColour(palette.text);
            g.drawText("...", labelWidth - 36, y + 3, 26, rowHeight - 12, juce::Justification::centred);
        }
        y += rowHeight;
    }
}

void ChannelRackComponent::showStepActions(int channelId, juce::Component& anchor)
{
    juce::PopupMenu menu;
    if (const auto chIdx = channelIndex(channelId);
        juce::isPositiveAndBelow(chIdx, static_cast<int>(project.channels.size()))
        && project.channels[static_cast<std::size_t>(chIdx)].instrument.kind == engine::ProcessorKind::none)
    {
        menu.addItem(10, "Open Sampler...");
        menu.addSeparator();
    }
    menu.addItem(2, "Fill every 2 steps");
    menu.addItem(4, "Fill every 4 steps");
    menu.addItem(8, "Fill every 8 steps");
    menu.addSeparator();
    menu.addItem(1, "Rotate left");
    menu.addItem(3, "Rotate right");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), revision = interactionRevision, channelId](int choice)
        {
            if (!safe || choice == 0 || safe->interactionRevision != revision)
                return;
            const auto ch = safe->channelIndex(channelId);
            if (!juce::isPositiveAndBelow(ch, safe->instrumentCount()))
                return;
            if (choice == 10)
            {
                if (safe->onOpenSampler)
                    safe->onOpenSampler(ch);
                return;
            }
            if (safe->canEditSequence && !safe->canEditSequence())
                return;
            auto& row = safe->currentPattern.getChannels()[static_cast<std::size_t>(ch)];
            const auto count = safe->currentPattern.stepCount();
            const bool changed = choice == 1 || choice == 3
                ? row.rotateRackSteps(count, choice == 1 ? -1 : 1)
                : row.fillRackSteps(count, choice);
            if (changed && safe->onEdit)
                safe->onEdit(ch);
            safe->repaint();
        });
}

void ChannelRackComponent::showAudioActions(int assetId)
{
    const auto* asset = project.findAsset(assetId);
    juce::PopupMenu menu;
    menu.addItem(3, "Open in Channel Sampler...", asset != nullptr && asset->file.existsAsFile());
    menu.addSeparator();
    menu.addItem(1, "Relink audio...");
    menu.addItem(2, "Remove unused source", !project.usesAudioSource(assetId));
    menu.showMenuAsync(juce::PopupMenu::Options(),
        [safe = SafePointer(this), revision = interactionRevision, assetId](int choice)
        {
            if (!safe || safe->interactionRevision != revision || safe->project.findAsset(assetId) == nullptr)
                return;
            if (choice == 3 && safe->onOpenAudioSampler)
                safe->onOpenAudioSampler(assetId);
            else if (choice == 1 && safe->onRelinkAudio)
                safe->onRelinkAudio(assetId);
            else if (choice == 2 && safe->onRemoveAudio)
                safe->onRemoveAudio(assetId);
        });
}

void ChannelRackComponent::mouseDown(const juce::MouseEvent& e)
{
    const bool left = e.mods.isLeftButtonDown();
    const bool right = e.mods.isPopupMenu();
    if (!left && !right)
        return;
    if (e.y < headerHeight)
    {
        seeking = left && filter != Filter::audio && e.x >= labelWidth;
        if (seeking)
            seekFromHeader(e.x);
        return;
    }
    const auto audioY = audioStartY();
    if (e.y >= audioY)
    {
        const int index = (e.y - audioY) / rowHeight;
        if (filter != Filter::instruments && e.x >= 8 && e.x < labelWidth - 8
            && juce::isPositiveAndBelow(index, static_cast<int>(project.assets.size())))
        {
            const auto id = project.assets[static_cast<std::size_t>(index)].id;
            if (right || e.x >= labelWidth - 36)
                showAudioActions(id);
            else if (left && e.getNumberOfClicks() >= 2 && onOpenAudioSampler)
                onOpenAudioSampler(id);
            else
                audioDragId = id;
        }
        return;
    }

    const int graphY = parameterY();
    const bool graph = graphY >= 0 && e.y >= graphY && e.y < graphY + parameterHeight;
    const int ch = graph ? selectedChannel
        : (e.y - headerHeight - (graphY >= 0 && e.y >= graphY + parameterHeight ? parameterHeight : 0)) / rowHeight;
    if (!juce::isPositiveAndBelow(ch, instrumentCount()))
        return;
    if (!graph && e.x < labelWidth)
    {
        if (left)
        {
            selectChannel(ch);
            if (onChannelSelected)
                onChannelSelected(ch);
            if (e.getNumberOfClicks() >= 2
                && project.channels[static_cast<std::size_t>(ch)].instrument.kind == engine::ProcessorKind::none
                && onOpenSampler)
            {
                onOpenSampler(ch);
            }
        }
        else if (controls[static_cast<std::size_t>(ch)]->actions.isVisible())
            showStepActions(project.channels[static_cast<std::size_t>(ch)].id, controls[static_cast<std::size_t>(ch)]->actions);
        else if (project.channels[static_cast<std::size_t>(ch)].instrument.kind == engine::ProcessorKind::none && onOpenSampler)
        {
            juce::PopupMenu menu;
            menu.addItem(1, "Open Sampler...");
            menu.showMenuAsync(juce::PopupMenu::Options(),
                [safe = SafePointer(this), revision = interactionRevision, ch](int choice)
                {
                    if (safe && safe->interactionRevision == revision && choice == 1 && safe->onOpenSampler)
                        safe->onOpenSampler(ch);
                });
        }
        return;
    }

    if (e.x < labelWidth || e.x >= labelWidth + timelineWidth())
        return;

    const int rowY = e.y - instrumentRowY(ch);
    const auto tick = tickAt(e.x);
    const int step = tick / engine::ticksPerStep;
    const auto& row = currentPattern.getChannels()[static_cast<std::size_t>(ch)];
    const auto grid = row.rackSteps();
    if (!grid)
    {
        if (left && rowY >= previewTop && rowY < previewTop + previewHeight)
            openPiano(ch, tick);
        return;
    }

    if (canEditSequence && !canEditSequence())
        return;
    const auto id = project.channels[static_cast<std::size_t>(ch)].id;
    if (graph)
    {
        if (!left || !(*grid)[static_cast<std::size_t>(step)] || row.steps[static_cast<std::size_t>(step)])
            return;
        const bool pan = stepParameter == StepParameter::pan && canEditStepPan();
        sequenceDrag.emplace(SequenceDrag { pan ? SequenceDrag::Kind::pan : SequenceDrag::Kind::velocity,
                                            id, step, false, row, row });
        editDraggedParameter(e.y);
    }
    else if (rowY >= stepButtonTop && rowY < stepButtonTop + stepButtonHeight)
    {
        sequenceDrag.emplace(SequenceDrag { SequenceDrag::Kind::steps, id, step,
                                            left && !right && !(*grid)[static_cast<std::size_t>(step)], row, row });
        paintStepsThrough(step);
    }
}

void ChannelRackComponent::paintStepsThrough(int step)
{
    auto& drag = *sequenceDrag;
    const auto [first, last] = std::minmax(step, drag.lastStep);
    for (int i = first; i <= last; ++i)
        drag.draft.setRackStep(i, drag.activate);
    drag.lastStep = step;
    repaint();
}

void ChannelRackComponent::editDraggedParameter(int y)
{
    const auto laneY = parameterY();
    if (laneY < 0)
        return;
    const int top = laneY + 7, bottom = laneY + parameterHeight - 9;
    const auto noteStart = sequenceDrag->lastStep * engine::ticksPerStep;
    auto& notes = sequenceDrag->draft.notes;
    const auto found = std::find_if(notes.begin(), notes.end(), [noteStart](const auto& note) { return note.start == noteStart; });
    if (found == notes.end())
        return;
    if (sequenceDrag->kind == SequenceDrag::Kind::pan)
    {
        const int baseline = (top + bottom) / 2;
        const float value = std::clamp(static_cast<float>(y - baseline) / (bottom - baseline), -1.0f, 1.0f);
        found->pan = std::round(value * 100.0f) / 100.0f;
    }
    else
    {
        const float value = std::clamp(static_cast<float>(bottom - y) / (bottom - top), 0.0f, 1.0f);
        found->velocity = std::round(value * 127.0f) / 127.0f;
    }
    repaint();
}

void ChannelRackComponent::mouseMove(const juce::MouseEvent& e)
{
    setMouseCursor(filter != Filter::audio && e.y < headerHeight && e.x >= labelWidth
                       ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void ChannelRackComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (seeking)
        seekFromHeader(e.x);
    else if (sequenceDrag)
    {
        if (sequenceDrag->kind == SequenceDrag::Kind::steps)
            paintStepsThrough(tickAt(e.x) / engine::ticksPerStep);
        else
            editDraggedParameter(e.y);
    }
    else if (audioDragId != 0 && e.mouseWasDraggedSinceMouseDown())
    {
        const auto id = std::exchange(audioDragId, 0);
        const auto y = audioRowY(id);
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this); container && y >= 0)
        {
            const auto rowImage = createComponentSnapshot({ 8, y, labelWidth - 16, rowHeight - 6 });
            container->startDragging("musika-audio-source:" + juce::String(id), this, juce::ScaledImage(rowImage));
        }
    }
}

void ChannelRackComponent::mouseUp(const juce::MouseEvent&)
{
    seeking = false;
    audioDragId = 0;
    if (!sequenceDrag)
        return;

    auto drag = std::exchange(sequenceDrag, std::nullopt);
    const int ch = channelIndex(drag->channelId);
    if (juce::isPositiveAndBelow(ch, instrumentCount()) && (!canEditSequence || canEditSequence()))
    {
        auto& row = currentPattern.getChannels()[static_cast<std::size_t>(ch)];
        if (row == drag->original && row != drag->draft)
        {
            row = std::move(drag->draft);
            if (onEdit)
                onEdit(ch);
        }
    }
    repaint();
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
    const auto desc = details.description.toString();
    return desc.startsWith("musika-file:") || desc.startsWith("musika-instrument:");
}

void ChannelRackComponent::itemDropped(const SourceDetails& details)
{
    const auto desc = details.description.toString();
    if (desc.startsWith("musika-instrument:"))
    {
        if (onAddInstrument)
            onAddInstrument(desc.fromFirstOccurrenceOf("musika-instrument:", false, false));
        return;
    }
    if (desc.startsWith("musika-file:"))
        filesDropped({ desc.fromFirstOccurrenceOf("musika-file:", false, false) },
                     details.localPosition.x, details.localPosition.y);
}

bool ChannelRackComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1;
}

void ChannelRackComponent::filesDropped(const juce::StringArray& files, int, int)
{
    const auto& import = filter == Filter::audio ? onImportAudio : onImport;
    if (import && files.size() == 1)
        import(juce::File(files[0]));
}

} // namespace musika::ui
