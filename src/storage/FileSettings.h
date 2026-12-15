// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <chrono>
#include <cstdint>
#include <memory>

namespace musika::storage
{

enum class AutosaveMode : uint8_t
{
    never,
    rarely,
    occasionally,
    regularly,
    frequently
};

enum class BackupLocation : uint8_t
{
    globalFolder,
    projectFolderIfAvailable
};

enum class ExternalLaunchMode : uint8_t
{
    withPath,
    withFile,
    atStartup
};

struct ExternalToolSlot
{
    juce::File executable;
    juce::String name;                                  // menu label; falls back to the executable name
    ExternalLaunchMode mode { ExternalLaunchMode::withFile };
    bool defaultAudioEditor {};                         // at most one slot is true after sanitise()

    bool isEmpty() const { return executable == juce::File(); }
    juce::String displayName() const;
    bool operator==(const ExternalToolSlot& other) const;
    bool operator!=(const ExternalToolSlot& other) const { return !(*this == other); }
};

/**
 * Settings → File state persisted as a <fileSettings> child of workspace.xml.
 * Plain value type; sanitise() makes any instance valid.
 */
struct FileSettings
{
    static constexpr int minBackups = 1;
    static constexpr int maxBackupsLimit = 999;
    static constexpr int defaultMaxBackups = 100;
    static constexpr int maxTools = 10;
    static constexpr int maxSearchFolders = 30;

    AutosaveMode autosave { AutosaveMode::occasionally };
    BackupLocation location { BackupLocation::projectFolderIfAvailable };
    int maxBackups { defaultMaxBackups };
    juce::File userDataFolder;                          // empty = default (Documents\Musika)
    std::array<ExternalToolSlot, maxTools> tools {};

    /** userDataFolder when set, otherwise UserDataLayout::defaultRoot(). */
    juce::File resolvedUserDataFolder() const;

    /** Clamps maxBackups, maps invalid enum values to defaults, keeps only the first default editor. */
    void sanitise();

    std::unique_ptr<juce::XmlElement> toXml() const;

    /** Null, wrongly-tagged or malformed input yields defaults; never throws. Result is sanitised. */
    static FileSettings fromXml(const juce::XmlElement* xml);

    bool operator==(const FileSettings& other) const;
    bool operator!=(const FileSettings& other) const { return !(*this == other); }
};

/** never → 10 (reminder), rarely → 15, occasionally → 10, regularly → 5, frequently → 5. */
std::chrono::minutes autosaveInterval(AutosaveMode mode);

juce::String autosaveModeLabel(AutosaveMode mode);
juce::String backupLocationLabel(BackupLocation location);

} // namespace musika::storage
