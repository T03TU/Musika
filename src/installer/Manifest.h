// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "InstallerTypes.h"
#include <cstdint>
#include <optional>
#include <vector>

namespace musika::installer
{

struct ManifestFileEntry
{
    juce::String path;       // forward-slash relative path inside installDir
    juce::String component;  // "core" or "demos"
    std::int64_t size = 0;
    juce::String sha256;     // lowercase 64-char hex
};

struct Manifest
{
    juce::String version;
    juce::String platform = "windows-x64";
    juce::String generatedUtc;
    std::vector<ManifestFileEntry> files;

    static std::optional<Manifest> parseJson(const juce::String& jsonText, juce::String* errorOut = nullptr);
    juce::String toJson() const;

    static std::optional<Manifest> loadFromFile(const juce::File& file, juce::String* errorOut = nullptr);
    Result saveToFile(const juce::File& file) const;

    std::int64_t totalSizeBytes(const juce::String& componentFilter = {}) const noexcept;
    const ManifestFileEntry* findEntry(const juce::String& relativePath) const noexcept;
};

enum class RepairFinding
{
    ok,
    missing,
    corrupted,
    outdated,
    obsolete
};

juce::String repairFindingToString(RepairFinding finding);

struct RepairDiffItem
{
    juce::String relativePath;
    juce::String component;
    RepairFinding finding = RepairFinding::ok;
    juce::String expectedSha256;
    juce::String actualSha256;
    std::int64_t expectedSize = 0;
};

// Diffs installDir against target manifest.
// Marks files as obsolete ONLY when present in `installed` manifest (not in `target`)
// AND strictly within installDir (never user data!).
std::vector<RepairDiffItem> diffInstallation(const juce::File& installDir,
                                             const Manifest& target,
                                             const std::optional<Manifest>& installed = std::nullopt,
                                             const Callbacks& callbacks = {},
                                             bool includeDemos = true);

} // namespace musika::installer
