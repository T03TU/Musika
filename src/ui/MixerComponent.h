#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Sequencer.h"

namespace musika::ui
{
class MixerComponent : public juce::Component
{
public:
    MixerComponent(engine::Project& state, engine::Sequencer& source);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void refresh();
    std::function<void()> onEdit;

private:
    struct Strip
    {
        juce::Label name;
        juce::Slider gain;
        juce::Slider pan;
        juce::ToggleButton mute { "Mute" };
        juce::Rectangle<int> meter;
    };

    engine::Project& project;
    engine::Sequencer& sequencer;
    std::array<Strip, engine::busCount> tracks;
};
}
