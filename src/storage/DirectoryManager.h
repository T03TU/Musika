// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "NfoSidecar.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace musika::storage
{

enum class DirectoryCategory
{
    Samples,
    Projects,
    Plugins,
    Presets
};

struct ManagedDirectory
{
    juce::String name;
    juce::File path;
    DirectoryCategory category { DirectoryCategory::Samples };
};

struct IndexedSample
{
    juce::String fileName;
    juce::File file;
    juce::String extension;
    int64_t sizeBytes { 0 };
};

enum class DirectoryItemKind
{
    Folder,
    AudioSample,
    ProjectFile,
    PresetFile
};

struct DirectoryTreeEntry
{
    juce::String name;
    juce::File file;
    DirectoryCategory category { DirectoryCategory::Samples };
    DirectoryItemKind kind { DirectoryItemKind::Folder };
    int64_t sizeBytes { 0 };
    juce::Time modifiedTime;
    NfoMetadata sidecar;
    juce::StringArray inferredTags;
    std::vector<DirectoryTreeEntry> children;
};

/**
 * Manages user-configured directories (Samples, Projects, VST3 Plugins, Presets),
 * indexes supported audio/project/preset files into flat and hierarchical structures,
 * and supports fast search filtering & JSON config persistence.
 */
class DirectoryManager
{
public:
    static constexpr std::size_t maxDirectories = 30;

    DirectoryManager() = default;

    bool addDirectory(const juce::File& path, DirectoryCategory category, const juce::String& displayName = {});
    bool removeDirectory(const juce::File& path);
    void setDirectories(std::vector<ManagedDirectory> next);
    const std::vector<ManagedDirectory>& getDirectories() const noexcept { return directories; }

    /** Scans all Samples directories and rebuilds the indexed sample list. */
    void rescanSamples();

    /** Scans all managed directories into hierarchical VFS trees and refreshes indexedSamples. */
    void rescanAll();

    const std::vector<IndexedSample>& getAllSamples() const noexcept { return indexedSamples; }
    std::vector<IndexedSample> searchSamples(const juce::String& query) const;

    const std::vector<DirectoryTreeEntry>& getDirectoryTrees() const noexcept { return directoryTrees; }

    bool saveConfig(const juce::File& configFile) const;
    bool loadConfig(const juce::File& configFile);

    static bool isSupportedAudioFile(const juce::File& file);
    static bool isSupportedProjectFile(const juce::File& file);
    static bool isSupportedPresetFile(const juce::File& file);
    static juce::File recordedAudioFolder(const juce::File& projectFile, const juce::File& userDataRoot = {});

private:
    std::vector<ManagedDirectory> directories;
    std::vector<IndexedSample> indexedSamples;
    std::vector<DirectoryTreeEntry> directoryTrees;
};

} // namespace musika::storage
