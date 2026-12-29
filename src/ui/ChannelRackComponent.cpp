// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ChannelRackComponent.h"
#include "ChannelCustomizeDialog.h"
#include "ChannelIcons.h"
#include "WorkspaceTheme.h"
#include "../engine/StreamSource.h"
#include <algorithm>
#include <cmath>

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
    struct AudibleButton final : juce::ToggleButton
    {
        std::function<void()> onRightClickSolo;
        std::function<void(juce::Component&)> onShiftRightClickAuto;

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
            {
                if (e.mods.isShiftDown())
                {
                    if (onShiftRightClickAuto)
                        onShiftRightClickAuto(*this);
                }
                else if (onRightClickSolo)
                {
                    onRightClickSolo();
                }
                return;
            }
            juce::ToggleButton::mouseDown(e);
        }

        void mouseUp(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu())
                return;
            juce::ToggleButton::mouseUp(e);
        }
    };

    struct ControlRightClick final : juce::MouseListener
    {
        std::function<void(juce::Component&)> onRightClick;
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && onRightClick && e.eventComponent != nullptr)
                onRightClick(*e.eventComponent);
        }
    };

    RowControls(ChannelRackComponent& rack, int id) : owner(rack), channelId(id), preview(rack, id)
    {
        audible.setTooltip("Enable or mute this channel. Right-click to solo/unsolo; Shift+Right-click to automate mute.");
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

        audible.onRightClickSolo = [this] { owner.toggleChannelSolo(channelId); };
        audible.onShiftRightClickAuto = [this](juce::Component& anchor)
        {
            const int ch = owner.channelIndex(channelId);
            if (ch < 0 || owner.project.channels[static_cast<std::size_t>(ch)].isAutomation())
                return;
            const auto chName = owner.project.channels[static_cast<std::size_t>(ch)].name;
            engine::AutomationTarget target { engine::AutomationDomain::channel, channelId, -1,
                                              engine::AutomationParam::chMute, -1, chName + ": Mute" };
            showTargetAutomationMenu(owner, anchor, target, owner.onCreateAutomationClip,
                                     owner.onLinkToAutomationClip, owner.listAutomationClips);
        };

        auto attachAuto = [this](juce::Component& comp, int paramIdx, const juce::String& label)
        {
            auto listener = std::make_unique<ControlRightClick>();
            listener->onRightClick = [this, paramIdx, label](juce::Component& anchor)
            {
                const int ch = owner.channelIndex(channelId);
                if (ch < 0 || owner.project.channels[static_cast<std::size_t>(ch)].isAutomation())
                    return;
                const auto chName = owner.project.channels[static_cast<std::size_t>(ch)].name;
                engine::AutomationTarget target { engine::AutomationDomain::channel, channelId, -1, paramIdx, -1,
                                                  chName + ": " + label };
                showTargetAutomationMenu(owner, anchor, target, owner.onCreateAutomationClip,
                                         owner.onLinkToAutomationClip, owner.listAutomationClips);
            };
            comp.addMouseListener(listener.get(), false);
            autoListeners.emplace_back(&comp, std::move(listener));
        };
        attachAuto(pan, engine::AutomationParam::chPan, "Pan");
        attachAuto(gain, engine::AutomationParam::chGain, "Volume");

        audible.onClick = [this]
        {
            if (const auto ch = owner.channelIndex(channelId); ch >= 0)
            {
                owner.soloedChannelId = 0;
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
            if (owner.project.channels[static_cast<std::size_t>(ch)].destination != bus)
            {
                if (owner.onChannelDestinationChanged)
                    owner.onChannelDestinationChanged(ch, bus);
                else
                {
                    owner.project.setChannelDestination(ch, bus);
                    notifyMix(ch, true);
                }
            }
        };
        actions.onClick = [this]
        {
            const auto ch = owner.channelIndex(channelId);
            if (ch >= 0 && owner.project.channels[static_cast<std::size_t>(ch)].isAutomation())
                owner.showAutomationActions(channelId, actions);
            else
                owner.showChannelMenu(channelId, &actions);
        };
    }

    ~RowControls()
    {
        for (auto& [comp, listener] : autoListeners)
            if (comp != nullptr)
                comp->removeMouseListener(listener.get());
        autoListeners.clear();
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
    AudibleButton audible;
    juce::Slider pan, gain;
    juce::ComboBox routing;
    juce::TextButton actions { "..." };
    PreviewButton preview;
    bool dragging {}, changed {};
    juce::String busSignature;
    std::vector<std::pair<juce::Component*, std::unique_ptr<ControlRightClick>>> autoListeners;
};

ChannelRackComponent::ChannelRackComponent(engine::Pattern& pattern, engine::Project& state)
    : currentPattern(pattern), project(state)
{
}

ChannelRackComponent::~ChannelRackComponent() = default;

void ChannelRackComponent::animateTarget(const engine::AutomationTarget& target)
{
    if (target.domain != engine::AutomationDomain::channel)
        return;
    flashState.trigger(target);
    repaint();
    juce::Timer::callAfterDelay(780, [safe = SafePointer(this)]
    {
        if (safe)
            safe->repaint();
    });
}

void ChannelRackComponent::repaintAutomationIndicators()
{
    if (queryAutomatedValue || flashState.target.has_value())
        repaint();
}

void ChannelRackComponent::refreshActivityMeters()
{
    const int total = totalChannelCount();
    if (static_cast<int>(lastChannelActivity.size()) != total)
        lastChannelActivity.resize(static_cast<std::size_t>(total), 0.0f);

    for (int ch = 0; ch < total; ++ch)
    {
        if (!isChannelVisible(ch))
        {
            lastChannelActivity[static_cast<std::size_t>(ch)] = 0.0f;
            continue;
        }
        const bool muted = project.channels[static_cast<std::size_t>(ch)].mix.muted;
        float raw = (!muted && queryChannelActivity)
            ? std::clamp(queryChannelActivity(ch), 0.0f, 1.0f)
            : 0.0f;
        if (!std::isfinite(raw) || raw < 0.01f)
            raw = 0.0f;
        const float quantized = raw == 0.0f ? 0.0f : std::round(raw * 32.0f) / 32.0f;
        if (lastChannelActivity[static_cast<std::size_t>(ch)] != quantized)
        {
            lastChannelActivity[static_cast<std::size_t>(ch)] = quantized;
            const int y = instrumentRowY(ch);
            if (y >= 0)
                repaint(5, y, 10, rowHeight - 4);
        }
    }
}

void ChannelRackComponent::toggleChannelSolo(int channelId)
{
    const int targetIdx = channelIndex(channelId);
    if (!juce::isPositiveAndBelow(targetIdx, static_cast<int>(project.channels.size())))
        return;

    const bool targetUnmuted = !project.channels[static_cast<std::size_t>(targetIdx)].mix.muted;
    bool allOthersMuted = project.channels.size() >= 2;
    for (std::size_t i = 0; allOthersMuted && i < project.channels.size(); ++i)
    {
        if (static_cast<int>(i) != targetIdx && !project.channels[i].mix.muted)
            allOthersMuted = false;
    }

    const bool isCurrentlySoloed = (soloedChannelId == channelId) && targetUnmuted && allOthersMuted;
    if (isCurrentlySoloed)
    {
        for (auto& ch : project.channels)
            ch.mix.muted = false;
        soloedChannelId = 0;
    }
    else
    {
        for (std::size_t i = 0; i < project.channels.size(); ++i)
            project.channels[i].mix.muted = (static_cast<int>(i) != targetIdx);
        soloedChannelId = channelId;
    }

    refreshRows();
    if (onSoloChannel)
        onSoloChannel(channelId);
    else if (onMixEdit && targetIdx >= 0)
        onMixEdit(targetIdx, true);
}

void ChannelRackComponent::cancelInteraction()
{
    ++interactionRevision;
    seeking = false;
    audioDragId = 0;
    samplerDragId = 0;
    autoDragId = 0;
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
        && project.channels[static_cast<std::size_t>(selectedChannel)].instrument.kind != engine::ProcessorKind::vst3
        && !project.channels[static_cast<std::size_t>(selectedChannel)].isAutomation();
}

int ChannelRackComponent::channelIndex(int id) const
{
    const auto found = std::find_if(project.channels.begin(), project.channels.end(),
                                    [id](const auto& source) { return source.id == id; });
    return found == project.channels.end() ? -1 : static_cast<int>(found - project.channels.begin());
}

int ChannelRackComponent::totalChannelCount() const noexcept
{
    return static_cast<int>(std::min(project.channels.size(), currentPattern.getChannels().size()));
}

bool ChannelRackComponent::isChannelVisible(int index) const noexcept
{
    if (!juce::isPositiveAndBelow(index, totalChannelCount()))
        return false;
    const auto& ch = project.channels[static_cast<std::size_t>(index)];
    switch (filter)
    {
        case Filter::all:         return true;
        case Filter::instruments: return ch.isInstrument();
        case Filter::audio:       return ch.isAudioSampler();
        case Filter::automation:  return ch.isAutomation();
    }
    return false;
}

int ChannelRackComponent::visibleChannelCount() const noexcept
{
    int count = 0;
    const int total = totalChannelCount();
    for (int i = 0; i < total; ++i)
        if (isChannelVisible(i))
            ++count;
    return count;
}

int ChannelRackComponent::parameterY() const
{
    if (!stepParametersExpanded || !isChannelVisible(selectedChannel)
        || project.channels[static_cast<std::size_t>(selectedChannel)].isAutomation()
        || !currentPattern.getChannels()[static_cast<std::size_t>(selectedChannel)].rackSteps())
        return -1;
    int visBefore = 0;
    for (int i = 0; i < selectedChannel; ++i)
        if (isChannelVisible(i))
            ++visBefore;
    return headerHeight + (visBefore + 1) * rowHeight;
}

int ChannelRackComponent::instrumentRowY(int index) const
{
    if (!isChannelVisible(index))
        return -1;
    int visPos = 0;
    for (int i = 0; i < index; ++i)
        if (isChannelVisible(i))
            ++visPos;
    return headerHeight + visPos * rowHeight + (index > selectedChannel && parameterY() >= 0 ? parameterHeight : 0);
}

int ChannelRackComponent::channelAtY(int y) const noexcept
{
    const int total = totalChannelCount();
    for (int i = 0; i < total; ++i)
    {
        const int ry = instrumentRowY(i);
        if (ry >= 0 && y >= ry && y < ry + rowHeight)
            return i;
    }
    return -1;
}

bool ChannelRackComponent::isAssetVisibleInAudioRows(const engine::AudioAsset& asset) const noexcept
{
    if (!showsAudioRows())
        return false;
    if (asset.file != juce::File())
    {
        for (const auto& ch : project.channels)
            if (ch.isAudioSampler() && ch.file == asset.file)
                return false;
    }
    return true;
}

int ChannelRackComponent::visibleAssetCount() const noexcept
{
    if (!showsAudioRows())
        return 0;
    int count = 0;
    for (const auto& asset : project.assets)
        if (isAssetVisibleInAudioRows(asset))
            ++count;
    return count;
}

int ChannelRackComponent::audioStartY() const
{
    return headerHeight + visibleChannelCount() * rowHeight + (parameterY() >= 0 ? parameterHeight : 0);
}

int ChannelRackComponent::audioRowY(int id) const
{
    if (!showsAudioRows())
        return -1;
    int pos = 0;
    for (const auto& asset : project.assets)
    {
        if (!isAssetVisibleInAudioRows(asset))
            continue;
        if (asset.id == id)
            return audioStartY() + pos * rowHeight;
        ++pos;
    }
    return -1;
}

int ChannelRackComponent::contentHeight() const
{
    return audioStartY() + visibleAssetCount() * rowHeight + 10;
}

int ChannelRackComponent::contentWidth() const
{
    const auto desired = static_cast<long long>(labelWidth) + static_cast<long long>(currentPattern.stepCount()) * 30LL + 16LL;
    return static_cast<int>(std::min(desired, 260000LL));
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
    const auto legacyIdx = row.steps.firstActive();
    const auto legacyStart = legacyIdx ? static_cast<engine::Tick>(*legacyIdx) * engine::ticksPerStep : currentPattern.length();
    const auto first = std::min(earliest == notes.end() ? currentPattern.length() : earliest->start, legacyStart);
    selectChannel(channel);
    onOpenPiano(channel, tick.value_or(first < currentPattern.length() ? first : 0));
}

void ChannelRackComponent::resized() { refreshRows(); }

void ChannelRackComponent::refreshRows()
{
    const auto& rows = currentPattern.getChannels();
    juce::String currentBusSignature;
    for (int bus = 0; bus < static_cast<int>(project.buses.size()); ++bus)
    {
        currentBusSignature << project.busDisplayName(bus) << '\n';
    }

    std::vector<int> visibleIndices;
    const int total = totalChannelCount();
    visibleIndices.reserve(static_cast<std::size_t>(total));
    for (int i = 0; i < total; ++i)
        if (isChannelVisible(i))
            visibleIndices.push_back(i);

    const auto count = visibleIndices.size();
    if (controls.size() > count)
        controls.resize(count);
    for (std::size_t v = 0; v < count; ++v)
    {
        const int chIdx = visibleIndices[v];
        const auto& source = project.channels[static_cast<std::size_t>(chIdx)];
        if (v >= controls.size())
            controls.push_back(std::make_unique<RowControls>(*this, source.id));
        else if (controls[v]->channelId != source.id)
            controls[v] = std::make_unique<RowControls>(*this, source.id);

        auto& row = *controls[v];
        const auto& name = rows[static_cast<std::size_t>(chIdx)].name;
        const auto& mix = source.mix;
        const int y = instrumentRowY(chIdx);
        const bool isAuto = source.isAutomation();

        row.audible.setTitle("Enable " + name);
        row.audible.setToggleState(!mix.muted, juce::dontSendNotification);
        row.audible.setBounds(13, y + 14, 25, 24);

        row.pan.setVisible(!isAuto);
        row.gain.setVisible(!isAuto);
        row.routing.setVisible(!isAuto);

        if (!isAuto)
        {
            row.pan.setTitle(name + " pan");
            row.pan.setValue(mix.pan, juce::dontSendNotification);
            row.pan.setBounds(37, y + 7, 36, 38);
            row.gain.setTitle(name + " gain");
            row.gain.setValue(mix.gain, juce::dontSendNotification);
            row.gain.setBounds(73, y + 7, 36, 38);
            if (row.busSignature != currentBusSignature)
            {
                row.busSignature = currentBusSignature;
                row.routing.clear(juce::dontSendNotification);
                row.routing.addItem(project.busDisplayName(0), 1);
                for (int bus = 1; bus < static_cast<int>(project.buses.size()); ++bus)
                {
                    const auto& b = project.buses[static_cast<std::size_t>(bus)];
                    const auto label = b.name.isNotEmpty() ? (juce::String(bus) + ": " + b.name)
                                                           : ("Insert " + juce::String(bus));
                    row.routing.addItem(label, bus + 1);
                }
            }
            row.routing.setTitle(name + " mixer destination");
            row.routing.setSelectedId(source.destination + 1, juce::dontSendNotification);
            row.routing.setBounds(111, y + 12, 68, 27);
        }

        row.actions.setTitle(isAuto ? ("Automation actions for " + name) : ("Channel actions for " + name));
        row.actions.setTooltip(isAuto ? "Automation actions" : "Channel actions (Rename, Replace, Duplicate, Delete)");
        row.actions.setBounds(labelWidth - 66, y + 12, 28, 27);
        row.actions.setVisible(true);

        const auto previewName = isAuto
            ? ("Open Piano Roll (Note Gate) for " + name)
            : ("Open Piano Roll for " + name);
        row.preview.setTitle(previewName);
        row.preview.setTooltip(previewName);
        if (isAuto)
        {
            row.preview.timeline = false;
            row.preview.setBounds(labelWidth - openButtonWidth - 3, y + 8, openButtonWidth, 36);
        }
        else
        {
            row.preview.timeline = !rows[static_cast<std::size_t>(chIdx)].rackSteps();
            if (row.preview.timeline)
                row.preview.setBounds(labelWidth, y + previewTop, timelineWidth(), previewHeight);
            else
                row.preview.setBounds(labelWidth - openButtonWidth - 3, y + 8, openButtonWidth, 36);
        }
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
    g.drawText(filter == Filter::audio ? "Audio" : "Channel", nameX, 0, labelWidth - nameX, 30, juce::Justification::centredLeft);
    const int totalBeats = currentPattern.getBars() * 4;
    const float beatWidth = 4.0f * stepWidth;
    const int firstBeat = std::max(0, static_cast<int>(std::floor((visible.getX() - labelWidth) / beatWidth)));
    const int lastBeat = std::min(totalBeats - 1, static_cast<int>(std::floor((visible.getRight() - labelWidth) / beatWidth)));
    for (int beat = firstBeat; beat <= lastBeat; ++beat)
        g.drawText(juce::String(beat + 1), labelWidth + static_cast<int>(beat * beatWidth), 0,
                   static_cast<int>(beatWidth), 30, juce::Justification::centred);

    const int visCount = visibleChannelCount();
    const int visAssets = visibleAssetCount();
    if (visCount == 0 && (filter != Filter::audio || visAssets == 0))
    {
        const juce::String msg = filter == Filter::audio ? "Add audio to start sequencing or arranging."
            : filter == Filter::automation ? "No automation clips in project. Right-click any knob to create one."
            : "Add an instrument or a sample to start sequencing.";
        g.drawText(msg, getLocalBounds().withTrimmedTop(headerHeight).withHeight(30), juce::Justification::centredTop);
    }

    if (playhead >= 0.0)
    {
        const auto x = labelWidth + static_cast<float>(playhead * 4.0) * stepWidth;
        g.setColour(palette.signal);
        g.fillRect(x, 24.0f, 2.0f, 10.0f);
        juce::Path marker;
        marker.addTriangle(x - 4.0f, 23.0f, x + 6.0f, 23.0f, x + 1.0f, 29.0f);
        g.fillPath(marker);
    }

    const auto drawActivityBar = [&](int rowY, juce::Colour col, bool muted, int chIdx)
    {
        float raw = (!muted && queryChannelActivity)
            ? std::clamp(queryChannelActivity(chIdx), 0.0f, 1.0f)
            : 0.0f;
        if (!std::isfinite(raw) || raw < 0.01f)
            raw = 0.0f;
        const float level = raw == 0.0f ? 0.0f : std::round(raw * 32.0f) / 32.0f;
        const juce::Rectangle<float> bar(7.0f, static_cast<float>(rowY + 3), 4.5f, static_cast<float>(rowHeight - 9));
        g.setColour(col.withAlpha(muted ? 0.14f : 0.28f));
        g.fillRoundedRectangle(bar, 2.0f);
        if (!muted && level > 0.02f)
        {
            g.setColour(col.withAlpha(0.28f * level));
            g.fillRoundedRectangle(bar.expanded(1.5f, 1.0f), 3.0f);
            g.setColour(col.interpolatedWith(palette.text, 0.35f * level).withAlpha(0.35f + 0.65f * level));
            g.fillRoundedRectangle(bar, 2.0f);
        }
    };

    const int draggedChannel = sequenceDrag ? channelIndex(sequenceDrag->channelId) : -1;
    const int total = totalChannelCount();
    for (int ch = 0; ch < total; ++ch)
    {
        if (!isChannelVisible(ch))
            continue;
        const int y = instrumentRowY(ch);
        if (y + rowHeight <= visible.getY() || y >= visible.getBottom())
            continue;

        const auto& source = project.channels[static_cast<std::size_t>(ch)];
        const auto& channel = ch == draggedChannel ? sequenceDrag->draft : channels[static_cast<std::size_t>(ch)];

        if (source.isAutomation())
        {
            const auto& data = *source.automation;
            const juce::Colour autoCol(source.colourArgb != 0 ? source.colourArgb : data.colourArgb);
            g.setColour(ch == selectedChannel ? autoCol.withAlpha(0.18f) : palette.panel);
            g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 11),
                                   static_cast<float>(rowHeight - 6), 4.0f);
            drawActivityBar(y, autoCol, source.mix.muted, ch);

            drawChannelIcon(g, resolveChannelIcon(source),
                            juce::Rectangle<float>(42.0f, static_cast<float>(y + 8), 16.0f, 16.0f), autoCol);

            g.setColour(palette.text);
            g.setFont(13.0f);
            g.drawFittedText(source.name, { 62, y + 2, labelWidth - 62 - 70, rowHeight - 22 },
                             juce::Justification::centredLeft, 1);
            g.setColour(palette.muted);
            g.setFont(11.0f);
            const juce::String subText = juce::String(static_cast<int>(data.targets.size()))
                + (data.targets.size() == 1 ? " target  |  Drag to Playlist" : " targets  |  Drag to Playlist");
            g.drawFittedText(subText, { 46, y + rowHeight - 24, labelWidth - 46 - 70, 16 },
                             juce::Justification::centredLeft, 1);

            const auto preview = juce::Rectangle<int>(labelWidth, y + previewTop, stepAreaWidth, previewHeight).toFloat();
            g.setColour(palette.raised);
            g.fillRoundedRectangle(preview, 4.0f);
            g.setColour(ch == selectedChannel ? autoCol : autoCol.withAlpha(0.5f));
            g.drawRoundedRectangle(preview.reduced(0.5f), 4.0f, 1.0f);
            const int firstBar = std::max(1, static_cast<int>(std::floor((visible.getX() - labelWidth) / (engine::ticksPerBar * tickWidth))));
            const int lastBar = std::min(currentPattern.getBars() - 1, static_cast<int>(std::ceil((visible.getRight() - labelWidth) / (engine::ticksPerBar * tickWidth))));
            for (int bar = firstBar; bar <= lastBar; ++bar)
            {
                const float x = labelWidth + bar * engine::ticksPerBar * tickWidth;
                g.setColour(palette.line.withAlpha(0.5f));
                g.drawVerticalLine(static_cast<int>(x), preview.getY() + 2.0f, preview.getBottom() - 2.0f);
            }

            if (preview.getWidth() > 8.0f && data.lengthTicks > 0)
            {
                const auto splineRect = preview.reduced(3.0f, 4.0f);
                const int samples = std::clamp(static_cast<int>(splineRect.getWidth() / 2.0f), 2, 256);
                juce::Path spline;
                for (int s = 0; s <= samples; ++s)
                {
                    const double u = static_cast<double>(s) / static_cast<double>(samples);
                    const double t = u * static_cast<double>(data.lengthTicks);
                    const double val = engine::evaluateRawSpline(data.nodes, t);
                    const float px = splineRect.getX() + static_cast<float>(u) * splineRect.getWidth();
                    const float py = splineRect.getBottom() - static_cast<float>(std::clamp(val, 0.0, 1.0)) * splineRect.getHeight();
                    if (s == 0)
                        spline.startNewSubPath(px, py);
                    else
                        spline.lineTo(px, py);
                }
                juce::Path fill = spline;
                fill.lineTo(splineRect.getRight(), splineRect.getBottom());
                fill.lineTo(splineRect.getX(), splineRect.getBottom());
                fill.closeSubPath();
                g.setColour(autoCol.withAlpha(0.18f));
                g.fillPath(fill);
                g.setColour(autoCol.withAlpha(source.mix.muted ? 0.45f : 0.9f));
                g.strokePath(spline, juce::PathStrokeType(1.5f));

                if (!channel.notes.empty())
                {
                    g.setColour(palette.audio.withAlpha(0.7f));
                    for (const auto& note : channel.notes)
                    {
                        const float nx = labelWidth + note.start * tickWidth;
                        const float nw = std::max(2.0f, note.duration * tickWidth);
                        if (nx < preview.getRight())
                            g.fillRect(nx, preview.getBottom() - 5.0f, std::min(nw, preview.getRight() - nx), 3.0f);
                    }
                }
            }
            continue;
        }

        const auto grid = channel.rackSteps();
        const juce::Colour chColour = source.colourArgb != 0 ? juce::Colour(source.colourArgb)
            : (source.isAudioSampler() ? palette.audio : palette.accent);

        g.setColour(ch == selectedChannel ? chColour.withAlpha(0.22f)
                    : (source.colourArgb != 0 ? chColour.withAlpha(0.08f) : palette.panel));
        g.fillRoundedRectangle(8.0f, static_cast<float>(y), static_cast<float>(labelWidth - 11), static_cast<float>(rowHeight - 6), 4.0f);
        drawActivityBar(y, chColour, source.mix.muted, ch);

        drawChannelIcon(g, resolveChannelIcon(source),
                        juce::Rectangle<float>(static_cast<float>(nameX), static_cast<float>(y + (rowHeight - 6 - 16) / 2), 16.0f, 16.0f),
                        chColour);

        g.setColour(palette.text);
        g.setFont(13.0f);
        const int textX = nameX + 20;
        const int nameWidth = labelWidth - textX - 68;
        g.drawFittedText(channel.name, { textX, y, nameWidth, rowHeight - 6 }, juce::Justification::centredLeft, 1);

        if (grid)
        {
            const int totalSteps = currentPattern.stepCount();
            const int firstStep = std::max(0, static_cast<int>(std::floor((visible.getX() - labelWidth) / stepWidth)));
            const int lastStep = std::min(totalSteps - 1, static_cast<int>(std::floor((visible.getRight() - labelWidth) / stepWidth)));
            for (int step = firstStep; step <= lastStep; ++step)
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
        const int firstBar = std::max(1, static_cast<int>(std::floor((visible.getX() - labelWidth) / (engine::ticksPerBar * tickWidth))));
        const int lastBar = std::min(currentPattern.getBars() - 1, static_cast<int>(std::ceil((visible.getRight() - labelWidth) / (engine::ticksPerBar * tickWidth))));
        for (int bar = firstBar; bar <= lastBar; ++bar)
        {
            const float x = labelWidth + bar * engine::ticksPerBar * tickWidth;
            g.drawVerticalLine(static_cast<int>(x), preview.getY() + 2.0f, preview.getBottom() - 2.0f);
        }
        int lowPitch = engine::legacyStepPitch;
        int highPitch = engine::legacyStepPitch;
        if (!channel.notes.empty())
        {
            const auto [lowest, highest] = std::minmax_element(channel.notes.begin(), channel.notes.end(),
                [](const auto& a, const auto& b) { return a.noteNumber < b.noteNumber; });
            lowPitch = lowest->noteNumber;
            highPitch = highest->noteNumber;
        }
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
        {
            const int firstStep = std::max(0, static_cast<int>(std::floor((visible.getX() - labelWidth) / stepWidth)));
            const int lastStep = std::min(currentPattern.stepCount() - 1, static_cast<int>(std::floor((visible.getRight() - labelWidth) / stepWidth)));
            for (int step = firstStep; step <= lastStep; ++step)
                if (channel.steps[static_cast<std::size_t>(step)])
                    trace(engine::legacyStepPitch, step * engine::ticksPerStep, engine::ticksPerStep);
        }
    }
    drawStepParameters(g);
    drawAudioRows(g);
}

void ChannelRackComponent::paintOverChildren(juce::Graphics& g)
{
    if (!project.hasActiveAutomation() && !flashState.target.has_value())
        return;
    if (!queryAutomatedValue && !flashState.target.has_value())
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    for (const auto& rowPtr : controls)
    {
        const auto& row = *rowPtr;
        const int ch = channelIndex(row.channelId);
        if (ch < 0 || project.channels[static_cast<std::size_t>(ch)].isAutomation())
            continue;

        const engine::AutomationTarget tMute { engine::AutomationDomain::channel, row.channelId, -1, engine::AutomationParam::chMute, -1 };
        const engine::AutomationTarget tPan  { engine::AutomationDomain::channel, row.channelId, -1, engine::AutomationParam::chPan, -1 };
        const engine::AutomationTarget tGain { engine::AutomationDomain::channel, row.channelId, -1, engine::AutomationParam::chGain, -1 };

        const auto vMute = queryAutomatedValue ? queryAutomatedValue(tMute) : std::nullopt;
        const auto vPan  = queryAutomatedValue ? queryAutomatedValue(tPan)  : std::nullopt;
        const auto vGain = queryAutomatedValue ? queryAutomatedValue(tGain) : std::nullopt;

        paintToggleAutomationIndicator(g, row.audible.getBounds().toFloat(), vMute, flashState.isActiveFor(tMute, nowMs));
        const auto panAngles = row.pan.getRotaryParameters();
        paintKnobAutomationIndicator(g, row.pan.getBounds().toFloat(), vPan, flashState.isActiveFor(tPan, nowMs),
                                     panAngles.startAngleRadians, panAngles.endAngleRadians);
        const auto gainAngles = row.gain.getRotaryParameters();
        paintKnobAutomationIndicator(g, row.gain.getBounds().toFloat(), vGain, flashState.isActiveFor(tGain, nowMs),
                                     gainAngles.startAngleRadians, gainAngles.endAngleRadians);
    }
}

void ChannelRackComponent::repaintPlayhead(double prevBeat, double nextBeat)
{
    const int totalSteps = currentPattern.stepCount();
    if (totalSteps <= 0)
        return;
    const float stepWidth = static_cast<float>(timelineWidth()) / static_cast<float>(totalSteps);
    const auto dirtyFor = [&](double beat)
    {
        if (beat < 0.0)
            return;
        const int x = labelWidth + static_cast<int>(std::floor(beat * 4.0 * stepWidth));
        repaint(x - 8, 18, 18, 18);
    };
    dirtyFor(prevBeat);
    dirtyFor(nextBeat);
}

void ChannelRackComponent::drawStepParameters(juce::Graphics& g) const
{
    const int y = parameterY();
    if (y < 0)
        return;
    const auto visible = g.getClipBounds();
    if (y + parameterHeight <= visible.getY() || y >= visible.getBottom())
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
    const int firstStep = std::max(0, static_cast<int>(std::floor((visible.getX() - labelWidth) / stepWidth)));
    const int lastStep = std::min(currentPattern.stepCount() - 1, static_cast<int>(std::floor((visible.getRight() - labelWidth) / stepWidth)));
    const auto bar = [&](int step, float value, juce::Colour colour)
    {
        if (step < firstStep || step > lastStep)
            return;
        const float x = labelWidth + step * stepWidth + 3.0f;
        const float level = pan ? baseline + value * (bottom - baseline) : bottom - value * (bottom - top);
        g.setColour(colour);
        g.fillRect(x, std::min(level, static_cast<float>(baseline)), stepWidth - 6.0f,
                   std::max(2.0f, std::abs(level - baseline)));
    };
    for (int step = firstStep; step <= lastStep; ++step)
        if (row.steps[static_cast<std::size_t>(step)])
            bar(step, pan ? 0.0f : 1.0f, palette.muted);
    for (const auto& note : row.notes)
        bar(note.start / engine::ticksPerStep, pan ? note.pan : note.velocity, palette.accent);
}

void ChannelRackComponent::drawAudioRows(juce::Graphics& g) const
{
    if (!showsAudioRows())
        return;
    const auto& palette = workspace::colours(*this);
    const auto visible = g.getClipBounds();
    int y = audioStartY();
    for (const auto& asset : project.assets)
    {
        if (!isAssetVisibleInAudioRows(asset))
            continue;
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

void ChannelRackComponent::showChannelMenu(int channelId, juce::Component* anchor)
{
    const int chIdx = channelIndex(channelId);
    if (!juce::isPositiveAndBelow(chIdx, totalChannelCount()))
        return;

    const auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
    const auto& row = currentPattern.getChannels()[static_cast<std::size_t>(chIdx)];
    const bool isSampler = ch.isAudioSampler();
    const bool isHosted = engine::isHostedInstrument(ch.instrument.kind);
    const bool hasSteps = row.rackSteps().has_value();

    juce::PopupMenu menu;
    menu.addItem(1, "Open Piano Roll...");
    if (isSampler)
        menu.addItem(2, "Open Sampler...");
    else if (isHosted)
        menu.addItem(2, "Open Instrument...");
    menu.addItem(3, "Rename, color & icon...");
    if (!ch.isAutomation())
        menu.addItem(8, "Automate Mute...", onCreateAutomationClip != nullptr || onLinkToAutomationClip != nullptr);
    menu.addSeparator();

    std::vector<std::pair<juce::String, juce::String>> replaceList;
    if (listReplaceableInstruments)
        replaceList = listReplaceableInstruments();
    if (!replaceList.empty())
    {
        juce::PopupMenu replaceSub;
        for (std::size_t i = 0; i < replaceList.size(); ++i)
            replaceSub.addItem(1000 + static_cast<int>(i), replaceList[i].first);
        menu.addSubMenu("Replace", replaceSub, onReplaceChannel != nullptr);
    }

    menu.addItem(4, "Duplicate", static_cast<int>(project.channels.size()) < engine::maxChannels);
    menu.addItem(5, "Delete");
    menu.addSeparator();
    menu.addItem(6, "Copy pattern\tCtrl+C", onCopyChannelPattern != nullptr);
    menu.addItem(7, "Paste pattern\tCtrl+V",
                 onPasteChannelPattern != nullptr && (!canPasteChannelPattern || canPasteChannelPattern()));

    if (hasSteps)
    {
        menu.addSeparator();
        juce::PopupMenu stepsSub;
        stepsSub.addItem(12, "Fill every 2 steps");
        stepsSub.addItem(14, "Fill every 4 steps");
        stepsSub.addItem(18, "Fill every 8 steps");
        stepsSub.addSeparator();
        stepsSub.addItem(11, "Rotate left");
        stepsSub.addItem(13, "Rotate right");
        menu.addSubMenu("Steps", stepsSub);
    }

    auto opts = anchor != nullptr ? juce::PopupMenu::Options().withTargetComponent(anchor) : juce::PopupMenu::Options();
    juce::Component::SafePointer<juce::Component> safeAnchor(anchor);
    menu.showMenuAsync(opts,
        [safe = SafePointer(this), safeAnchor, revision = interactionRevision, channelId, replaceList = std::move(replaceList)](int choice)
        {
            if (!safe || choice == 0 || safe->interactionRevision != revision)
                return;
            const int ch = safe->channelIndex(channelId);
            if (!juce::isPositiveAndBelow(ch, safe->totalChannelCount()))
                return;
            const auto& channelObj = safe->project.channels[static_cast<std::size_t>(ch)];
            if (choice == 1)
            {
                safe->openPiano(ch, std::nullopt);
            }
            else if (choice == 2)
            {
                if (channelObj.isAudioSampler() && safe->onOpenSampler)
                    safe->onOpenSampler(ch);
                else if (engine::isHostedInstrument(channelObj.instrument.kind) && safe->onOpenInstrument)
                    safe->onOpenInstrument(channelId);
            }
            else if (choice == 3)
            {
                showChannelCustomizeDialog(safe.getComponent(), channelObj,
                    [safe, channelId](juce::String newName, std::uint32_t newCol, std::uint16_t newIcon)
                    {
                        if (safe && safe->onCustomizeChannel)
                            safe->onCustomizeChannel(channelId, newName, newCol, newIcon);
                    });
            }
            else if (choice == 4)
            {
                if (safe->onDuplicateChannel)
                    safe->onDuplicateChannel(channelId);
            }
            else if (choice == 5)
            {
                if (safe->onRemoveChannel)
                    safe->onRemoveChannel(channelId);
            }
            else if (choice == 6)
            {
                if (safe->onCopyChannelPattern)
                    safe->onCopyChannelPattern(ch);
            }
            else if (choice == 7)
            {
                if (safe->onPasteChannelPattern)
                    safe->onPasteChannelPattern(ch);
            }
            else if (choice == 8 && !channelObj.isAutomation())
            {
                juce::Component* targetAnchor = safeAnchor.getComponent();
                for (auto& c : safe->controls)
                {
                    if (c->channelId == channelId)
                    {
                        targetAnchor = &c->audible;
                        break;
                    }
                }
                if (targetAnchor == nullptr)
                    targetAnchor = safe.getComponent();
                const engine::AutomationTarget target { engine::AutomationDomain::channel, channelId, -1,
                                                          engine::AutomationParam::chMute, -1,
                                                          channelObj.name + ": Mute" };
                showTargetAutomationMenu(*safe, *targetAnchor, target, safe->onCreateAutomationClip,
                                         safe->onLinkToAutomationClip, safe->listAutomationClips);
            }
            else if (choice >= 1000 && static_cast<std::size_t>(choice - 1000) < replaceList.size())
            {
                if (safe->onReplaceChannel)
                    safe->onReplaceChannel(channelId, replaceList[static_cast<std::size_t>(choice - 1000)].second);
            }
            else if (choice == 11 || choice == 12 || choice == 13 || choice == 14 || choice == 18)
            {
                if (safe->canEditSequence && !safe->canEditSequence())
                    return;
                auto& rowData = safe->currentPattern.getChannels()[static_cast<std::size_t>(ch)];
                const auto count = safe->currentPattern.stepCount();
                const bool changed = (choice == 11 || choice == 13)
                    ? rowData.rotateRackSteps(count, choice == 11 ? -1 : 1)
                    : rowData.fillRackSteps(count, choice - 10);
                if (changed && safe->onEdit)
                    safe->onEdit(ch);
                safe->repaint();
            }
        });
}

void ChannelRackComponent::showAutomationActions(int channelId, juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Open Channel Settings...");
    menu.addItem(5, "Rename, color & icon...");
    menu.addItem(2, "Open Piano Roll (Note Gate)...");
    menu.addItem(3, "Place in Playlist");
    menu.addItem(6, "Duplicate", static_cast<int>(project.channels.size()) < engine::maxChannels);
    menu.addSeparator();
    menu.addItem(4, "Delete Automation Channel");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = SafePointer(this), revision = interactionRevision, channelId](int choice)
        {
            if (!safe || choice == 0 || safe->interactionRevision != revision)
                return;
            const auto ch = safe->channelIndex(channelId);
            if (ch < 0 || !safe->project.channels[static_cast<std::size_t>(ch)].isAutomation())
                return;
            if (choice == 1)
            {
                if (safe->onOpenAutomationEditor)
                    safe->onOpenAutomationEditor(channelId);
            }
            else if (choice == 2)
            {
                safe->openPiano(ch, std::nullopt);
            }
            else if (choice == 3)
            {
                if (safe->onPlaceAutomation)
                    safe->onPlaceAutomation(channelId);
            }
            else if (choice == 4)
            {
                if (safe->onDeleteAutomation)
                    safe->onDeleteAutomation(channelId);
            }
            else if (choice == 5)
            {
                showChannelCustomizeDialog(safe.getComponent(), safe->project.channels[static_cast<std::size_t>(ch)],
                    [safe, channelId](juce::String newName, std::uint32_t newCol, std::uint16_t newIcon)
                    {
                        if (safe && safe->onCustomizeChannel)
                            safe->onCustomizeChannel(channelId, newName, newCol, newIcon);
                    });
            }
            else if (choice == 6)
            {
                if (safe->onDuplicateChannel)
                    safe->onDuplicateChannel(channelId);
            }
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
        seeking = left && e.x >= labelWidth;
        if (seeking)
            seekFromHeader(e.x);
        return;
    }
    const auto audioY = audioStartY();
    if (e.y >= audioY)
    {
        const int targetPos = (e.y - audioY) / rowHeight;
        if (showsAudioRows() && e.x >= 8 && e.x < labelWidth - 8 && targetPos >= 0)
        {
            int pos = 0;
            int foundId = 0;
            for (const auto& asset : project.assets)
            {
                if (!isAssetVisibleInAudioRows(asset))
                    continue;
                if (pos == targetPos)
                {
                    foundId = asset.id;
                    break;
                }
                ++pos;
            }
            if (foundId != 0)
            {
                if (right || e.x >= labelWidth - 36)
                    showAudioActions(foundId);
                else if (left && e.getNumberOfClicks() >= 2 && onOpenAudioSampler)
                    onOpenAudioSampler(foundId);
                else
                    audioDragId = foundId;
            }
        }
        return;
    }

    const int graphY = parameterY();
    const bool graph = graphY >= 0 && e.y >= graphY && e.y < graphY + parameterHeight;
    const int ch = graph ? selectedChannel : channelAtY(e.y);
    if (!juce::isPositiveAndBelow(ch, totalChannelCount()) || !isChannelVisible(ch))
        return;

    const auto& chObj = project.channels[static_cast<std::size_t>(ch)];
    auto findCtrlForChannel = [this](int id) -> RowControls*
    {
        for (auto& c : controls)
            if (c->channelId == id)
                return c.get();
        return nullptr;
    };

    if (chObj.isAutomation())
    {
        if (left)
        {
            selectChannel(ch);
            if (onChannelSelected)
                onChannelSelected(ch);
            if (e.getNumberOfClicks() >= 2 && onOpenAutomationEditor)
                onOpenAutomationEditor(chObj.id);
            else if (e.x >= 8 && e.x < labelWidth + timelineWidth())
                autoDragId = chObj.id;
        }
        else if (auto* ctrl = findCtrlForChannel(chObj.id))
        {
            showAutomationActions(chObj.id, ctrl->actions);
        }
        return;
    }

    if (!graph && e.x < labelWidth)
    {
        if (left)
        {
            selectChannel(ch);
            if (onChannelSelected)
                onChannelSelected(ch);
            if (e.getNumberOfClicks() >= 2)
            {
                if (chObj.isAudioSampler() && onOpenSampler)
                    onOpenSampler(ch);
                else if (engine::isHostedInstrument(chObj.instrument.kind) && onOpenInstrument)
                    onOpenInstrument(chObj.id);
            }
            else if (chObj.isAudioSampler() && chObj.file.existsAsFile())
            {
                samplerDragId = chObj.id;
            }
        }
        else
        {
            selectChannel(ch);
            if (onChannelSelected)
                onChannelSelected(ch);
            auto* ctrl = findCtrlForChannel(chObj.id);
            showChannelMenu(chObj.id, ctrl != nullptr ? &ctrl->actions : nullptr);
        }
        return;
    }

    if (e.x < labelWidth || e.x >= labelWidth + timelineWidth())
        return;

    if (!graph && ch != selectedChannel)
    {
        selectChannel(ch);
        if (onChannelSelected)
            onChannelSelected(ch);
    }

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
    const auto id = chObj.id;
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
    setMouseCursor(e.y < headerHeight && e.x >= labelWidth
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
    else if (samplerDragId != 0 && e.mouseWasDraggedSinceMouseDown())
    {
        const auto id = std::exchange(samplerDragId, 0);
        const int chIdx = channelIndex(id);
        const int y = instrumentRowY(chIdx);
        if (juce::isPositiveAndBelow(chIdx, static_cast<int>(project.channels.size())) && y >= 0)
        {
            const auto& ch = project.channels[static_cast<std::size_t>(chIdx)];
            if (ch.file.existsAsFile())
                if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                {
                    const auto rowImage = createComponentSnapshot({ 8, y, labelWidth - 16, rowHeight - 6 });
                    container->startDragging("musika-file:" + ch.file.getFullPathName(), this, juce::ScaledImage(rowImage));
                }
        }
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
    else if (autoDragId != 0 && e.mouseWasDraggedSinceMouseDown())
    {
        const auto id = std::exchange(autoDragId, 0);
        const int chIdx = channelIndex(id);
        const int y = instrumentRowY(chIdx);
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this); container && y >= 0)
        {
            const auto rowImage = createComponentSnapshot({ 8, y, labelWidth - 16, rowHeight - 6 });
            container->startDragging("musika-automation:" + juce::String(id), this, juce::ScaledImage(rowImage));
        }
    }
}

void ChannelRackComponent::mouseUp(const juce::MouseEvent&)
{
    seeking = false;
    audioDragId = 0;
    samplerDragId = 0;
    autoDragId = 0;
    if (!sequenceDrag)
        return;

    auto drag = std::exchange(sequenceDrag, std::nullopt);
    const int ch = channelIndex(drag->channelId);
    if (juce::isPositiveAndBelow(ch, totalChannelCount()) && (!canEditSequence || canEditSequence()))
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
