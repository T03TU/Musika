#include "MixerComponent.h"
#include <cmath>

namespace musika::ui
{
MixerComponent::MixerComponent(engine::Project& state, engine::Sequencer& source)
    : project(state), sequencer(source)
{
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        auto& strip = tracks[i];
        strip.name.setText(i == 0 ? "Master" : "Insert " + juce::String(static_cast<int>(i)), juce::dontSendNotification);
        strip.name.setJustificationType(juce::Justification::centred);
        strip.gain.setSliderStyle(juce::Slider::LinearVertical);
        strip.gain.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 24);
        strip.gain.setRange(0.0, 1.25, 0.01);
        strip.pan.setSliderStyle(juce::Slider::LinearHorizontal);
        strip.pan.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 24);
        strip.pan.setRange(-1.0, 1.0, 0.01);
        strip.gain.setTitle(strip.name.getText() + " gain");
        strip.pan.setTitle(strip.name.getText() + " pan");
        strip.gain.setDoubleClickReturnValue(true, 1.0);
        strip.pan.setDoubleClickReturnValue(true, 0.0);
        strip.gain.onValueChange = [this, i]
        {
            project.buses[i].gain = static_cast<float>(tracks[i].gain.getValue());
            if (onEdit) onEdit();
        };
        strip.pan.onValueChange = [this, i]
        {
            project.buses[i].pan = static_cast<float>(tracks[i].pan.getValue());
            if (onEdit) onEdit();
        };
        strip.mute.onClick = [this, i]
        {
            project.buses[i].muted = tracks[i].mute.getToggleState();
            if (onEdit) onEdit();
        };

        for (auto* control : { static_cast<juce::Component*>(&strip.name), static_cast<juce::Component*>(&strip.gain),
                               static_cast<juce::Component*>(&strip.pan), static_cast<juce::Component*>(&strip.mute) })
            addAndMakeVisible(*control);
    }
    refresh();
}

void MixerComponent::refresh()
{
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        auto& strip = tracks[i];
        const auto& bus = project.buses[i];
        strip.gain.setValue(bus.gain, juce::dontSendNotification);
        strip.pan.setValue(bus.pan, juce::dontSendNotification);
        strip.mute.setToggleState(bus.muted, juce::dontSendNotification);
    }
}

void MixerComponent::resized()
{
    auto space = getLocalBounds().reduced(12);
    const int width = space.getWidth() / engine::busCount;
    for (auto& strip : tracks)
    {
        auto area = space.removeFromLeft(width).reduced(8, 6);
        strip.name.setBounds(area.removeFromTop(34));
        strip.mute.setBounds(area.removeFromBottom(30));
        strip.pan.setBounds(area.removeFromBottom(58));
        area.reduce(6, 10);
        strip.meter = area.removeFromRight(12).withTrimmedBottom(25);
        strip.gain.setBounds(area);
    }
}

void MixerComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF1B2025));
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto bounds = tracks[i].meter;
        const float peak = sequencer.meter(static_cast<int>(i));
        g.setColour(juce::Colour(0xFF10161A));
        g.fillRoundedRectangle(bounds.toFloat(), 3.0f);
        const auto amount = static_cast<int>(std::sqrt(juce::jlimit(0.0f, 1.0f, peak)) * bounds.getHeight());
        g.setColour(juce::Colour(peak > 1.0f ? 0xFFF58B7C : 0xFF48C8B5));
        g.fillRect(bounds.withTop(bounds.getBottom() - amount));
    }
}

}
