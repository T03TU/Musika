// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PluginManager.h"

namespace musika::plugins
{

PluginManager::PluginManager()
{
    formatManager.addDefaultFormats();
}

void PluginManager::scanDirectory(const juce::File& directory)
{
    if (!directory.isDirectory())
        return;

    juce::FileSearchPath searchPath(directory.getFullPathName());

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        if (auto* format = formatManager.getFormat(i))
        {
            juce::PluginDirectoryScanner scanner(knownPlugins, *format, searchPath, true, juce::File());
            juce::String pluginBeingScanned;
            while (scanner.scanNextFile(true, pluginBeingScanned))
            {
            }
        }
    }
}

void PluginManager::scanDefaultWindowsVst3Paths()
{
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
        if (auto* format = formatManager.getFormat(i); format && format->getName() == "VST3")
        {
            const auto locations = format->getDefaultLocationsToSearch();
            for (int j = 0; j < locations.getNumPaths(); ++j)
                scanDirectory(locations[j]);
        }
}

std::vector<juce::PluginDescription> PluginManager::getInstruments() const
{
    std::vector<juce::PluginDescription> instruments;
    for (const auto& desc : knownPlugins.getTypes())
    {
        if (desc.isInstrument)
            instruments.push_back(desc);
    }
    return instruments;
}

std::vector<juce::PluginDescription> PluginManager::getEffects() const
{
    std::vector<juce::PluginDescription> effects;
    for (const auto& desc : knownPlugins.getTypes())
    {
        if (!desc.isInstrument)
            effects.push_back(desc);
    }
    return effects;
}

std::unique_ptr<juce::AudioPluginInstance> PluginManager::createPluginInstance(
    const juce::PluginDescription& description,
    double sampleRate,
    int blockSize,
    juce::String& errorMessage)
{
    return formatManager.createPluginInstance(description, sampleRate, blockSize, errorMessage);
}

bool PluginManager::saveKnownPlugins(const juce::File& xmlFile) const
{
    if (auto xml = knownPlugins.createXml())
    {
        xmlFile.getParentDirectory().createDirectory();
        return xml->writeTo(xmlFile);
    }
    return false;
}

bool PluginManager::loadKnownPlugins(const juce::File& xmlFile)
{
    if (!xmlFile.existsAsFile())
        return false;

    if (auto xml = juce::XmlDocument::parse(xmlFile))
    {
        knownPlugins.recreateFromXml(*xml);
        return true;
    }
    return false;
}

} // namespace musika::plugins
