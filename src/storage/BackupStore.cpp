// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "BackupStore.h"
#include <algorithm>
#include <array>

namespace musika::storage
{
namespace
{
bool isAsciiDigits(const juce::String& s, int expectedLength)
{
    if (s.length() != expectedLength)
        return false;
    for (int i = 0; i < expectedLength; ++i)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}

bool parseBackupParts(const juce::String& fileName, juce::String& projectNameOut)
{
    if (!fileName.endsWithIgnoreCase(BackupStore::extension))
        return false;

    const auto stem = fileName.dropLastCharacters(juce::String(BackupStore::extension).length());
    if (stem.isEmpty())
        return false;

    // Optional collision suffix " (N)" where N >= 2
    juce::String core = stem;
    if (core.endsWithChar(')'))
    {
        const int lastOpen = core.lastIndexOf(" (");
        if (lastOpen > 0)
        {
            const auto candidate = core.substring(lastOpen + 2, core.length() - 1);
            if (!candidate.isEmpty() && candidate.containsOnly("0123456789"))
            {
                const int n = candidate.getIntValue();
                if (n < 2)
                    return false;
                core = core.substring(0, lastOpen);
            }
        }
    }

    // Core must end with " (autosaved at HH-MM-SS)" or " (overwritten at HH-MM-SS)"
    constexpr const char* autosavedTag = " (autosaved at ";
    constexpr const char* overwrittenTag = " (overwritten at ";

    int tagIndex = core.lastIndexOf(autosavedTag);
    int tagLength = juce::String(autosavedTag).length();
    if (tagIndex < 0)
    {
        tagIndex = core.lastIndexOf(overwrittenTag);
        tagLength = juce::String(overwrittenTag).length();
    }
    if (tagIndex <= 0)
        return false;

    const auto tail = core.substring(tagIndex + tagLength);
    // Expected: "HH-MM-SS)" (9 chars)
    if (tail.length() != 9 || tail[2] != '-' || tail[5] != '-' || tail[8] != ')')
        return false;

    const auto hhStr = tail.substring(0, 2);
    const auto mmStr = tail.substring(3, 5);
    const auto ssStr = tail.substring(6, 8);
    if (!isAsciiDigits(hhStr, 2) || !isAsciiDigits(mmStr, 2) || !isAsciiDigits(ssStr, 2))
        return false;

    const int hh = hhStr.getIntValue();
    const int mm = mmStr.getIntValue();
    const int ss = ssStr.getIntValue();
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59)
        return false;

    const auto name = core.substring(0, tagIndex);
    if (name.isEmpty())
        return false;

    projectNameOut = name;
    return true;
}

std::vector<juce::File> collectBackupFiles(const juce::File& dir)
{
    std::vector<juce::File> files;
    if (!dir.isDirectory())
        return files;

    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*.musika", juce::File::findFiles))
    {
        const auto f = entry.getFile();
        if (f.isSymbolicLink() || !f.existsAsFile())
            continue;
        if (BackupStore::isBackupFileName(f.getFileName()))
            files.push_back(f);
    }
    return files;
}
} // namespace

juce::File BackupStore::resolveDirectory(const FileSettings& settings, const juce::File& projectFile)
{
    if (settings.location == BackupLocation::projectFolderIfAvailable
        && projectFile != juce::File()
        && projectFile.getParentDirectory().isDirectory())
    {
        return projectFile.getParentDirectory().getChildFile(backupFolderName);
    }
    return settings.resolvedUserDataFolder().getChildFile("Projects").getChildFile(backupFolderName);
}

juce::String BackupStore::sanitiseProjectName(const juce::String& projectName)
{
    auto clean = juce::File::createLegalFileName(projectName.trim()).trim();
    // Strip leading/trailing dots which can cause issues on Windows
    while (clean.endsWithChar('.'))
        clean = clean.dropLastCharacters(1).trim();
    return clean.isNotEmpty() ? clean : juce::String("Untitled");
}

juce::String BackupStore::projectNameFor(const juce::File& projectFile)
{
    if (projectFile == juce::File())
        return "Untitled";
    return sanitiseProjectName(projectFile.getFileNameWithoutExtension());
}

juce::String BackupStore::fileName(const juce::String& projectName, juce::Time time, bool manualOverwrite)
{
    const auto safeName = sanitiseProjectName(projectName);
    const auto verb = manualOverwrite ? "overwritten" : "autosaved";
    const auto stamp = time.formatted("%H-%M-%S");
    return safeName + " (" + verb + " at " + stamp + ")" + extension;
}

juce::Result BackupStore::write(const juce::File& dir, const juce::String& fileNameIn, const juce::MemoryBlock& bytes,
                                juce::File* writtenFile)
{
    if (dir == juce::File())
        return juce::Result::fail("Backup directory is empty.");

    if (const auto dirRes = dir.createDirectory(); dirRes.failed() && !dir.isDirectory())
        return juce::Result::fail("Could not create backup directory: " + dir.getFullPathName());

    auto target = dir.getChildFile(fileNameIn);
    if (target.exists())
    {
        const auto ext = target.getFileExtension();
        const auto base = target.getFileNameWithoutExtension();
        int suffix = 2;
        while (target.exists() && suffix < 10000)
        {
            target = dir.getChildFile(base + " (" + juce::String(suffix) + ")" + ext);
            ++suffix;
        }
        if (target.exists())
            return juce::Result::fail("Could not allocate a unique backup file name.");
    }

    const auto tmp = dir.getChildFile(target.getFileName() + ".tmp");
    if (!tmp.replaceWithData(bytes.getData(), bytes.getSize()))
    {
        tmp.deleteFile();
        return juce::Result::fail("Could not write temporary backup file: " + tmp.getFullPathName());
    }

    if (!tmp.moveFileTo(target))
    {
        tmp.deleteFile();
        return juce::Result::fail("Could not finalize backup file: " + target.getFullPathName());
    }

    if (writtenFile != nullptr)
        *writtenFile = target;

    return juce::Result::ok();
}

int BackupStore::prune(const juce::File& dir, int maxBackups)
{
    const int cap = std::max(FileSettings::minBackups, maxBackups);
    auto files = collectBackupFiles(dir);
    if (static_cast<int>(files.size()) <= cap)
        return 0;

    // Sort oldest first (by modification time ascending, then filename ascending)
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
    {
        const auto ta = a.getLastModificationTime().toMilliseconds();
        const auto tb = b.getLastModificationTime().toMilliseconds();
        if (ta != tb)
            return ta < tb;
        return a.getFileName() < b.getFileName();
    });

    const int toDelete = static_cast<int>(files.size()) - cap;
    int deleted = 0;
    for (int i = 0; i < toDelete; ++i)
    {
        if (files[static_cast<std::size_t>(i)].deleteFile())
            ++deleted;
    }
    return deleted;
}

std::vector<juce::File> BackupStore::list(const juce::File& dir, const juce::String& projectName)
{
    auto files = collectBackupFiles(dir);
    if (projectName.isNotEmpty())
    {
        const auto safeTarget = sanitiseProjectName(projectName);
        files.erase(std::remove_if(files.begin(), files.end(), [&safeTarget](const juce::File& f)
        {
            return projectNameFromBackup(f.getFileName()) != safeTarget;
        }), files.end());
    }

    // Sort newest first (by modification time descending, then filename descending)
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
    {
        const auto ta = a.getLastModificationTime().toMilliseconds();
        const auto tb = b.getLastModificationTime().toMilliseconds();
        if (ta != tb)
            return ta > tb;
        return a.getFileName() > b.getFileName();
    });

    return files;
}

std::optional<juce::File> BackupStore::latestFor(const FileSettings& settings, const juce::File& projectFile)
{
    const auto dir = resolveDirectory(settings, projectFile);
    const auto files = list(dir, projectNameFor(projectFile));
    if (files.empty())
        return std::nullopt;
    return files.front();
}

bool BackupStore::isBackupFileName(const juce::String& fileName)
{
    juce::String unused;
    return parseBackupParts(fileName, unused);
}

juce::String BackupStore::projectNameFromBackup(const juce::String& fileName)
{
    juce::String name;
    return parseBackupParts(fileName, name) ? name : juce::String();
}

} // namespace musika::storage
