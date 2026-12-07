#pragma once

#include "../engine/EffectParameters.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace musika::ui
{
class EffectEditor final : public juce::Component, private juce::Timer
{
public:
    struct State
    {
        std::optional<engine::EffectParameters> parameters;
        float amount {}, mix {}, reduction {};
        bool bypass {};
        double rate { 44100.0 }, bpm { 120.0 };
    };

    EffectEditor(engine::ProcessorKind, const juce::String& name, const juce::String& channel, State);
    ~EffectEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void finishGesture();
    bool isEditing() const noexcept { return dragging; }
    std::function<std::optional<State>()> readState;
    std::function<void(const State&, bool commit)> onEdit;

private:
    class Display;
    struct Control
    {
        juce::Label label;
        juce::Slider knob;
        juce::ComboBox choices;
    };

    void timerCallback() override;
    void updateControls();
    void setParameters(engine::EffectParameters);
    void editParameter(std::size_t index, float value);
    void beginGesture();
    void emitEdit();
    void configureKnob(juce::Slider&, const engine::EffectParameter&);

    engine::ProcessorKind kind;
    State state;
    engine::EffectParameters values;
    juce::Label title, channelLabel;
    juce::TextButton bypass { "Bypass" };
    std::vector<std::unique_ptr<Control>> controls;
    Control mix;
    std::unique_ptr<Display> display;
    bool dragging {}, changed {};
};

class EffectWindow final : public juce::DocumentWindow
{
public:
    EffectWindow(const juce::String&, std::unique_ptr<EffectEditor>, juce::Component& anchor, juce::LookAndFeel&);
    ~EffectWindow() override;
    void closeButtonPressed() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isEditing();
    std::function<bool(const juce::KeyPress&)> onShortcut;
};
}
