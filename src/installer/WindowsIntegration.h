// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "InstallerTypes.h"
#include <cstdint>
#include <vector>

namespace musika::installer
{

struct InstalledState
{
    bool installed = false;
    juce::String version;
    juce::File installDir;
    juce::File userDataDir;
    bool isLegacyNsis = false;
    bool hasManifest = false;
    bool exeExists = false;
    bool maintenanceExeExists = false;
    std::int64_t estimatedBytes = 0;

    SemVer parsedVersion() const { return SemVer::parse(version); }
};

namespace WindowsIntegration
{
    // Standard Musika directories
    juce::File defaultInstallDir();       // %LOCALAPPDATA%\Programs\Musika
    juce::File defaultUserDataDir();      // %USERPROFILE%\Documents\Musika
    juce::File appDataSettingsDir();      // %APPDATA%\Musika
    juce::File startMenuShortcutPath();   // %APPDATA%\Microsoft\Windows\Start Menu\Programs\Musika.lnk
    juce::File maintenanceShortcutPath(); // %APPDATA%\Microsoft\Windows\Start Menu\Programs\Musika Maintenance.lnk
    juce::File desktopShortcutPath();     // %USERPROFILE%\Desktop\Musika.lnk

    // System inspection
    InstalledState detectInstalledState();
    std::int64_t availableDiskBytes(const juce::File& path);
    bool isCloudSyncedPath(const juce::File& path);
    bool hasWritePermission(const juce::File& directory);
    std::int64_t directorySizeBytes(const juce::File& directory);

    // Running-process and file-lock checks
    bool isMusikaRunning(std::vector<unsigned long>* pids = nullptr);
    bool isFileLocked(const juce::File& file);

    // Uninstall registry key (HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Musika)
    Result writeUninstallRegistry(const juce::File& installDir,
                                  const juce::File& userDataDir,
                                  const juce::String& version,
                                  std::int64_t estimatedBytes = 0);
    Result removeUninstallRegistry();

    // .musika file association (matches src/ProjectFileAssociation.cpp)
    Result registerFileAssociation(const juce::File& musikaExe);
    Result unregisterFileAssociation(const juce::File& musikaExe);

    // Shell shortcuts (.lnk via COM IShellLinkW / IPersistFile)
    Result createShortcut(const juce::File& linkPath,
                          const juce::File& targetPath,
                          const juce::String& args = {},
                          const juce::String& description = {},
                          const juce::File& iconPath = {});
    Result removeShortcut(const juce::File& linkPath);

    // Process launching & self-copy maintenance lifecycle
    bool launchExecutable(const juce::File& exe, const juce::String& args = {});
    bool spawnSelfCopyForMaintenance(const CliOptions& opts);
    void scheduleDeleteSelfOnExit(const juce::File& tempExe);
    void cleanupStaleTempCopies();
    bool openUrlInBrowser(const juce::String& url);
    bool openFileInShell(const juce::File& path);

    // Clears browser_state.json and plugins.xml ONLY; never touches workspace.xml or user projects.
    Result clearBrowserAndPluginCaches(juce::StringArray* removedFilesOut = nullptr);

    // Creates standard user data subdirectories (Audio/Recorded, Audio/Rendered, Projects/Backup, etc.).
    Result provisionUserDataFolders(const juce::File& userDataDir);
} // namespace WindowsIntegration

} // namespace musika::installer
