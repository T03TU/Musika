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
    explicit PluginWindow(juce::AudioPluginInstance& pluginInstance);
    ~PluginWindow() override;

    void closeButtonPressed() override;
};

} // namespace musika::plugins
