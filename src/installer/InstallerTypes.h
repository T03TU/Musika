// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <compare>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#ifndef MUSIKA_VERSION
 #define MUSIKA_VERSION "0.9.0"
#endif

namespace musika::installer
{

// ── Repository & application constants ───────────────────────────────────────
inline constexpr const char* kGitHubOwner       = "T03TU";
inline constexpr const char* kGitHubRepo        = "Musika";
inline constexpr const char* kGitHubUrl         = "https://github.com/T03TU/Musika";
inline constexpr const char* kGitHubApiBase     = "https://api.github.com/repos/T03TU/Musika";
inline constexpr const char* kUserGuideUrl      = "https://github.com/T03TU/Musika/blob/main/docs/USER_GUIDE.md";
inline constexpr const char* kAppName           = "Musika";
inline constexpr const char* kSetupAppName      = "Musika Studio Setup";
inline constexpr const char* kPublisher         = "MusikaAudio";
inline constexpr const char* kProjectExtension  = ".musika";
inline constexpr const char* kProgId            = "Musika.Project";
inline constexpr const char* kUninstallRegKey   = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Musika";
inline constexpr const char* kCurrentVersion    = MUSIKA_VERSION;
inline constexpr const char* kMusikaExeName     = "Musika.exe";
inline constexpr const char* kMaintenanceExeName = "MusikaMaintenance.exe";
inline constexpr const char* kManifestFileName  = "manifest.json";
inline constexpr const char* kLegacyUninstallExeName = "Uninstall.exe";

// ── Semantic Versioning ──────────────────────────────────────────────────────
struct SemVer
{
    int major = 0;
    int minor = 0;
    int patch = 0;
    juce::String prerelease; // empty for stable release

    static SemVer parse(const juce::String& text);
    bool isValid() const noexcept { return major > 0 || minor > 0 || patch > 0 || prerelease.isNotEmpty(); }
    juce::String toString() const;

    static int compare(const SemVer& a, const SemVer& b) noexcept;

    bool operator==(const SemVer& other) const noexcept { return compare(*this, other) == 0; }
    std::strong_ordering operator<=>(const SemVer& other) const noexcept
    {
        const int c = compare(*this, other);
        if (c < 0) return std::strong_ordering::less;
        if (c > 0) return std::strong_ordering::greater;
        return std::strong_ordering::equal;
    }
};

// ── Setup modes & CLI options ────────────────────────────────────────────────
enum class SetupMode
{
    hub,
    install,
    update,
    repair,
    uninstall
};

juce::String setupModeToString(SetupMode mode);
SetupMode parseSetupMode(const juce::String& text);

struct CliOptions
{
    SetupMode mode = SetupMode::hub;
    bool silent = false;
    bool noLaunch = false;
    bool deleteSelf = false;
    bool modeExplicit = false;
    juce::File installDir;
    juce::File userDataDir;
    juce::File targetDir;

    static CliOptions parseCommandLine(const juce::String& commandLine);
    juce::String toCommandLineArgs() const;
};

// ── Components & operation options ───────────────────────────────────────────
enum class ComponentId
{
    core,
    demos,
    desktopShortcut,
    fileAssoc
};

struct ComponentInfo
{
    ComponentId id = ComponentId::core;
    juce::String name;
    juce::String description;
    std::int64_t estimatedBytes = 0;
    bool required = false;
    bool defaultSelected = true;
};

std::vector<ComponentInfo> defaultComponents();

struct InstallOptions
{
    juce::File installDir;
    juce::File userDataDir;
    bool installDemos = true;
    bool createDesktopShortcut = true;
    bool associateMusikaFiles = true;
    bool launchAfter = false;
    juce::File payloadSourceExe; // defaults to current executable when empty
};

struct UpdateOptions
{
    juce::File installDir;
    juce::File userDataDir;
    bool createBackup = true;
    bool associateMusikaFiles = true;
    bool launchAfter = false;
    juce::String targetTag;          // optional; empty => latest release
    juce::File localPayloadZip;      // optional offline/test override
    juce::String expectedSha256;     // optional override paired with localPayloadZip
};

struct RepairOptions
{
    juce::File installDir;
    juce::File userDataDir;
    bool restoreCoreBinaries = true;
    bool reregisterAssociationsAndShortcuts = true;
    bool rebuildCaches = true;
    bool restoreDemos = true;
    juce::String targetVersion;      // optional; empty => detected installed version or kCurrentVersion
    juce::File localPayloadZip;      // optional offline/test override
    juce::File localManifestFile;    // optional offline/test override
    juce::File embeddedFallbackExe;  // optional; defaults to current executable
};

struct UninstallOptions
{
    juce::File installDir;
    juce::File userDataDir;
    bool keepUserData = true;        // safety default: never delete projects/audio/presets
    bool removePreferences = false;  // %APPDATA%\Musika
    bool removeShortcuts = true;
    bool removeFileAssociations = true;
};

// ── Progress, logging, diagnostics & callbacks ───────────────────────────────
enum class LogLevel
{
    info,
    ok,
    warn,
    error
};

enum class FileLockChoice
{
    retry,
    skip,
    cancel
};

struct ProgressEvent
{
    double pct = 0.0;            // 0.0 .. 100.0
    int stageIndex = 0;          // 0-based active stage
    int stageCount = 1;
    juce::String stageLabel;
    juce::String currentFile;
    double elapsedSec = 0.0;
    double etaSec = -1.0;        // < 0 when unknown
    std::int64_t bytesDone = 0;
    std::int64_t bytesTotal = 0;
};

struct DiagnosticEntry
{
    juce::String relativePath;
    juce::String issue;
    juce::String status;         // e.g. "OK", "Queued", "Restored", "Rebuilt", "Re-registered", "Skipped", "Failed"
    bool repaired = false;
};

struct Callbacks
{
    std::function<void(const ProgressEvent&)> onProgress;
    std::function<void(LogLevel, const juce::String&)> onLog;
    std::function<void(const DiagnosticEntry&)> onDiagnostic;
    std::function<FileLockChoice(const juce::File& lockedFile, const juce::String& reason)> onFileLock;
    std::function<bool()> shouldCancel;
    std::function<bool()> isPaused;

    void emitLog(LogLevel level, const juce::String& message) const
    {
        if (onLog)
            onLog(level, message);
    }

    void emitProgress(const ProgressEvent& evt) const
    {
        if (onProgress)
            onProgress(evt);
    }

    void emitDiagnostic(const DiagnosticEntry& entry) const
    {
        if (onDiagnostic)
            onDiagnostic(entry);
    }

    bool cancelled() const
    {
        return shouldCancel && shouldCancel();
    }

    void waitWhilePaused() const
    {
        while (isPaused && isPaused())
        {
            if (cancelled())
                return;
            juce::Thread::sleep(50);
        }
    }
};

struct Result
{
    bool ok = false;
    bool cancelled = false;
    juce::String errorMessage;

    static Result success() { return { true, false, {} }; }
    static Result cancel(const juce::String& msg = "Operation cancelled by user.") { return { false, true, msg }; }
    static Result fail(const juce::String& msg) { return { false, false, msg }; }

    explicit operator bool() const noexcept { return ok; }
};

struct InstallSummary
{
    Result result;
    juce::File installDir;
    juce::File userDataDir;
    juce::File backupDir;
    juce::String installedVersion;
    juce::String sourceLabel; // e.g. "Embedded Payload", "GitHub Release v0.9.0"
    std::int64_t bytesWritten = 0;
    std::int64_t bytesFreed = 0;
    int filesProcessed = 0;
    int filesScanned = 0;
    int issuesFixed = 0;
    int skippedFiles = 0;
    bool usedOfflineFallback = false;
};

// ── Path safety helper (shared by zip extraction & uninstall) ────────────────
bool isPathWithinDirectory(const juce::File& candidate, const juce::File& directory);

} // namespace musika::installer
