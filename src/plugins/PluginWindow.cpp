// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PluginWindow.h"

namespace musika::plugins
{

PluginWindow::PluginWindow(juce::AudioPluginInstance& pluginInstance)
    : DocumentWindow(pluginInstance.getName(),
                     juce::Colour(0xFF1E1F24),
                     DocumentWindow::minimiseButton | DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);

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
}

void PluginWindow::closeButtonPressed()
{
    setVisible(false);
}

} // namespace musika::plugins
