// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "InstallEngine.h"
#include "PayloadArchive.h"
#include <algorithm>
#include <set>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace musika::installer
{

namespace
{
juce::File makeTempWorkDir(const juce::String& prefix)
{
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto stamp = juce::String::toHexString(juce::Random::getSystemRandom().nextInt64());
    auto dir = base.getChildFile(prefix + "-" + stamp);
    dir.createDirectory();
    return dir;
}

bool isSafeDeletionRoot(const juce::File& dir)
{
    if (dir == juce::File())
        return false;
    auto path = dir.getFullPathName().replaceCharacter('\\', '/');
    while (path.length() > 1 && path.endsWithChar('/'))
        path = path.dropLastCharacters(1);

    // Refuse drive roots (C:, C:/) or POSIX root (/)
    if (path.isEmpty() || path == "/" || (path.length() == 2 && path[1] == ':'))
        return false;

    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if (docs != juce::File() && dir == docs)
        return false;
    if (home != juce::File() && dir == home)
        return false;

    return true;
}

bool isDemoEntry(const juce::String& relPath)
{
    const auto norm = PayloadArchive::normalizeRelativePath(relPath).toLowerCase();
    return norm.startsWith("demos/");
}

void removeEmptyParentDirs(const juce::File& startDir, const juce::File& stopAtInclusive)
{
    juce::File cur = startDir;
    while (cur != juce::File() && isPathWithinDirectory(cur, stopAtInclusive))
    {
        if (cur.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
            cur.deleteRecursively();
        else
            break;
        if (cur == stopAtInclusive)
            break;
        const auto parent = cur.getParentDirectory();
        if (parent == cur)
            break;
        cur = parent;
    }
}

std::vector<juce::String> collectRelativeFiles(const juce::File& root)
{
    std::vector<juce::String> files;
    if (!root.isDirectory())
        return files;

    for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", juce::File::findFiles))
    {
        const auto rel = PayloadArchive::normalizeRelativePath(entry.getFile().getRelativePathFrom(root));
        if (PayloadArchive::isSafeRelativePath(rel))
            files.push_back(rel);
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::optional<Manifest> loadManifestFromZip(const juce::File& zipFile)
{
    juce::ZipFile zip(zipFile);
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry(i);
        if (entry == nullptr)
            continue;
        const auto norm = PayloadArchive::normalizeRelativePath(entry->filename);
        if (norm.equalsIgnoreCase(kManifestFileName))
        {
            std::unique_ptr<juce::InputStream> stream(zip.createStreamForEntry(i));
            if (stream != nullptr)
                return Manifest::parseJson(stream->readEntireStreamAsString());
        }
    }
    return std::nullopt;
}
} // namespace

InstallEngine::InstallEngine(std::shared_ptr<HttpClient> httpClient)
    : httpClient_(httpClient ? std::move(httpClient) : std::make_shared<WinHttpClient>())
    , updater_(httpClient_)
{
}

juce::String InstallEngine::formatBytes(std::int64_t bytes)
{
    if (bytes < 0)
        return "Unknown";
    if (bytes < 1024)
        return juce::String(bytes) + " B";
    const double kb = static_cast<double>(bytes) / 1024.0;
    if (kb < 1024.0)
        return juce::String(kb, 1) + " KB";
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return juce::String(mb, 1) + " MB";
    const double gb = mb / 1024.0;
    return juce::String(gb, 2) + " GB";
}

PreFlightReport InstallEngine::runPreFlightChecks(const juce::File& installDir,
                                                  std::int64_t requiredBytes) const
{
    PreFlightReport report;
    report.allPassed = true;

    // 1. Check Musika.exe running
    {
        std::vector<unsigned long> pids;
        const bool running = WindowsIntegration::isMusikaRunning(&pids);
        PreFlightCheckItem item;
        item.name = "Musika process check";
        item.passed = !running;
        item.detail = running
            ? ("Musika.exe is currently running (PID " + juce::String(static_cast<unsigned int>(pids.front())) + "). Close Musika before continuing.")
            : "No running Musika.exe instances detected.";
        if (!item.passed)
            report.allPassed = false;
        report.checks.push_back(std::move(item));
    }

    // 2. Check available disk space
    {
        const auto freeBytes = WindowsIntegration::availableDiskBytes(installDir);
        const std::int64_t needed = requiredBytes > 0 ? requiredBytes : (120LL * 1024 * 1024);
        PreFlightCheckItem item;
        item.name = "Available disk space";
        item.passed = (freeBytes < 0) || (freeBytes >= needed);
        item.warning = (freeBytes < 0);
        item.detail = freeBytes >= 0
            ? (formatBytes(freeBytes) + " free (requires " + formatBytes(needed) + ").")
            : "Could not query free disk space.";
        if (!item.passed)
            report.allPassed = false;
        report.checks.push_back(std::move(item));
    }

    // 3. Check write permissions
    {
        const bool writable = WindowsIntegration::hasWritePermission(installDir);
        PreFlightCheckItem item;
        item.name = "Destination write permissions";
        item.passed = writable;
        item.detail = writable
            ? ("Writable: " + installDir.getFullPathName())
            : ("No write permission for: " + installDir.getFullPathName());
        if (!item.passed)
            report.allPassed = false;
        report.checks.push_back(std::move(item));
    }

    // 4. Detect existing installation / legacy NSIS state
    {
        const auto state = WindowsIntegration::detectInstalledState();
        PreFlightCheckItem item;
        item.name = "Existing installation state";
        item.passed = true;
        if (state.installed && state.isLegacyNsis)
        {
            item.warning = true;
            item.detail = "Legacy NSIS v" + state.version + " detected — will upgrade seamlessly and remove legacy Uninstall.exe.";
        }
        else if (state.installed)
        {
            item.detail = "Musika v" + state.version + (state.hasManifest ? " (manifest verified)." : " (no manifest found).");
        }
        else
        {
            item.detail = "No previous installation detected.";
        }
        report.checks.push_back(std::move(item));
    }

    return report;
}

Result InstallEngine::createSettingsBackup(const juce::File& userDataDir,
                                           const juce::String& version,
                                           juce::File& outBackupDir) const
{
    const auto settingsDir = WindowsIntegration::appDataSettingsDir();
    const auto timestamp = juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
    const auto safeVer = version.trim().isNotEmpty() ? version.trim().replaceCharacters("/\\:*?\"<>|", "---------") : juce::String(kCurrentVersion);

    outBackupDir = userDataDir.getChildFile("Projects")
                              .getChildFile("Backup")
                              .getChildFile("Installer-" + safeVer + "-" + timestamp);

    const auto mkdirRes = outBackupDir.createDirectory();
    if (mkdirRes.failed() && !outBackupDir.isDirectory())
        return Result::fail("Could not create settings backup directory: " + outBackupDir.getFullPathName());

    int copied = 0;
    for (const auto* name : { "workspace.xml", "config.json", "plugins.xml", "browser_state.json" })
    {
        const auto src = settingsDir.getChildFile(name);
        if (src.existsAsFile())
        {
            if (!src.copyFileTo(outBackupDir.getChildFile(name)))
                return Result::fail("Failed to back up settings file: " + src.getFullPathName());
            ++copied;
        }
    }

    // Write small metadata file so users know what created this backup.
    outBackupDir.getChildFile("backup-info.txt").replaceWithText(
        "Musika Studio Setup settings backup\n"
        "Version: " + safeVer + "\n"
        "Created: " + juce::Time::getCurrentTime().toISO8601(true) + "\n"
        "Files copied: " + juce::String(copied) + "\n",
        false, false, "\n");

    return Result::success();
}

Result InstallEngine::applyAtomicFileSwap(const juce::File& stagingDir,
                                          const juce::File& installDir,
                                          const std::vector<juce::String>& relativePaths,
                                          const Callbacks& callbacks,
                                          int failAfterCount)
{
    if (!installDir.isDirectory())
    {
        const auto res = installDir.createDirectory();
        if (res.failed() && !installDir.isDirectory())
            return Result::fail("Could not create install directory: " + installDir.getFullPathName());
    }

    struct SwapRecord
    {
        juce::File target;
        juce::File tmp;
        juce::File rollback;
        bool hadExisting = false;
        bool swapped = false;
    };

    std::vector<SwapRecord> records;
    records.reserve(relativePaths.size());

    auto cleanupRollbacks = [&]()
    {
        for (const auto& rec : records)
        {
            if (rec.rollback.existsAsFile())
                rec.rollback.deleteFile();
            if (rec.tmp.existsAsFile())
                rec.tmp.deleteFile();
        }
    };

    auto performRollback = [&]()
    {
        for (auto it = records.rbegin(); it != records.rend(); ++it)
        {
            if (it->tmp.existsAsFile())
                it->tmp.deleteFile();
            if (it->swapped)
            {
                if (it->target.existsAsFile())
                    it->target.deleteFile();
                if (it->hadExisting && it->rollback.existsAsFile())
                    it->rollback.moveFileTo(it->target);
            }
            else if (it->rollback.existsAsFile())
            {
                it->rollback.deleteFile();
            }
        }
    };

    const int total = static_cast<int>(relativePaths.size());
    int swappedCount = 0;

    for (int i = 0; i < total; ++i)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
        {
            performRollback();
            return Result::cancel();
        }

        const auto norm = PayloadArchive::normalizeRelativePath(relativePaths[static_cast<std::size_t>(i)]);
        if (!PayloadArchive::isSafeRelativePath(norm))
        {
            performRollback();
            return Result::fail("Refused unsafe path during install swap: " + norm);
        }

        const auto src = stagingDir.getChildFile(norm);
        const auto dst = installDir.getChildFile(norm);
        if (!isPathWithinDirectory(dst, installDir))
        {
            performRollback();
            return Result::fail("Install target escaped install directory: " + norm);
        }
        if (!src.existsAsFile())
            continue;

        dst.getParentDirectory().createDirectory();

        SwapRecord rec;
        rec.target = dst;
        rec.tmp = dst.getSiblingFile(dst.getFileName() + ".musika-tmp");
        rec.rollback = dst.getSiblingFile(dst.getFileName() + ".musika-rollback");
        rec.hadExisting = dst.existsAsFile();

        if (rec.tmp.existsAsFile())
            rec.tmp.deleteFile();
        if (rec.rollback.existsAsFile())
            rec.rollback.deleteFile();

        // Simulated mid-install failure hook for deterministic unit tests
        if (failAfterCount >= 0 && swappedCount >= failAfterCount)
        {
            performRollback();
            return Result::fail("Simulated write failure during atomic file swap.");
        }

        // Stage to .musika-tmp first
        if (!src.copyFileTo(rec.tmp))
        {
            if (rec.tmp.existsAsFile())
                rec.tmp.deleteFile();
            performRollback();
            return Result::fail("Failed to stage temporary file: " + norm);
        }

        // Move existing target aside to .musika-rollback (with lock retry)
        if (rec.hadExisting)
        {
            bool skipped = false;
            while (!rec.target.moveFileTo(rec.rollback))
            {
                if (callbacks.onFileLock)
                {
                    const auto choice = callbacks.onFileLock(rec.target, "File is locked by another process.");
                    if (choice == FileLockChoice::retry)
                        continue;
                    if (choice == FileLockChoice::skip)
                    {
                        rec.tmp.deleteFile();
                        callbacks.emitLog(LogLevel::warn, "Skipped locked file during swap: " + norm);
                        skipped = true;
                        break;
                    }
                    rec.tmp.deleteFile();
                    performRollback();
                    return Result::cancel("Cancelled while replacing locked file: " + norm);
                }
                rec.tmp.deleteFile();
                performRollback();
                return Result::fail("Could not replace locked file: " + norm);
            }
            if (skipped)
                continue;
        }

        // Move .musika-tmp into place
        if (!rec.tmp.moveFileTo(rec.target))
        {
            if (rec.hadExisting && rec.rollback.existsAsFile())
                rec.rollback.moveFileTo(rec.target);
            if (rec.tmp.existsAsFile())
                rec.tmp.deleteFile();
            performRollback();
            return Result::fail("Failed to finalize file: " + norm);
        }

        rec.swapped = true;
        records.push_back(std::move(rec));
        ++swappedCount;
    }

    cleanupRollbacks();
    return Result::success();
}

Result InstallEngine::deleteFileWithRetry(const juce::File& file, const Callbacks& callbacks) const
{
    if (!file.existsAsFile())
        return Result::success();

    while (true)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
            return Result::cancel();

        if (file.deleteFile())
            return Result::success();

        if (callbacks.onFileLock)
        {
            const auto choice = callbacks.onFileLock(file, "File is currently locked or in use.");
            if (choice == FileLockChoice::retry)
                continue;
            if (choice == FileLockChoice::skip)
            {
                callbacks.emitLog(LogLevel::warn, "Skipped locked file: " + file.getFileName());
                return Result::success();
            }
            return Result::cancel("Cancelled while deleting locked file: " + file.getFileName());
        }

        return Result::fail("Could not delete file (in use or access denied): " + file.getFullPathName());
    }
}

InstallSummary InstallEngine::runInstall(const InstallOptions& options, const Callbacks& callbacks)
{
    InstallSummary summary;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto elapsed = [&]() { return juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime; };

    summary.installDir  = (options.installDir != juce::File()) ? options.installDir : WindowsIntegration::defaultInstallDir();
    summary.userDataDir = (options.userDataDir != juce::File()) ? options.userDataDir : WindowsIntegration::defaultUserDataDir();
    summary.sourceLabel = "Embedded Payload";

    const auto sourceExe = (options.payloadSourceExe != juce::File())
        ? options.payloadSourceExe
        : juce::File::getSpecialLocation(juce::File::currentExecutableFile);

    constexpr int kStages = 5;

    // Stage 0: Pre-flight checks
    callbacks.emitProgress({ 4.0, 0, kStages, "Checking system requirements", {}, elapsed(), -1.0, 0, 0 });
    callbacks.emitLog(LogLevel::info, "Preparing installation to " + summary.installDir.getFullPathName());

    if (WindowsIntegration::isMusikaRunning())
    {
        summary.result = Result::fail("Musika.exe is currently running. Please close Musika and try again.");
        callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
        return summary;
    }

    if (!PayloadArchive::hasEmbeddedPayload(sourceExe))
    {
        summary.result = Result::fail("No embedded MSKPAYL1 payload found inside " + sourceExe.getFileName() + ".");
        callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
        return summary;
    }

    const auto workDir = makeTempWorkDir("MusikaInstall");
    auto cleanup = [&]() { workDir.deleteRecursively(); };

    // Stage 1: Extract & verify embedded payload
    callbacks.emitProgress({ 12.0, 1, kStages, "Verifying embedded payload", sourceExe.getFileName(), elapsed(), -1.0, 0, 0 });
    callbacks.emitLog(LogLevel::info, "Extracting and verifying SHA-256 of embedded payload...");

    const auto payloadZip = workDir.getChildFile("payload.zip");
    const auto extractZipRes = PayloadArchive::extractEmbeddedPayloadZip(sourceExe, payloadZip, callbacks);
    if (!extractZipRes.ok)
    {
        cleanup();
        summary.result = extractZipRes;
        callbacks.emitLog(extractZipRes.cancelled ? LogLevel::warn : LogLevel::error, extractZipRes.errorMessage);
        return summary;
    }
    callbacks.emitLog(LogLevel::ok, "Payload SHA-256 verified.");

    const auto manifestOpt = loadManifestFromZip(payloadZip);
    summary.installedVersion = manifestOpt ? manifestOpt->version : juce::String(kCurrentVersion);

    // Stage 2: Extract payload files into staging directory
    callbacks.emitProgress({ 30.0, 2, kStages, "Unpacking application files", {}, elapsed(), -1.0, 0, 0 });
    const auto stagingDir = workDir.getChildFile("staging");

    Callbacks stageCallbacks = callbacks;
    stageCallbacks.onProgress = [&](const ProgressEvent& e)
    {
        ProgressEvent mapped = e;
        mapped.pct = 30.0 + e.pct * 0.40;
        mapped.stageIndex = 2;
        mapped.stageCount = kStages;
        mapped.stageLabel = "Unpacking application files";
        mapped.elapsedSec = elapsed();
        callbacks.emitProgress(mapped);
    };

    int extractedCount = 0;
    std::int64_t bytesWritten = 0;
    const auto filter = [&](const juce::String& rel)
    {
        if (!options.installDemos && isDemoEntry(rel))
            return false;
        return true;
    };

    const auto unpackRes = PayloadArchive::extractZipEntriesSafe(payloadZip, stagingDir, filter, stageCallbacks, &extractedCount, &bytesWritten);
    if (!unpackRes.ok)
    {
        cleanup();
        summary.result = unpackRes;
        callbacks.emitLog(unpackRes.cancelled ? LogLevel::warn : LogLevel::error, unpackRes.errorMessage);
        return summary;
    }

    // Stage 3: Atomic file swap into installDir
    callbacks.emitProgress({ 72.0, 3, kStages, "Installing files", summary.installDir.getFullPathName(), elapsed(), -1.0, bytesWritten, bytesWritten });
    callbacks.emitLog(LogLevel::info, "Copying " + juce::String(extractedCount) + " files into " + summary.installDir.getFullPathName());

    const auto relFiles = collectRelativeFiles(stagingDir);
    const auto swapRes = applyAtomicFileSwap(stagingDir, summary.installDir, relFiles, callbacks);
    if (!swapRes.ok)
    {
        cleanup();
        summary.result = swapRes;
        callbacks.emitLog(swapRes.cancelled ? LogLevel::warn : LogLevel::error, swapRes.errorMessage);
        return summary;
    }

    // Clean up legacy NSIS Uninstall.exe when upgrading in-place
    const auto legacyUninst = summary.installDir.getChildFile(kLegacyUninstallExeName);
    if (legacyUninst.existsAsFile())
    {
        if (legacyUninst.deleteFile())
            callbacks.emitLog(LogLevel::ok, "Removed legacy NSIS Uninstall.exe.");
    }

    summary.filesProcessed = extractedCount;
    summary.bytesWritten = bytesWritten;

    // Stage 4: Shortcuts, registry, file associations, user data folders
    callbacks.emitProgress({ 88.0, 4, kStages, "Configuring Windows integration", {}, elapsed(), -1.0, bytesWritten, bytesWritten });

    const auto udRes = WindowsIntegration::provisionUserDataFolders(summary.userDataDir);
    if (!udRes.ok)
        callbacks.emitLog(LogLevel::warn, udRes.errorMessage);

    const auto regRes = WindowsIntegration::writeUninstallRegistry(summary.installDir, summary.userDataDir, summary.installedVersion, bytesWritten);
    if (!regRes.ok)
        callbacks.emitLog(LogLevel::warn, regRes.errorMessage);
    else
        callbacks.emitLog(LogLevel::ok, "Registered uninstall & maintenance entries.");

    const auto musikaExe = summary.installDir.getChildFile(kMusikaExeName);
    const auto maintExe  = summary.installDir.getChildFile(kMaintenanceExeName);

    const auto startLnk = WindowsIntegration::startMenuShortcutPath();
    if (startLnk != juce::File())
        WindowsIntegration::createShortcut(startLnk, musikaExe, {}, "Musika Digital Audio Workstation", musikaExe);

    const auto maintLnk = WindowsIntegration::maintenanceShortcutPath();
    if (maintLnk != juce::File() && maintExe.existsAsFile())
        WindowsIntegration::createShortcut(maintLnk, maintExe, "--mode=hub", "Update, repair, or uninstall Musika", maintExe);

    if (options.createDesktopShortcut)
    {
        const auto deskLnk = WindowsIntegration::desktopShortcutPath();
        if (deskLnk != juce::File())
        {
            const auto lnkRes = WindowsIntegration::createShortcut(deskLnk, musikaExe, {}, "Musika Digital Audio Workstation", musikaExe);
            if (lnkRes.ok)
                callbacks.emitLog(LogLevel::ok, "Created desktop shortcut.");
        }
    }

    if (options.associateMusikaFiles)
    {
        const auto assocRes = WindowsIntegration::registerFileAssociation(musikaExe);
        if (assocRes.ok)
            callbacks.emitLog(LogLevel::ok, "Associated .musika project files.");
        else
            callbacks.emitLog(LogLevel::warn, assocRes.errorMessage);
    }

    cleanup();

    callbacks.emitProgress({ 100.0, kStages - 1, kStages, "Installation complete", {}, elapsed(), 0.0, bytesWritten, bytesWritten });
    callbacks.emitLog(LogLevel::ok, "Musika v" + summary.installedVersion + " installed successfully.");

    if (options.launchAfter && musikaExe.existsAsFile())
        WindowsIntegration::launchExecutable(musikaExe);

    summary.result = Result::success();
    return summary;
}

InstallSummary InstallEngine::runUpdate(const UpdateOptions& options, const Callbacks& callbacks)
{
    InstallSummary summary;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto elapsed = [&]() { return juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime; };

    const auto installed = WindowsIntegration::detectInstalledState();
    summary.installDir  = (options.installDir != juce::File()) ? options.installDir
                        : (installed.installDir != juce::File() ? installed.installDir : WindowsIntegration::defaultInstallDir());
    summary.userDataDir = (options.userDataDir != juce::File()) ? options.userDataDir : installed.userDataDir;

    constexpr int kStages = 4;

    // Stage 0: Pre-flight checks + optional backup
    callbacks.emitProgress({ 5.0, 0, kStages, "Running pre-flight checks", {}, elapsed(), -1.0, 0, 0 });
    const auto preflight = runPreFlightChecks(summary.installDir);
    if (!preflight.allPassed)
    {
        juce::String msg = "Pre-flight check failed:";
        for (const auto& c : preflight.checks)
            if (!c.passed)
                msg << " " << c.detail;
        summary.result = Result::fail(msg);
        callbacks.emitLog(LogLevel::error, msg);
        return summary;
    }

    if (options.createBackup)
    {
        callbacks.emitLog(LogLevel::info, "Backing up settings and presets...");
        const auto backupRes = createSettingsBackup(summary.userDataDir, installed.version, summary.backupDir);
        if (!backupRes.ok)
        {
            summary.result = backupRes;
            callbacks.emitLog(LogLevel::error, backupRes.errorMessage);
            return summary;
        }
        callbacks.emitLog(LogLevel::ok, "Settings backup saved to " + summary.backupDir.getFullPathName());
    }

    const auto workDir = makeTempWorkDir("MusikaUpdate");
    auto cleanup = [&]() { workDir.deleteRecursively(); };

    // Stage 1: Obtain & verify update payload
    juce::File payloadZip;
    if (options.localPayloadZip != juce::File())
    {
        payloadZip = options.localPayloadZip;
        summary.sourceLabel = "Local Payload";
        if (options.expectedSha256.isNotEmpty())
        {
            const auto actual = PayloadArchive::computeSha256Hex(payloadZip, callbacks);
            if (!actual.equalsIgnoreCase(options.expectedSha256.trim()))
            {
                cleanup();
                summary.result = Result::fail("Local update payload SHA-256 verification failed.");
                return summary;
            }
        }
    }
    else
    {
        callbacks.emitProgress({ 15.0, 1, kStages, "Checking GitHub release", {}, elapsed(), -1.0, 0, 0 });
        const auto fetch = options.targetTag.isNotEmpty()
            ? updater_.fetchReleaseByTag(options.targetTag)
            : updater_.fetchLatestRelease();

        if (!fetch.result.ok || !fetch.release.has_value())
        {
            cleanup();
            summary.result = fetch.result.ok ? Result::fail("No release metadata returned.") : fetch.result;
            callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
            return summary;
        }

        const auto& rel = *fetch.release;
        summary.sourceLabel = "GitHub Release " + rel.tagName;
        if (rel.payloadZipUrl.isEmpty())
        {
            cleanup();
            summary.result = Result::fail("Release " + rel.tagName + " does not contain a payload.zip asset.");
            return summary;
        }

        const auto payloadAssetName = rel.payloadZipUrl.fromLastOccurrenceOf("/", false, false);
        juce::String expectedSha = options.expectedSha256.trim();
        if (expectedSha.isEmpty())
        {
            if (rel.payloadSha256Url.isEmpty())
            {
                cleanup();
                summary.result = Result::fail("Release " + rel.tagName + " is missing a SHA-256 checksum asset for " + payloadAssetName + ". Refusing unverified download.");
                callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
                return summary;
            }
            const auto shaRes = updater_.fetchExpectedSha256(rel.payloadSha256Url, payloadAssetName, expectedSha);
            if (!shaRes.ok || expectedSha.isEmpty())
            {
                cleanup();
                summary.result = shaRes.ok
                    ? Result::fail("Could not verify SHA-256 checksum for " + payloadAssetName + ". Refusing unverified download.")
                    : shaRes;
                callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
                return summary;
            }
        }

        payloadZip = workDir.getChildFile("update-payload.zip");
        Callbacks dlCallbacks = callbacks;
        dlCallbacks.onProgress = [&](const ProgressEvent& e)
        {
            ProgressEvent mapped = e;
            mapped.pct = 15.0 + e.pct * 0.40;
            mapped.stageIndex = 1;
            mapped.stageCount = kStages;
            mapped.stageLabel = "Downloading " + rel.tagName;
            mapped.elapsedSec = elapsed();
            callbacks.emitProgress(mapped);
        };

        callbacks.emitLog(LogLevel::info, "Downloading " + rel.tagName + " payload from GitHub...");
        const auto dlRes = updater_.downloadAndVerifyFile(rel.payloadZipUrl, payloadZip, expectedSha, dlCallbacks);
        if (!dlRes.ok)
        {
            cleanup();
            summary.result = dlRes;
            callbacks.emitLog(dlRes.cancelled ? LogLevel::warn : LogLevel::error, dlRes.errorMessage);
            return summary;
        }
        callbacks.emitLog(LogLevel::ok, "Downloaded and verified " + rel.tagName + ".");
    }

    const auto manifestOpt = loadManifestFromZip(payloadZip);
    summary.installedVersion = manifestOpt ? manifestOpt->version : juce::String(kCurrentVersion);

    // Stage 2: Extract & atomic swap
    callbacks.emitProgress({ 58.0, 2, kStages, "Applying update", {}, elapsed(), -1.0, 0, 0 });
    const auto stagingDir = workDir.getChildFile("staging");

    int extractedCount = 0;
    std::int64_t bytesWritten = 0;
    const auto unpackRes = PayloadArchive::extractZipEntriesSafe(payloadZip, stagingDir, {}, callbacks, &extractedCount, &bytesWritten);
    if (!unpackRes.ok)
    {
        cleanup();
        summary.result = unpackRes;
        callbacks.emitLog(unpackRes.cancelled ? LogLevel::warn : LogLevel::error, unpackRes.errorMessage);
        return summary;
    }

    const auto relFiles = collectRelativeFiles(stagingDir);
    const auto swapRes = applyAtomicFileSwap(stagingDir, summary.installDir, relFiles, callbacks);
    if (!swapRes.ok)
    {
        cleanup();
        summary.result = swapRes;
        callbacks.emitLog(swapRes.cancelled ? LogLevel::warn : LogLevel::error, swapRes.errorMessage);
        return summary;
    }

    // Remove legacy NSIS Uninstall.exe if upgrading from v0.8.0
    const auto legacyUninst = summary.installDir.getChildFile(kLegacyUninstallExeName);
    if (legacyUninst.existsAsFile() && legacyUninst.deleteFile())
        callbacks.emitLog(LogLevel::ok, "Removed legacy NSIS Uninstall.exe.");

    summary.filesProcessed = extractedCount;
    summary.bytesWritten = bytesWritten;

    // Stage 3: Update registry & associations
    callbacks.emitProgress({ 90.0, 3, kStages, "Finalizing update", {}, elapsed(), -1.0, bytesWritten, bytesWritten });
    WindowsIntegration::writeUninstallRegistry(summary.installDir, summary.userDataDir, summary.installedVersion,
                                               WindowsIntegration::directorySizeBytes(summary.installDir));

    const auto musikaExe = summary.installDir.getChildFile(kMusikaExeName);
    const auto maintExe  = summary.installDir.getChildFile(kMaintenanceExeName);
    if (WindowsIntegration::startMenuShortcutPath() != juce::File())
        WindowsIntegration::createShortcut(WindowsIntegration::startMenuShortcutPath(), musikaExe, {}, "Musika Digital Audio Workstation", musikaExe);
    if (WindowsIntegration::maintenanceShortcutPath() != juce::File() && maintExe.existsAsFile())
        WindowsIntegration::createShortcut(WindowsIntegration::maintenanceShortcutPath(), maintExe, "--mode=hub", "Update, repair, or uninstall Musika", maintExe);
    if (options.associateMusikaFiles)
        WindowsIntegration::registerFileAssociation(musikaExe);

    cleanup();

    callbacks.emitProgress({ 100.0, kStages - 1, kStages, "Update complete", {}, elapsed(), 0.0, bytesWritten, bytesWritten });
    callbacks.emitLog(LogLevel::ok, "Updated Musika to v" + summary.installedVersion + ".");

    if (options.launchAfter && musikaExe.existsAsFile())
        WindowsIntegration::launchExecutable(musikaExe);

    summary.result = Result::success();
    return summary;
}

InstallSummary InstallEngine::runRepair(const RepairOptions& options, const Callbacks& callbacks)
{
    InstallSummary summary;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto elapsed = [&]() { return juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime; };

    const auto installed = WindowsIntegration::detectInstalledState();
    summary.installDir  = (options.installDir != juce::File()) ? options.installDir
                        : (installed.installDir != juce::File() ? installed.installDir : WindowsIntegration::defaultInstallDir());
    summary.userDataDir = (options.userDataDir != juce::File()) ? options.userDataDir : installed.userDataDir;

    const auto verText = options.targetVersion.trim().isNotEmpty()
        ? options.targetVersion.trim()
        : (installed.version.isNotEmpty() ? installed.version : juce::String(kCurrentVersion));
    const auto tag = verText.startsWithIgnoreCase("v") ? verText : ("v" + verText);
    summary.installedVersion = SemVer::parse(verText).isValid() ? SemVer::parse(verText).toString() : verText;

    const auto workDir = makeTempWorkDir("MusikaRepair");
    auto cleanup = [&]() { workDir.deleteRecursively(); };

    // Load previously installed manifest if present
    std::optional<Manifest> installedManifest;
    const auto installedManifestFile = summary.installDir.getChildFile(kManifestFileName);
    if (installedManifestFile.existsAsFile())
        installedManifest = Manifest::loadFromFile(installedManifestFile);

    std::optional<Manifest> targetManifest;
    juce::File payloadZip;

    // Resolve manifest & payload source: local override -> GitHub tag -> embedded fallback
    if (options.localManifestFile != juce::File() && options.localManifestFile.existsAsFile())
    {
        targetManifest = Manifest::loadFromFile(options.localManifestFile);
        payloadZip = options.localPayloadZip;
        summary.sourceLabel = "Local Repair Package";
    }
    else if (options.restoreCoreBinaries || options.restoreDemos)
    {
        callbacks.emitLog(LogLevel::info, "Fetching official manifest for " + tag + " from GitHub...");
        const auto fetch = updater_.fetchReleaseByTag(tag);
        if (fetch.result.ok && fetch.release.has_value())
        {
            const auto& rel = *fetch.release;
            summary.sourceLabel = "GitHub Release " + rel.tagName;

            if (rel.payloadZipUrl.isNotEmpty())
            {
                const auto payloadAssetName = rel.payloadZipUrl.fromLastOccurrenceOf("/", false, false);
                juce::String expectedSha;
                bool shaOk = false;
                if (rel.payloadSha256Url.isNotEmpty())
                {
                    const auto shaRes = updater_.fetchExpectedSha256(rel.payloadSha256Url, payloadAssetName, expectedSha);
                    shaOk = shaRes.ok && expectedSha.isNotEmpty();
                    if (!shaOk)
                        callbacks.emitLog(LogLevel::warn, "Checksum check unavailable for " + payloadAssetName + ": " + shaRes.errorMessage);
                }
                else
                {
                    callbacks.emitLog(LogLevel::warn, "Release " + rel.tagName + " is missing a SHA-256 checksum asset for " + payloadAssetName + ". Refusing unverified download.");
                }

                if (shaOk)
                {
                    const auto dlZip = workDir.getChildFile("repair-payload.zip");
                    if (updater_.downloadAndVerifyFile(rel.payloadZipUrl, dlZip, expectedSha, callbacks).ok)
                    {
                        payloadZip = dlZip;
                        // Prefer manifest.json inside the SHA-256-verified payload.zip.
                        targetManifest = loadManifestFromZip(payloadZip);
                    }
                }
            }

            if (!targetManifest.has_value() && rel.manifestUrl.isNotEmpty() && payloadZip.existsAsFile())
            {
                const auto manifestFile = workDir.getChildFile("manifest.json");
                if (updater_.downloadAndVerifyFile(rel.manifestUrl, manifestFile, {}, callbacks).ok)
                    targetManifest = Manifest::loadFromFile(manifestFile);
            }
        }
        else
        {
            callbacks.emitLog(LogLevel::warn, "GitHub unreachable (" + fetch.result.errorMessage + "). Checking offline embedded payload...");
        }

        // Offline fallback to embedded payload inside current exe (or specified exe)
        if (!targetManifest.has_value() || !payloadZip.existsAsFile())
        {
            const auto fallbackExe = (options.embeddedFallbackExe != juce::File())
                ? options.embeddedFallbackExe
                : juce::File::getSpecialLocation(juce::File::currentExecutableFile);

            if (PayloadArchive::hasEmbeddedPayload(fallbackExe))
            {
                const auto extractedZip = workDir.getChildFile("embedded-payload.zip");
                if (PayloadArchive::extractEmbeddedPayloadZip(fallbackExe, extractedZip, callbacks).ok)
                {
                    payloadZip = extractedZip;
                    if (!targetManifest.has_value())
                        targetManifest = loadManifestFromZip(payloadZip);
                    summary.usedOfflineFallback = true;
                    summary.sourceLabel = "Embedded Payload (Offline Fallback)";
                    callbacks.emitLog(LogLevel::warn, "Using embedded offline payload for repair.");
                }
            }
        }
    }

    // Phase 1: Integrity Scan
    callbacks.emitLog(LogLevel::info, "Phase 1: Scanning installation integrity...");
    std::vector<RepairDiffItem> diffs;
    std::vector<RepairDiffItem> toRestore;
    std::vector<RepairDiffItem> toRemove;

    if (targetManifest.has_value())
    {
        diffs = diffInstallation(summary.installDir, *targetManifest, installedManifest, callbacks, options.restoreDemos);
        summary.filesScanned = static_cast<int>(diffs.size());

        for (const auto& item : diffs)
        {
            if (item.finding == RepairFinding::ok)
                continue;

            const bool isDemo = item.component.equalsIgnoreCase("demos") || isDemoEntry(item.relativePath);
            if (item.finding == RepairFinding::obsolete)
            {
                if (options.restoreCoreBinaries)
                {
                    toRemove.push_back(item);
                    callbacks.emitDiagnostic({ item.relativePath, "Obsolete", "Queued", false });
                }
            }
            else if ((isDemo && options.restoreDemos) || (!isDemo && options.restoreCoreBinaries))
            {
                toRestore.push_back(item);
                callbacks.emitDiagnostic({ item.relativePath, repairFindingToString(item.finding), "Queued", false });
            }
        }
    }
    else if (options.restoreCoreBinaries)
    {
        callbacks.emitLog(LogLevel::warn, "No verification manifest available (offline without embedded payload).");
    }

    if (callbacks.cancelled())
    {
        cleanup();
        summary.result = Result::cancel();
        return summary;
    }

    // Phase 2: Repair
    callbacks.emitLog(LogLevel::info, "Phase 2: Repairing " + juce::String(static_cast<int>(toRestore.size() + toRemove.size())) + " file issue(s)...");
    callbacks.emitProgress({ 55.0, 1, 2, "Repairing installation", {}, elapsed(), -1.0, 0, 0 });

    if (!toRestore.empty() && payloadZip.existsAsFile())
    {
        std::set<juce::String> restoreSet;
        for (const auto& item : toRestore)
            restoreSet.insert(PayloadArchive::normalizeRelativePath(item.relativePath).toLowerCase());

        const auto stagingDir = workDir.getChildFile("repair-staging");
        const auto filter = [&](const juce::String& rel)
        {
            return restoreSet.contains(PayloadArchive::normalizeRelativePath(rel).toLowerCase());
        };

        int extracted = 0;
        std::int64_t bytesWritten = 0;
        const auto unpackRes = PayloadArchive::extractZipEntriesSafe(payloadZip, stagingDir, filter, callbacks, &extracted, &bytesWritten);
        if (!unpackRes.ok)
        {
            cleanup();
            summary.result = unpackRes;
            callbacks.emitLog(LogLevel::error, unpackRes.errorMessage);
            return summary;
        }

        const auto relFiles = collectRelativeFiles(stagingDir);
        const auto swapRes = applyAtomicFileSwap(stagingDir, summary.installDir, relFiles, callbacks);
        if (!swapRes.ok)
        {
            cleanup();
            summary.result = swapRes;
            callbacks.emitLog(LogLevel::error, swapRes.errorMessage);
            return summary;
        }

        for (const auto& item : toRestore)
        {
            const auto restored = summary.installDir.getChildFile(item.relativePath);
            if (restored.existsAsFile())
            {
                ++summary.issuesFixed;
                ++summary.filesProcessed;
                callbacks.emitDiagnostic({ item.relativePath, repairFindingToString(item.finding), "Restored", true });
            }
        }
        summary.bytesWritten += bytesWritten;
    }

    // Remove obsolete files strictly inside installDir (never userDataDir)
    for (const auto& obs : toRemove)
    {
        const auto target = summary.installDir.getChildFile(obs.relativePath);
        if (!isPathWithinDirectory(target, summary.installDir))
            continue;
        if (isPathWithinDirectory(target, summary.userDataDir))
            continue;

        if (deleteFileWithRetry(target, callbacks).ok)
        {
            ++summary.issuesFixed;
            callbacks.emitDiagnostic({ obs.relativePath, "Obsolete", "Removed", true });
        }
    }

    // Save verified manifest back into installDir
    if (targetManifest.has_value() && options.restoreCoreBinaries)
    {
        targetManifest->saveToFile(summary.installDir.getChildFile(kManifestFileName));
        WindowsIntegration::writeUninstallRegistry(summary.installDir, summary.userDataDir, summary.installedVersion,
                                                   WindowsIntegration::directorySizeBytes(summary.installDir));
    }

    if (options.reregisterAssociationsAndShortcuts)
    {
        const auto musikaExe = summary.installDir.getChildFile(kMusikaExeName);
        const auto maintExe  = summary.installDir.getChildFile(kMaintenanceExeName);
        if (musikaExe.existsAsFile())
        {
            const auto assocRes = WindowsIntegration::registerFileAssociation(musikaExe);
            callbacks.emitDiagnostic({ ".musika association", "Registry", assocRes.ok ? "Re-registered" : "Failed", assocRes.ok });
            if (assocRes.ok)
                ++summary.issuesFixed;

            if (WindowsIntegration::startMenuShortcutPath() != juce::File())
                WindowsIntegration::createShortcut(WindowsIntegration::startMenuShortcutPath(), musikaExe, {}, "Musika Digital Audio Workstation", musikaExe);
            if (WindowsIntegration::maintenanceShortcutPath() != juce::File() && maintExe.existsAsFile())
                WindowsIntegration::createShortcut(WindowsIntegration::maintenanceShortcutPath(), maintExe, "--mode=hub", "Update, repair, or uninstall Musika", maintExe);
            callbacks.emitDiagnostic({ "Start Menu shortcuts", "Shell Links", "Re-registered", true });
        }
    }

    if (options.rebuildCaches)
    {
        juce::StringArray removed;
        const auto cacheRes = WindowsIntegration::clearBrowserAndPluginCaches(&removed);
        if (cacheRes.ok)
        {
            callbacks.emitDiagnostic({ "Browser & VST3 caches", "Cache", "Rebuilt", true });
            callbacks.emitLog(LogLevel::ok, "Cleared browser & plugin caches (workspace.xml and user projects preserved).");
        }
        else
        {
            callbacks.emitLog(LogLevel::warn, cacheRes.errorMessage);
        }
    }

    cleanup();
    callbacks.emitProgress({ 100.0, 1, 2, "Repair complete", {}, elapsed(), 0.0, summary.bytesWritten, summary.bytesWritten });
    callbacks.emitLog(LogLevel::ok, "Repair finished. Scanned " + juce::String(summary.filesScanned)
                                    + " file(s), fixed " + juce::String(summary.issuesFixed) + " issue(s).");

    summary.result = Result::success();
    return summary;
}

std::vector<juce::File> InstallEngine::planUninstallTargets(const UninstallOptions& options)
{
    std::vector<juce::File> targets;

    const auto installDir = (options.installDir != juce::File())
        ? options.installDir
        : WindowsIntegration::defaultInstallDir();
    const auto userDataDir = (options.userDataDir != juce::File())
        ? options.userDataDir
        : WindowsIntegration::defaultUserDataDir();

    auto safePush = [&](const juce::File& candidate)
    {
        if (candidate == juce::File())
            return;
        // STRICT SAFETY INVARIANT: When keepUserData is true, NEVER queue any path under userDataDir.
        if (options.keepUserData && userDataDir != juce::File() && isPathWithinDirectory(candidate, userDataDir))
            return;
        targets.push_back(candidate);
    };

    // 1. Installed application files from manifest (if present), plus full directory contents strictly inside installDir.
    if (installDir.isDirectory() && isSafeDeletionRoot(installDir))
    {
        for (const auto& entry : juce::RangedDirectoryIterator(installDir, true, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();
            if (!isPathWithinDirectory(file, installDir))
                continue;
            safePush(file);
        }
    }

    // 2. Optional shortcuts
    if (options.removeShortcuts)
    {
        safePush(WindowsIntegration::startMenuShortcutPath());
        safePush(WindowsIntegration::maintenanceShortcutPath());
        safePush(WindowsIntegration::desktopShortcutPath());
    }

    // 3. Optional AppData preferences & plugin cache (%APPDATA%\Musika)
    if (options.removePreferences)
    {
        const auto appDataDir = WindowsIntegration::appDataSettingsDir();
        if (appDataDir.isDirectory() && isSafeDeletionRoot(appDataDir))
        {
            for (const auto& entry : juce::RangedDirectoryIterator(appDataDir, true, "*", juce::File::findFiles))
                safePush(entry.getFile());
        }
    }

    // 4. Optional full user data deletion (ONLY when explicitly unchecked by user)
    if (!options.keepUserData && userDataDir != juce::File() && userDataDir.isDirectory() && isSafeDeletionRoot(userDataDir))
    {
        for (const auto& entry : juce::RangedDirectoryIterator(userDataDir, true, "*", juce::File::findFiles))
            targets.push_back(entry.getFile());
    }

    return targets;
}

InstallSummary InstallEngine::runUninstall(const UninstallOptions& options, const Callbacks& callbacks)
{
    InstallSummary summary;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto elapsed = [&]() { return juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime; };

    const auto detected = WindowsIntegration::detectInstalledState();
    summary.installDir  = (options.installDir != juce::File()) ? options.installDir
                        : (detected.installDir != juce::File() ? detected.installDir : WindowsIntegration::defaultInstallDir());
    summary.userDataDir = (options.userDataDir != juce::File()) ? options.userDataDir : detected.userDataDir;

    constexpr int kStages = 3;
    callbacks.emitProgress({ 5.0, 0, kStages, "Checking running processes", {}, elapsed(), -1.0, 0, 0 });

    if (WindowsIntegration::isMusikaRunning())
    {
        summary.result = Result::fail("Musika.exe is currently running. Close Musika before uninstalling.");
        callbacks.emitLog(LogLevel::error, summary.result.errorMessage);
        return summary;
    }

    UninstallOptions effectiveOpts = options;
    effectiveOpts.installDir = summary.installDir;
    effectiveOpts.userDataDir = summary.userDataDir;

    const auto targets = planUninstallTargets(effectiveOpts);
    const int total = static_cast<int>(targets.size());
    std::int64_t bytesFreed = 0;

    callbacks.emitLog(LogLevel::info, "Removing " + juce::String(total) + " file(s)...");
    for (int i = 0; i < total; ++i)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
        {
            summary.result = Result::cancel();
            return summary;
        }

        const auto& file = targets[static_cast<std::size_t>(i)];

        // Second hard defense-in-depth guard: never delete under userDataDir when keepUserData is true.
        if (effectiveOpts.keepUserData && isPathWithinDirectory(file, summary.userDataDir))
            continue;

        const std::int64_t fileSize = file.existsAsFile() ? file.getSize() : 0;
        const double pct = total > 0 ? (10.0 + 75.0 * static_cast<double>(i + 1) / static_cast<double>(total)) : 85.0;
        callbacks.emitProgress({ pct, 1, kStages, "Removing files", file.getFileName(), elapsed(), -1.0, bytesFreed, 0 });

        const auto delRes = deleteFileWithRetry(file, callbacks);
        if (!delRes.ok)
        {
            summary.result = delRes;
            callbacks.emitLog(LogLevel::error, delRes.errorMessage);
            return summary;
        }

        if (!file.existsAsFile())
        {
            bytesFreed += fileSize;
            ++summary.filesProcessed;
        }
        else
        {
            ++summary.skippedFiles;
        }

        // Prune empty subdirectories inside installDir
        if (isPathWithinDirectory(file, summary.installDir))
            removeEmptyParentDirs(file.getParentDirectory(), summary.installDir);
    }

    // Clean up empty installDir (never remove userDataDir if keepUserData == true)
    if (isSafeDeletionRoot(summary.installDir)
        && (!effectiveOpts.keepUserData || !isPathWithinDirectory(summary.installDir, summary.userDataDir)))
    {
        if (summary.installDir.isDirectory() && summary.installDir.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
            summary.installDir.deleteRecursively();
    }

    if (!effectiveOpts.keepUserData && isSafeDeletionRoot(summary.userDataDir))
    {
        if (summary.userDataDir.isDirectory() && summary.userDataDir.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0)
            summary.userDataDir.deleteRecursively();
    }

    callbacks.emitProgress({ 90.0, 2, kStages, "Cleaning registry and associations", {}, elapsed(), -1.0, bytesFreed, bytesFreed });

    if (effectiveOpts.removeFileAssociations)
    {
        WindowsIntegration::unregisterFileAssociation(summary.installDir.getChildFile(kMusikaExeName));
        callbacks.emitLog(LogLevel::ok, "Removed .musika file associations.");
    }

    WindowsIntegration::removeUninstallRegistry();
    callbacks.emitLog(LogLevel::ok, "Removed uninstall registry entries.");

    summary.bytesFreed = bytesFreed;
    callbacks.emitProgress({ 100.0, kStages - 1, kStages, "Uninstall complete", {}, elapsed(), 0.0, bytesFreed, bytesFreed });
    callbacks.emitLog(LogLevel::ok, effectiveOpts.keepUserData
        ? "Musika uninstalled. Your projects, audio, and presets were preserved."
        : "Musika and selected user data were removed.");

    summary.result = Result::success();
    return summary;
}

int InstallEngine::runSilent(const CliOptions& opts)
{
    InstallEngine engine;
    const auto mode = opts.modeExplicit ? opts.mode : SetupMode::install;

    switch (mode)
    {
        case SetupMode::install:
        case SetupMode::hub:
        {
            InstallOptions io;
            io.installDir = opts.installDir;
            io.userDataDir = opts.userDataDir;
            io.installDemos = true;
            io.createDesktopShortcut = true;
            io.associateMusikaFiles = true;
            io.launchAfter = false;
            return engine.runInstall(io).result.ok ? 0 : 1;
        }
        case SetupMode::update:
        {
            UpdateOptions uo;
            uo.installDir = (opts.targetDir != juce::File()) ? opts.targetDir : opts.installDir;
            uo.userDataDir = opts.userDataDir;
            uo.createBackup = true;
            uo.associateMusikaFiles = true;
            uo.launchAfter = false;
            return engine.runUpdate(uo).result.ok ? 0 : 1;
        }
        case SetupMode::repair:
        {
            RepairOptions ro;
            ro.installDir = (opts.targetDir != juce::File()) ? opts.targetDir : opts.installDir;
            ro.userDataDir = opts.userDataDir;
            return engine.runRepair(ro).result.ok ? 0 : 1;
        }
        case SetupMode::uninstall:
        {
            UninstallOptions uo;
            uo.installDir = (opts.targetDir != juce::File()) ? opts.targetDir : opts.installDir;
            uo.userDataDir = opts.userDataDir;
            uo.keepUserData = true;
            uo.removePreferences = false;
            uo.removeShortcuts = true;
            uo.removeFileAssociations = true;
            return engine.runUninstall(uo).result.ok ? 0 : 1;
        }
    }
    return 1;
}

} // namespace musika::installer
