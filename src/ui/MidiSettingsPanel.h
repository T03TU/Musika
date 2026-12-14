// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/LiveMidi.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace musika::ui
{
class MidiSettingsPanel final : public juce::Component, private juce::Timer
{
public:
    MidiSettingsPanel(engine::LiveMidi&, std::function<void()> onChange);
    ~MidiSettingsPanel() override;
    void resized() override;
    void visibilityChanged() override;

private:
    struct InputRow;
    void timerCallback() override;
    void scan();
    void refresh();

    engine::LiveMidi& midi;
    std::function<void()> changed;
    juce::Label heading { {}, "MIDI inputs" }, summary, tip, windowsProblems;
    juce::TextButton rescan { "Rescan" }, deviceManager { "Device Manager" };
    juce::Viewport list;
    juce::Component rows;
    std::vector<std::unique_ptr<InputRow>> inputs;
};
}
