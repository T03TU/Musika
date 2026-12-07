#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Sequencer.h"

namespace musika::ui
{
class MixerComponent : public juce::Component
{
public:
    MixerComponent(engine::Project& state, engine::Sequencer& source);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();
    int contentWidth() const { return 20 + static_cast<int>(project.buses.size()) * stripWidth; }
    std::function<void(bool commit)> onEdit;
    std::function<void(int, juce::Component&)> onEffects;
    std::function<void(const juce::String&)> onStatus;

private:
    static constexpr int stripWidth = 136;
    struct Strip
    {
        juce::Label name;
        juce::Slider gain, pan;
        juce::ToggleButton mute { "Mute" };
        juce::TextButton sends { "Sends" };
        juce::TextButton effects { "Effects" };
        juce::Rectangle<int> card, meter;
        bool dragging {}, changed {};
    };

    void addStrip(std::size_t index);
    void showSends(int source);
    void editSend(int source, int destination);
    engine::Project& project;
    engine::Sequencer& sequencer;
    std::vector<std::unique_ptr<Strip>> tracks;
};
}
