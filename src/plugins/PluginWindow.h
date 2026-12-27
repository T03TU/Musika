// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace musika::plugins
{

/**
 * Floating window hosting a VST3 plugin's native AudioProcessorEditor.
 */
class PluginWindow : public juce::DocumentWindow
{
public:
    explicit PluginWindow(juce::AudioPluginInstance& pluginInstance,
                          juce::LookAndFeel* lookAndFeel = nullptr,
                          bool useNativeTitleBar = false);
    ~PluginWindow() override;

    void closeButtonPressed() override;
};

} // namespace musika::plugins
