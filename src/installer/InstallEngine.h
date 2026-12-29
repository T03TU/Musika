// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "GitHubUpdater.h"
#include "InstallerTypes.h"
#include "Manifest.h"
#include "WindowsIntegration.h"
#include <functional>
#include <memory>
#include <vector>

namespace musika::installer
{

struct PreFlightCheckItem
{
    juce::String name;
    juce::String detail;
    bool passed = false;
    bool warning = false;
};

struct PreFlightReport
{
    bool allPassed = false;
    std::vector<PreFlightCheckItem> checks;
};

class InstallEngine
{
public:
    explicit InstallEngine(std::shared_ptr<HttpClient> httpClient = nullptr);

    // Fresh install (or reinstall) from embedded payload.
    InstallSummary runInstall(const InstallOptions& options, const Callbacks& callbacks = {});

    // Update existing installation from GitHub releases/latest (or localPayloadZip override).
    InstallSummary runUpdate(const UpdateOptions& options, const Callbacks& callbacks = {});

    // Two-phase integrity scan + repair from GitHub release tag (or offline embedded fallback).
    InstallSummary runRepair(const RepairOptions& options, const Callbacks& callbacks = {});

    // Safe removal: keepUserData defaults to true and strictly forbids deleting anything under userDataDir.
    InstallSummary runUninstall(const UninstallOptions& options, const Callbacks& callbacks = {});

    // Pre-flight system checks (running Musika.exe, disk space, write permissions, installed state).
    PreFlightReport runPreFlightChecks(const juce::File& installDir,
                                       std::int64_t requiredBytes = 0) const;

    // Backs up %APPDATA%\Musika\{workspace.xml,config.json,plugins.xml,browser_state.json}
    // into <userDataDir>/Projects/Backup/Installer-<version>-<timestamp>/.
    Result createSettingsBackup(const juce::File& userDataDir,
                                const juce::String& version,
                                juce::File& outBackupDir) const;

    // Computes the exact list of files/directories an uninstall would delete (testable safety check).
    static std::vector<juce::File> planUninstallTargets(const UninstallOptions& options);

    // Atomically swaps files from stagingDir into installDir using .musika-tmp + .musika-rollback.
    // failAfterCount > 0 simulates a mid-install write failure for rollback unit tests.
    static Result applyAtomicFileSwap(const juce::File& stagingDir,
                                      const juce::File& installDir,
                                      const std::vector<juce::String>& relativePaths,
                                      const Callbacks& callbacks = {},
                                      int failAfterCount = -1);

    // Headless CLI runner for --silent / /S. Returns 0 on success, 1 on failure/cancellation.
    static int runSilent(const CliOptions& opts);

    // Helper: returns formatted size string (e.g. "124.5 MB", "48.2 GB").
    static juce::String formatBytes(std::int64_t bytes);

private:
    Result copyFileWithRetry(const juce::File& src,
                             const juce::File& dst,
                             const Callbacks& callbacks) const;
    Result deleteFileWithRetry(const juce::File& file,
                               const Callbacks& callbacks) const;

    std::shared_ptr<HttpClient> httpClient_;
    GitHubUpdater updater_;
};

} // namespace musika::installer
