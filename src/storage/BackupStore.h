// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "FileSettings.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace musika::storage
{

/**
 * Stateless backup file operations: directory resolution, naming, atomic writes, FIFO pruning, listing.
 *
 * Backup names follow exactly:
 *   "<Name> (autosaved at HH-MM-SS).musika"
 *   "<Name> (overwritten at HH-MM-SS).musika"
 * optionally with a collision suffix " (N)" before ".musika". Pruning and listing only ever
 * consider regular (non-symlink) files in the given directory whose names match this pattern.
 */
struct BackupStore
{
    static constexpr const char* backupFolderName = "Backup";
    static constexpr const char* extension = ".musika";

    /** projectFolderIfAvailable && saved project with an existing folder → <projectDir>/Backup,
        otherwise <resolvedUserDataFolder>/Projects/Backup. */
    static juce::File resolveDirectory(const FileSettings& settings, const juce::File& projectFile);

    /** Legal file-name form of a project name; "Untitled" when empty. */
    static juce::String sanitiseProjectName(const juce::String& projectName);

    /** Project name used for backups of projectFile ("Untitled" for an unsaved project). */
    static juce::String projectNameFor(const juce::File& projectFile);

    /** "<Name> (autosaved at HH-MM-SS).musika" or "<Name> (overwritten at HH-MM-SS).musika" (local time). */
    static juce::String fileName(const juce::String& projectName, juce::Time time, bool manualOverwrite);

    /** Creates dir, writes bytes to "<target>.tmp", then renames onto the target. If the target name exists,
        " (2)", " (3)", … is inserted before the extension. writtenFile (optional) receives the final file. */
    static juce::Result write(const juce::File& dir, const juce::String& fileName, const juce::MemoryBlock& bytes,
                              juce::File* writtenFile = nullptr);

    /** Deletes the oldest backup-pattern files (modification time, then name) so that at most maxBackups
        remain in dir. Never touches other files, directories or symlinks. Returns the number deleted. */
    static int prune(const juce::File& dir, int maxBackups);

    /** Backup-pattern files in dir, newest first; filtered to one project when projectName is non-empty. */
    static std::vector<juce::File> list(const juce::File& dir, const juce::String& projectName = {});

    /** Newest backup of projectFile in its resolved backup directory. */
    static std::optional<juce::File> latestFor(const FileSettings& settings, const juce::File& projectFile);

    static bool isBackupFileName(const juce::String& fileName);

    /** "<Name>" part of a backup file name, or empty when fileName is not a backup name. */
    static juce::String projectNameFromBackup(const juce::String& fileName);
};

} // namespace musika::storage
