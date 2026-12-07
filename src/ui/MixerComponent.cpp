#include "MixerComponent.h"
#include "WorkspaceTheme.h"
#include <algorithm>

namespace musika::ui
{
namespace
{
juce::String busName(int index)
{
    return index == 0 ? juce::String("Master") : "Insert " + juce::String(index);
}
}

MixerComponent::MixerComponent(engine::Project& state, engine::Sequencer& source)
    : project(state), sequencer(source)
{
    refresh();
}

void MixerComponent::addStrip(std::size_t i)
{
    auto& strip = *tracks.emplace_back(std::make_unique<Strip>());
    strip.name.setText(busName(static_cast<int>(i)), juce::dontSendNotification);
    strip.name.setJustificationType(juce::Justification::centredLeft);
    strip.name.setFont(workspace::font(14.0f, juce::Font::bold));
    strip.gain.setSliderStyle(juce::Slider::LinearVertical);
    strip.gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 46, 21);
    strip.gain.setRange(0.0, 1.25, 0.01);
    strip.pan.setSliderStyle(juce::Slider::LinearHorizontal);
    strip.pan.setTextBoxStyle(juce::Slider::TextBoxRight, false, 37, 21);
    strip.pan.setRange(-1.0, 1.0, 0.01);
    strip.gain.setTitle(strip.name.getText() + " gain");
    strip.pan.setTitle(strip.name.getText() + " pan");
    strip.gain.setDoubleClickReturnValue(true, 1.0);
    strip.pan.setDoubleClickReturnValue(true, 0.0);

    const auto changed = [this, i](float engine::MixSettings::*member, const juce::Slider& control)
    {
        auto& stripState = *tracks[i];
        const auto value = static_cast<float>(control.getValue());
        if (project.buses[i].*member != value)
        {
            project.buses[i].*member = value;
            stripState.changed = stripState.dragging;
            if (onEdit) onEdit(!stripState.dragging);
        }
    };
    strip.gain.onValueChange = [this, i, changed] { changed(&engine::MixSettings::gain, tracks[i]->gain); };
    strip.pan.onValueChange = [this, i, changed] { changed(&engine::MixSettings::pan, tracks[i]->pan); };
    for (auto* slider : { &strip.gain, &strip.pan })
    {
        slider->onDragStart = [this, i] { tracks[i]->dragging = true; };
        slider->onDragEnd = [this, i]
        {
            auto& track = *tracks[i];
            track.dragging = false;
            if (std::exchange(track.changed, false) && onEdit)
                onEdit(true);
        };
    }
    strip.mute.onClick = [this, i]
    {
        project.buses[i].muted = tracks[i]->mute.getToggleState();
        if (onEdit) onEdit(true);
    };
    strip.sends.onClick = [this, i] { showSends(static_cast<int>(i)); };
    strip.effects.onClick = [this, i] { if (onEffects) onEffects(static_cast<int>(i), tracks[i]->effects); };

    for (auto* control : std::initializer_list<juce::Component*> { &strip.name, &strip.gain, &strip.pan, &strip.mute, &strip.sends, &strip.effects })
        addAndMakeVisible(*control);
    strip.sends.setEnabled(i != 0);
}

void MixerComponent::refresh()
{
    while (tracks.size() > project.buses.size())
        tracks.pop_back();
    while (tracks.size() < project.buses.size())
        addStrip(tracks.size());
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        auto& strip = *tracks[i];
        const auto& bus = project.buses[i];
        strip.gain.setValue(bus.gain, juce::dontSendNotification);
        strip.pan.setValue(bus.pan, juce::dontSendNotification);
        strip.mute.setToggleState(bus.muted, juce::dontSendNotification);
        strip.effects.setButtonText("Effects (" + juce::String(static_cast<int>(bus.effects.size())) + ")");
        strip.sends.setButtonText(i == 0 ? "Output" : "Sends (" + juce::String(static_cast<int>(bus.sends.size())) + ")");
    }
    resized();
    repaint();
}

void MixerComponent::showSends(int source)
{
    juce::PopupMenu menu;
    const auto& sends = project.buses[static_cast<std::size_t>(source)].sends;
    for (int i = 0; i < static_cast<int>(project.buses.size()); ++i)
        if (i != source)
        {
            const auto send = std::find_if(sends.begin(), sends.end(), [i](const auto& entry) { return entry.destination == i; });
            const auto label = send != sends.end() ? busName(i) + "  " + juce::String(send->gain * 100.0f, 0) + "%"
                                                   : busName(i);
            menu.addItem(i + 1, label, true, send != sends.end());
        }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tracks[static_cast<std::size_t>(source)]->sends),
        [safe = SafePointer(this), source](int choice)
        {
            if (safe && choice > 0 && juce::isPositiveAndBelow(source, static_cast<int>(safe->tracks.size()))
                                   && juce::isPositiveAndBelow(choice - 1, static_cast<int>(safe->tracks.size())))
                safe->editSend(source, choice - 1);
        });
}

void MixerComponent::editSend(int source, int destination)
{
    const auto& sends = project.buses[static_cast<std::size_t>(source)].sends;
    const auto send = std::find_if(sends.begin(), sends.end(),
                                   [destination](const auto& entry) { return entry.destination == destination; });
    auto* dialog = new juce::AlertWindow(busName(source) + " to " + busName(destination),
                                         "Enter send gain from 0 to 125%. Use 0 to remove the send.",
                                         juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor("gain", send == sends.end() ? "100" : juce::String(send->gain * 100.0f, 1));
    dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = SafePointer(this), dialog, source, destination](int result)
        {
            if (!safe || result != 1 || !juce::isPositiveAndBelow(source, static_cast<int>(safe->tracks.size()))
                                     || !juce::isPositiveAndBelow(destination, static_cast<int>(safe->tracks.size())))
                return;
            const auto entry = dialog->getTextEditorContents("gain").trim();
            const auto gain = entry.getFloatValue() / 100.0f;
            if (entry.isEmpty() || !entry.containsOnly("0123456789.") || entry.retainCharacters(".").length() > 1
                || !entry.containsAnyOf("0123456789") || !std::isfinite(gain) || gain < 0.0f || gain > 1.25f)
            {
                if (safe->onStatus) safe->onStatus("Enter a send gain from 0 to 125%.");
                return;
            }
            auto buses = safe->project.buses;
            auto& next = buses[static_cast<std::size_t>(source)].sends;
            const auto existing = std::find_if(next.begin(), next.end(), [destination](const auto& item)
            {
                return item.destination == destination;
            });
            if (existing == next.end() && gain > 0.0f)
                next.push_back({ destination, gain });
            else if (existing != next.end() && gain == 0.0f)
                next.erase(existing);
            else if (existing != next.end() && gain != existing->gain)
                existing->gain = gain;
            else
                return;

            std::vector<int> order;
            if (!engine::routingOrder(buses, order))
            {
                if (safe->onStatus) safe->onStatus("That send would create a feedback loop.");
                return;
            }
            safe->project.buses = std::move(buses);
            safe->refresh();
            if (safe->onEdit) safe->onEdit(true);
        }), true);
}

void MixerComponent::resized()
{
    auto space = getLocalBounds().reduced(10, 4);
    for (auto& track : tracks)
    {
        track->card = space.removeFromLeft(stripWidth).reduced(3, 0);
        auto area = track->card.reduced(9, 4);
        track->name.setBounds(area.removeFromTop(22));
        track->effects.setBounds(area.removeFromTop(24).reduced(0, 2));
        auto switches = area.removeFromBottom(24);
        track->mute.setBounds(switches.removeFromLeft(53));
        track->sends.setBounds(switches.reduced(1, 1));
        track->pan.setBounds(area.removeFromBottom(23));
        area.reduce(1, 2);
        track->meter = area.removeFromRight(37);
        track->gain.setBounds(area);
    }
}

void MixerComponent::paint(juce::Graphics& g)
{
    const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = workspace::colours(*this);
    g.fillAll(canvas);
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = *tracks[i];
        if (!g.clipRegionIntersects(track.card))
            continue;
        const auto bounds = track.meter;
        g.setColour(i == 0 ? raised : panel);
        g.fillRoundedRectangle(track.card.toFloat(), 6.0f);
        g.setColour(i == 0 ? accent.withAlpha(0.5f) : line);
        g.drawRoundedRectangle(track.card.toFloat().reduced(0.5f), 6.0f, 1.0f);

        const float peak = sequencer.meter(static_cast<int>(i));
        const auto db = juce::Decibels::gainToDecibels(peak, -60.0f);
        const auto label = db <= -60.0f ? juce::String("-inf") : juce::String(db, 1);
        const auto bar = bounds.withTrimmedBottom(16).reduced(9, 2);
        g.setColour(background);
        g.fillRoundedRectangle(bar.toFloat(), 3.0f);
        const auto amount = static_cast<int>(std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f) * bar.getHeight());
        g.setColour(peak > 1.0f ? juce::Colour(0xfff6877c) : db > -6.0f ? accent : signal);
        g.fillRoundedRectangle(bar.withTop(bar.getBottom() - amount).toFloat(), 2.0f);

        g.setColour(line);
        for (int tick = 1; tick <= 4; ++tick)
        {
            const auto y = bar.getY() + bar.getHeight() * tick / 5;
            g.drawHorizontalLine(y, static_cast<float>(bar.getRight() + 2), static_cast<float>(bar.getRight() + 6));
        }
        g.setFont(workspace::font(10.0f));
        g.setColour(muted);
        g.drawText(label, bounds.withTop(bounds.getBottom() - 15), juce::Justification::centred, false);
    }
}
}
