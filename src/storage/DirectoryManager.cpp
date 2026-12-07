#include "DirectoryManager.h"
#include <algorithm>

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
} // namespace

bool DirectoryManager::isSupportedAudioFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".flac" || ext == ".ogg" || ext == ".aiff" || ext == ".aif";
}

void DirectoryManager::addDirectory(const juce::File& path, DirectoryCategory category, const juce::String& displayName)
{
    for (const auto& dir : directories)
    {
        if (dir.path == path && dir.category == category)
            return;
    }

    ManagedDirectory entry;
    entry.path = path;
    entry.category = category;
    entry.name = displayName.isNotEmpty() ? displayName : path.getFileName();
    directories.push_back(std::move(entry));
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
    indexedSamples.clear();

    for (const auto& dir : directories)
    {
        if (dir.category != DirectoryCategory::Samples || !dir.path.isDirectory())
            continue;

        for (const auto& entry : juce::RangedDirectoryIterator(dir.path, true, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();
            if (isSupportedAudioFile(file))
            {
                IndexedSample sample;
                sample.fileName = file.getFileName();
                sample.file = file;
                sample.extension = file.getFileExtension().toLowerCase();
                sample.sizeBytes = file.getSize();
                indexedSamples.push_back(std::move(sample));
            }
        }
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
