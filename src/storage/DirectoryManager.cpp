// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "DirectoryManager.h"
#include "UserDataLayout.h"
#include <algorithm>
#include <optional>

namespace musika::storage
{

namespace
{
juce::String categoryToString(DirectoryCategory category)
{
    switch (category)
    {
        case DirectoryCategory::Samples:  return "Samples";
        case DirectoryCategory::Projects: return "Projects";
        case DirectoryCategory::Plugins:  return "Plugins";
        case DirectoryCategory::Presets:  return "Presets";
    }
    return "Samples";
}

DirectoryCategory stringToCategory(const juce::String& str)
{
    if (str == "Projects") return DirectoryCategory::Projects;
    if (str == "Plugins")  return DirectoryCategory::Plugins;
    if (str == "Presets")  return DirectoryCategory::Presets;
    return DirectoryCategory::Samples;
}

juce::StringArray inferTagsForFile(const juce::File& file, DirectoryCategory category, const NfoMetadata& sidecar)
{
    juce::StringArray tags;
    switch (category)
    {
        case DirectoryCategory::Samples:  tags.add("Sample"); break;
        case DirectoryCategory::Projects: tags.add("Project"); break;
        case DirectoryCategory::Plugins:  tags.add("Plugin"); break;
        case DirectoryCategory::Presets:  tags.add("Preset"); break;
    }

    const auto lowerName = (file.getParentDirectory().getFileName() + " " + file.getFileNameWithoutExtension()).toLowerCase();
    if (lowerName.contains("kick") || lowerName.contains("snare") || lowerName.contains("hat")
        || lowerName.contains("clap") || lowerName.contains("drum") || lowerName.contains("perc"))
        tags.addIfNotAlreadyThere("Drums");
    if (lowerName.contains("loop"))
        tags.addIfNotAlreadyThere("Loop");
    if (lowerName.contains("bass") || lowerName.contains("808") || lowerName.contains("sub"))
        tags.addIfNotAlreadyThere("Bass");
    if (lowerName.contains("synth") || lowerName.contains("lead") || lowerName.contains("pad") || lowerName.contains("keys"))
        tags.addIfNotAlreadyThere("Synth");

    for (const auto& tag : sidecar.tags)
        tags.addIfNotAlreadyThere(tag);

    return tags;
}

DirectoryTreeEntry scanDirectoryRecursive(const juce::File& folder, DirectoryCategory category, int depth,
                                          std::vector<IndexedSample>& sampleSink)
{
    DirectoryTreeEntry node;
    node.name = folder.getFileName();
    node.file = folder;
    node.category = category;
    node.kind = DirectoryItemKind::Folder;
    node.modifiedTime = folder.getLastModificationTime();
    node.sidecar = NfoSidecar::parseFile(folder.getParentDirectory().getChildFile(folder.getFileName() + ".nfo"));

    if (depth > 8 || !folder.isDirectory())
        return node;

    std::vector<juce::File> subDirs;
    std::vector<juce::File> files;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*", juce::File::findFilesAndDirectories))
    {
        const auto f = entry.getFile();
        if (f.isHidden())
            continue;
        if (f.isDirectory())
            subDirs.push_back(f);
        else
            files.push_back(f);
    }

    auto naturalSort = [](const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural(b.getFileName()) < 0;
    };
    std::sort(subDirs.begin(), subDirs.end(), naturalSort);
    std::sort(files.begin(), files.end(), naturalSort);

    for (const auto& sub : subDirs)
    {
        auto child = scanDirectoryRecursive(sub, category, depth + 1, sampleSink);
        if (!child.children.empty() || category == DirectoryCategory::Samples || category == DirectoryCategory::Presets
            || category == DirectoryCategory::Projects)
            node.children.push_back(std::move(child));
    }

    for (const auto& f : files)
    {
        std::optional<DirectoryItemKind> kind;
        if (DirectoryManager::isSupportedAudioFile(f))
        {
            kind = DirectoryItemKind::AudioSample;
            if (category == DirectoryCategory::Samples)
                sampleSink.push_back({ f.getFileName(), f, f.getFileExtension().toLowerCase(), f.getSize() });
        }
        else if (DirectoryManager::isSupportedProjectFile(f))
            kind = DirectoryItemKind::ProjectFile;
        else if (DirectoryManager::isSupportedPresetFile(f))
            kind = DirectoryItemKind::PresetFile;

        if (!kind)
            continue;

        DirectoryTreeEntry leaf;
        leaf.name = (*kind == DirectoryItemKind::PresetFile || *kind == DirectoryItemKind::ProjectFile)
            ? f.getFileNameWithoutExtension() : f.getFileName();
        leaf.file = f;
        leaf.category = category;
        leaf.kind = *kind;
        leaf.sizeBytes = f.getSize();
        leaf.modifiedTime = f.getLastModificationTime();
        leaf.sidecar = NfoSidecar::resolveForAsset(f);
        leaf.inferredTags = inferTagsForFile(f, category, leaf.sidecar);
        node.sizeBytes += leaf.sizeBytes;
        node.children.push_back(std::move(leaf));
    }

    return node;
}
} // namespace

bool DirectoryManager::isSupportedAudioFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".flac" || ext == ".ogg" || ext == ".aiff" || ext == ".aif";
}

bool DirectoryManager::isSupportedProjectFile(const juce::File& file)
{
    return file.existsAsFile() && file.getFileExtension().toLowerCase() == ".musika";
}

bool DirectoryManager::isSupportedPresetFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".fst" || ext == ".musikapreset";
}

juce::File DirectoryManager::recordedAudioFolder(const juce::File& projectFile, const juce::File& userDataRoot)
{
    if (projectFile != juce::File())
    {
        const auto parent = projectFile.getParentDirectory();
        if (parent.isDirectory())
            return parent.getChildFile("Audio").getChildFile("Recorded");
    }
    const auto base = userDataRoot != juce::File() ? userDataRoot : UserDataLayout::defaultRoot();
    return base.getChildFile("Audio").getChildFile("Recorded");
}

bool DirectoryManager::addDirectory(const juce::File& path, DirectoryCategory category, const juce::String& displayName)
{
    if (directories.size() >= maxDirectories)
        return false;

    for (const auto& dir : directories)
    {
        if (dir.path == path && dir.category == category)
            return false;
    }

    ManagedDirectory entry;
    entry.path = path;
    entry.category = category;
    entry.name = displayName.isNotEmpty() ? displayName : path.getFileName();
    directories.push_back(std::move(entry));
    return true;
}

void DirectoryManager::setDirectories(std::vector<ManagedDirectory> next)
{
    std::vector<ManagedDirectory> cleaned;
    cleaned.reserve(std::min(next.size(), maxDirectories));
    for (auto& entry : next)
    {
        if (cleaned.size() >= maxDirectories)
            break;
        if (entry.path == juce::File())
            continue;
        const bool duplicate = std::any_of(cleaned.begin(), cleaned.end(), [&entry](const ManagedDirectory& existing)
        {
            return existing.path == entry.path && existing.category == entry.category;
        });
        if (duplicate)
            continue;
        if (entry.name.trim().isEmpty())
            entry.name = entry.path.getFileName();
        cleaned.push_back(std::move(entry));
    }
    directories = std::move(cleaned);
}

bool DirectoryManager::removeDirectory(const juce::File& path)
{
    const auto oldSize = directories.size();
    directories.erase(
        std::remove_if(directories.begin(), directories.end(),
                       [&path](const ManagedDirectory& d) { return d.path == path; }),
        directories.end());
    return directories.size() != oldSize;
}

void DirectoryManager::rescanSamples()
{
    rescanAll();
}

void DirectoryManager::rescanAll()
{
    indexedSamples.clear();
    directoryTrees.clear();

    for (const auto& dir : directories)
    {
        if (!dir.path.isDirectory())
            continue;

        auto root = scanDirectoryRecursive(dir.path, dir.category, 0, indexedSamples);
        if (dir.name.isNotEmpty())
            root.name = dir.name;
        directoryTrees.push_back(std::move(root));
    }
}

std::vector<IndexedSample> DirectoryManager::searchSamples(const juce::String& query) const
{
    if (query.trim().isEmpty())
        return indexedSamples;

    const auto lowerQuery = query.trim().toLowerCase();
    std::vector<IndexedSample> results;

    for (const auto& sample : indexedSamples)
    {
        if (sample.fileName.toLowerCase().contains(lowerQuery))
            results.push_back(sample);
    }

    return results;
}

bool DirectoryManager::saveConfig(const juce::File& configFile) const
{
    auto* root = new juce::DynamicObject();
    juce::Array<juce::var> dirArray;

    for (const auto& dir : directories)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("name", dir.name);
        obj->setProperty("path", dir.path.getFullPathName());
        obj->setProperty("category", categoryToString(dir.category));
        dirArray.add(juce::var(obj));
    }

    root->setProperty("directories", dirArray);
    const juce::var rootVar(root);

    configFile.getParentDirectory().createDirectory();
    return configFile.replaceWithText(juce::JSON::toString(rootVar));
}

bool DirectoryManager::loadConfig(const juce::File& configFile)
{
    if (!configFile.existsAsFile())
        return false;

    const auto parsed = juce::JSON::parse(configFile);
    if (!parsed.isObject())
        return false;

    const auto directoryList = parsed.getProperty("directories", {});
    const auto* dirArray = directoryList.getArray();
    if (dirArray == nullptr)
        return false;

    directories.clear();
    for (const auto& item : *dirArray)
    {
        if (!item.isObject())
            continue;

        const auto pathStr = item.getProperty("path", "").toString();
        const auto nameStr = item.getProperty("name", "").toString();
        const auto catStr = item.getProperty("category", "Samples").toString();

        if (pathStr.isNotEmpty())
            addDirectory(juce::File(pathStr), stringToCategory(catStr), nameStr);
    }

    return true;
}

} // namespace musika::storage
