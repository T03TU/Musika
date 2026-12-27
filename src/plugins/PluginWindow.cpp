// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PluginWindow.h"

namespace musika::plugins
{

PluginWindow::PluginWindow(juce::AudioPluginInstance& pluginInstance,
                           juce::LookAndFeel* lookAndFeel,
                           bool useNativeTitleBar)
    : DocumentWindow(pluginInstance.getName(),
                     (lookAndFeel != nullptr ? *lookAndFeel : juce::LookAndFeel::getDefaultLookAndFeel())
                         .findColour(juce::ResizableWindow::backgroundColourId),
                     DocumentWindow::minimiseButton | DocumentWindow::closeButton)
{
    if (lookAndFeel != nullptr)
        setLookAndFeel(lookAndFeel);

    setUsingNativeTitleBar(useNativeTitleBar);

    if (auto* editor = pluginInstance.createEditorIfNeeded())
    {
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
    }
    else
    {
        setContentOwned(new juce::GenericAudioProcessorEditor(pluginInstance), true);
        setResizable(true, false);
    }

    centreWithSize(getWidth(), getHeight());
    setVisible(true);
}

PluginWindow::~PluginWindow()
{
    clearContentComponent();
    setLookAndFeel(nullptr);
}

void PluginWindow::closeButtonPressed()
{
    setVisible(false);
}

} // namespace musika::plugins
