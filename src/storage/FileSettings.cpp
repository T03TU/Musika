// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "FileSettings.h"
#include "UserDataLayout.h"
#include <algorithm>

namespace musika::storage
{

namespace
{
constexpr const char* rootTag = "fileSettings";
constexpr const char* toolTag = "tool";

juce::String autosaveToString(AutosaveMode mode)
{
    switch (mode)
    {
        case AutosaveMode::never:        return "never";
        case AutosaveMode::rarely:       return "rarely";
        case AutosaveMode::occasionally: return "occasionally";
        case AutosaveMode::regularly:    return "regularly";
        case AutosaveMode::frequently:   return "frequently";
    }
    return "occasionally";
}

AutosaveMode autosaveFromString(const juce::String& text, AutosaveMode fallback)
{
    for (auto mode : { AutosaveMode::never, AutosaveMode::rarely, AutosaveMode::occasionally,
                       AutosaveMode::regularly, AutosaveMode::frequently })
        if (text == autosaveToString(mode))
            return mode;
    return fallback;
}

juce::String locationToString(BackupLocation location)
{
    switch (location)
    {
        case BackupLocation::globalFolder:             return "globalFolder";
        case BackupLocation::projectFolderIfAvailable: return "projectFolderIfAvailable";
    }
    return "projectFolderIfAvailable";
}

BackupLocation locationFromString(const juce::String& text, BackupLocation fallback)
{
    for (auto location : { BackupLocation::globalFolder, BackupLocation::projectFolderIfAvailable })
        if (text == locationToString(location))
            return location;
    return fallback;
}

juce::String launchModeToString(ExternalLaunchMode mode)
{
    switch (mode)
    {
        case ExternalLaunchMode::withPath:  return "withPath";
        case ExternalLaunchMode::withFile:  return "withFile";
        case ExternalLaunchMode::atStartup: return "atStartup";
    }
    return "withFile";
}

ExternalLaunchMode launchModeFromString(const juce::String& text, ExternalLaunchMode fallback)
{
    for (auto mode : { ExternalLaunchMode::withPath, ExternalLaunchMode::withFile, ExternalLaunchMode::atStartup })
        if (text == launchModeToString(mode))
            return mode;
    return fallback;
}

bool isValid(AutosaveMode mode)
{
    return static_cast<uint8_t>(mode) <= static_cast<uint8_t>(AutosaveMode::frequently);
}

bool isValid(BackupLocation location)
{
    return static_cast<uint8_t>(location) <= static_cast<uint8_t>(BackupLocation::projectFolderIfAvailable);
}

bool isValid(ExternalLaunchMode mode)
{
    return static_cast<uint8_t>(mode) <= static_cast<uint8_t>(ExternalLaunchMode::atStartup);
}

juce::File fileFromPath(const juce::String& path)
{
    // juce::File asserts on relative paths; only accept absolute ones.
    const auto trimmed = path.trim();
    if (trimmed.isEmpty() || !juce::File::isAbsolutePath(trimmed))
        return {};
    return juce::File(trimmed);
}
} // namespace

juce::String ExternalToolSlot::displayName() const
{
    const auto trimmed = name.trim();
    if (trimmed.isNotEmpty())
        return trimmed;
    return isEmpty() ? juce::String() : executable.getFileNameWithoutExtension();
}

bool ExternalToolSlot::operator==(const ExternalToolSlot& other) const
{
    return executable == other.executable && name == other.name && mode == other.mode
        && defaultAudioEditor == other.defaultAudioEditor;
}

juce::File FileSettings::resolvedUserDataFolder() const
{
    return userDataFolder != juce::File() ? userDataFolder : UserDataLayout::defaultRoot();
}

void FileSettings::sanitise()
{
    if (!isValid(autosave))
        autosave = AutosaveMode::occasionally;
    if (!isValid(location))
        location = BackupLocation::projectFolderIfAvailable;
    maxBackups = std::clamp(maxBackups, minBackups, maxBackupsLimit);

    bool haveDefaultEditor = false;
    for (auto& tool : tools)
    {
        if (!isValid(tool.mode))
            tool.mode = ExternalLaunchMode::withFile;
        if (tool.defaultAudioEditor)
        {
            if (haveDefaultEditor || tool.isEmpty())
                tool.defaultAudioEditor = false;
            else
                haveDefaultEditor = true;
        }
    }
}

std::unique_ptr<juce::XmlElement> FileSettings::toXml() const
{
    auto copy = *this;
    copy.sanitise();

    auto xml = std::make_unique<juce::XmlElement>(rootTag);
    xml->setAttribute("autosave", autosaveToString(copy.autosave));
    xml->setAttribute("location", locationToString(copy.location));
    xml->setAttribute("maxBackups", copy.maxBackups);
    xml->setAttribute("userDataFolder", copy.userDataFolder.getFullPathName());

    for (std::size_t i = 0; i < copy.tools.size(); ++i)
    {
        const auto& tool = copy.tools[i];
        if (tool.isEmpty() && tool.name.isEmpty())
            continue;
        auto* child = xml->createNewChildElement(toolTag);
        child->setAttribute("index", static_cast<int>(i));
        child->setAttribute("executable", tool.executable.getFullPathName());
        child->setAttribute("name", tool.name);
        child->setAttribute("mode", launchModeToString(tool.mode));
        child->setAttribute("defaultAudioEditor", tool.defaultAudioEditor);
    }
    return xml;
}

FileSettings FileSettings::fromXml(const juce::XmlElement* xml)
{
    FileSettings settings;
    if (xml == nullptr || !xml->hasTagName(rootTag))
        return settings;

    settings.autosave = autosaveFromString(xml->getStringAttribute("autosave"), settings.autosave);
    settings.location = locationFromString(xml->getStringAttribute("location"), settings.location);

    const auto maxText = xml->getStringAttribute("maxBackups").trim();
    if (maxText.isNotEmpty() && maxText.containsOnly("-0123456789"))
    {
        const auto value = maxText.getLargeIntValue();
        settings.maxBackups = static_cast<int>(std::clamp<juce::int64>(value, minBackups, maxBackupsLimit));
    }

    settings.userDataFolder = fileFromPath(xml->getStringAttribute("userDataFolder"));

    for (const auto* child : xml->getChildWithTagNameIterator(toolTag))
    {
        const auto indexText = child->getStringAttribute("index").trim();
        if (indexText.isEmpty() || !indexText.containsOnly("0123456789") || indexText.length() > 3)
            continue;
        const int index = indexText.getIntValue();
        if (index < 0 || index >= maxTools)
            continue;

        ExternalToolSlot tool;
        tool.executable = fileFromPath(child->getStringAttribute("executable"));
        tool.name = child->getStringAttribute("name").substring(0, 200);
        tool.mode = launchModeFromString(child->getStringAttribute("mode"), tool.mode);
        tool.defaultAudioEditor = child->getBoolAttribute("defaultAudioEditor", false);
        settings.tools[static_cast<std::size_t>(index)] = tool;
    }

    settings.sanitise();
    return settings;
}

bool FileSettings::operator==(const FileSettings& other) const
{
    return autosave == other.autosave && location == other.location && maxBackups == other.maxBackups
        && userDataFolder == other.userDataFolder && tools == other.tools;
}

std::chrono::minutes autosaveInterval(AutosaveMode mode)
{
    switch (mode)
    {
        case AutosaveMode::never:        return std::chrono::minutes(10);
        case AutosaveMode::rarely:       return std::chrono::minutes(15);
        case AutosaveMode::occasionally: return std::chrono::minutes(10);
        case AutosaveMode::regularly:    return std::chrono::minutes(5);
        case AutosaveMode::frequently:   return std::chrono::minutes(5);
    }
    return std::chrono::minutes(10);
}

juce::String autosaveModeLabel(AutosaveMode mode)
{
    switch (mode)
    {
        case AutosaveMode::never:        return "Never (just remind every 10 min)";
        case AutosaveMode::rarely:       return "Rarely (every 15 minutes)";
        case AutosaveMode::occasionally: return "Occasionally (every 10 minutes)";
        case AutosaveMode::regularly:    return "Regularly (every 5 minutes)";
        case AutosaveMode::frequently:   return "Frequently (every 5 minutes & before risky operations)";
    }
    return {};
}

juce::String backupLocationLabel(BackupLocation location)
{
    switch (location)
    {
        case BackupLocation::globalFolder:             return "Always save to the global folder";
        case BackupLocation::projectFolderIfAvailable: return "Save to the project data folder if there is one";
    }
    return {};
}

} // namespace musika::storage
