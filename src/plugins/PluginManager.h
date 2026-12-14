// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <memory>
#include <vector>

namespace musika::plugins
{

/**
 * Manages VST3 plugin discovery, KnownPluginList persistence,
 * instrument vs. effect filtering, and plugin instantiation.
 */
class PluginManager
{
public:
    PluginManager();

    void scanDirectory(const juce::File& directory);
    void scanDefaultWindowsVst3Paths();

    juce::KnownPluginList& getKnownPlugins() noexcept { return knownPlugins; }
    const juce::KnownPluginList& getKnownPlugins() const noexcept { return knownPlugins; }

    std::vector<juce::PluginDescription> getInstruments() const;
    std::vector<juce::PluginDescription> getEffects() const;

    std::unique_ptr<juce::AudioPluginInstance> createPluginInstance(
        const juce::PluginDescription& description,
        double sampleRate,
        int blockSize,
        juce::String& errorMessage);

    bool saveKnownPlugins(const juce::File& xmlFile) const;
    bool loadKnownPlugins(const juce::File& xmlFile);

private:
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
};

} // namespace musika::plugins
