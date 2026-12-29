// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Manifest.h"
#include "PayloadArchive.h"

namespace musika::installer
{

std::optional<Manifest> Manifest::parseJson(const juce::String& jsonText, juce::String* errorOut)
{
    juce::var parsed;
    const auto parseRes = juce::JSON::parse(jsonText, parsed);
    if (parseRes.failed() || !parsed.isObject())
    {
        if (errorOut != nullptr)
            *errorOut = parseRes.failed() ? parseRes.getErrorMessage() : "Manifest JSON root must be an object.";
        return std::nullopt;
    }

    auto* obj = parsed.getDynamicObject();
    Manifest m;
    m.version      = obj->getProperty("version").toString();
    m.platform     = obj->getProperty("platform").toString();
    m.generatedUtc = obj->getProperty("generatedUtc").toString();
    if (m.platform.isEmpty())
        m.platform = "windows-x64";

    const auto filesVar = obj->getProperty("files");
    if (!filesVar.isArray())
    {
        if (errorOut != nullptr)
            *errorOut = "Manifest JSON missing 'files' array.";
        return std::nullopt;
    }

    const auto* arr = filesVar.getArray();
    m.files.reserve(static_cast<std::size_t>(arr->size()));

    for (const auto& item : *arr)
    {
        if (!item.isObject())
            continue;
        auto* f = item.getDynamicObject();
        ManifestFileEntry entry;
        entry.path      = PayloadArchive::normalizeRelativePath(f->getProperty("path").toString());
        entry.component = f->getProperty("component").toString();
        if (entry.component.isEmpty())
            entry.component = "core";
        entry.size   = static_cast<std::int64_t>(f->getProperty("size"));
        entry.sha256 = f->getProperty("sha256").toString().trim().toLowerCase();

        if (!PayloadArchive::isSafeRelativePath(entry.path))
        {
            if (errorOut != nullptr)
                *errorOut = "Manifest contains unsafe relative path: " + entry.path;
            return std::nullopt;
        }
        m.files.push_back(std::move(entry));
    }

    return m;
}

juce::String Manifest::toJson() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty("version", version);
    root->setProperty("platform", platform.isEmpty() ? juce::String("windows-x64") : platform);
    root->setProperty("generatedUtc", generatedUtc);

    juce::Array<juce::var> filesArr;
    filesArr.ensureStorageAllocated(static_cast<int>(files.size()));
    for (const auto& f : files)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("path", PayloadArchive::normalizeRelativePath(f.path));
        obj->setProperty("component", f.component.isEmpty() ? juce::String("core") : f.component);
        obj->setProperty("size", static_cast<juce::int64>(f.size));
        obj->setProperty("sha256", f.sha256.toLowerCase());
        filesArr.add(juce::var(obj));
    }
    root->setProperty("files", filesArr);

    return juce::JSON::toString(juce::var(root), false);
}

std::optional<Manifest> Manifest::loadFromFile(const juce::File& file, juce::String* errorOut)
{
    if (!file.existsAsFile())
    {
        if (errorOut != nullptr)
            *errorOut = "Manifest file does not exist: " + file.getFullPathName();
        return std::nullopt;
    }
    return parseJson(file.loadFileAsString(), errorOut);
}

Result Manifest::saveToFile(const juce::File& file) const
{
    file.getParentDirectory().createDirectory();
    if (!file.replaceWithText(toJson(), false, false, "\n"))
        return Result::fail("Failed to write manifest file: " + file.getFullPathName());
    return Result::success();
}

std::int64_t Manifest::totalSizeBytes(const juce::String& componentFilter) const noexcept
{
    std::int64_t total = 0;
    for (const auto& f : files)
    {
        if (componentFilter.isEmpty() || f.component.equalsIgnoreCase(componentFilter))
            total += juce::jmax<std::int64_t>(0, f.size);
    }
    return total;
}

const ManifestFileEntry* Manifest::findEntry(const juce::String& relativePath) const noexcept
{
    const auto norm = PayloadArchive::normalizeRelativePath(relativePath);
    for (const auto& f : files)
    {
        if (PayloadArchive::normalizeRelativePath(f.path).equalsIgnoreCase(norm))
            return &f;
    }
    return nullptr;
}

juce::String repairFindingToString(RepairFinding finding)
{
    switch (finding)
    {
        case RepairFinding::ok:        return "OK";
        case RepairFinding::missing:   return "Missing";
        case RepairFinding::corrupted: return "Corrupted";
        case RepairFinding::outdated:  return "Outdated";
        case RepairFinding::obsolete:  return "Obsolete";
    }
    return "Unknown";
}

std::vector<RepairDiffItem> diffInstallation(const juce::File& installDir,
                                             const Manifest& target,
                                             const std::optional<Manifest>& installed,
                                             const Callbacks& callbacks,
                                             bool includeDemos)
{
    std::vector<RepairDiffItem> results;
    results.reserve(target.files.size());

    const int totalCount = static_cast<int>(target.files.size());
    int index = 0;
    const double startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;

    for (const auto& entry : target.files)
    {
        callbacks.waitWhilePaused();
        if (callbacks.cancelled())
            break;

        ++index;
        const auto normPath = PayloadArchive::normalizeRelativePath(entry.path);
        if (!includeDemos && entry.component.equalsIgnoreCase("demos"))
            continue;
        if (!PayloadArchive::isSafeRelativePath(normPath))
            continue;

        const auto file = installDir.getChildFile(normPath);
        if (!isPathWithinDirectory(file, installDir))
            continue;

        const double elapsed = juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime;
        const double pct = totalCount > 0 ? (100.0 * static_cast<double>(index) / static_cast<double>(totalCount)) : 100.0;
        callbacks.emitProgress({ pct, 0, 2, "Scanning installation integrity", normPath, elapsed, -1.0, index, totalCount });

        RepairDiffItem item;
        item.relativePath   = normPath;
        item.component      = entry.component;
        item.expectedSha256 = entry.sha256.toLowerCase();
        item.expectedSize   = entry.size;

        if (!file.existsAsFile())
        {
            item.finding = RepairFinding::missing;
            results.push_back(std::move(item));
            continue;
        }

        const auto actualSha = PayloadArchive::computeSha256Hex(file, callbacks);
        if (callbacks.cancelled())
            break;

        item.actualSha256 = actualSha;
        if (actualSha.isNotEmpty() && actualSha.equalsIgnoreCase(item.expectedSha256))
        {
            item.finding = RepairFinding::ok;
        }
        else if (installed.has_value())
        {
            const auto* oldEntry = installed->findEntry(normPath);
            if (oldEntry != nullptr && oldEntry->sha256.equalsIgnoreCase(actualSha)
                && !oldEntry->sha256.equalsIgnoreCase(item.expectedSha256))
            {
                item.finding = RepairFinding::outdated;
            }
            else
            {
                item.finding = RepairFinding::corrupted;
            }
        }
        else
        {
            item.finding = RepairFinding::corrupted;
        }

        results.push_back(std::move(item));
    }

    // Detect obsolete files strictly from the previously installed manifest and strictly inside installDir.
    if (installed.has_value() && !callbacks.cancelled())
    {
        for (const auto& oldEntry : installed->files)
        {
            const auto normPath = PayloadArchive::normalizeRelativePath(oldEntry.path);
            if (!PayloadArchive::isSafeRelativePath(normPath))
                continue;
            if (target.findEntry(normPath) != nullptr)
                continue;

            const auto candidate = installDir.getChildFile(normPath);
            if (!isPathWithinDirectory(candidate, installDir))
                continue;
            if (!candidate.existsAsFile())
                continue;

            RepairDiffItem item;
            item.relativePath = normPath;
            item.component    = oldEntry.component;
            item.finding      = RepairFinding::obsolete;
            results.push_back(std::move(item));
        }
    }

    return results;
}

} // namespace musika::installer
