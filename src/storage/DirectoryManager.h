#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace musika::storage
{

enum class DirectoryCategory
{
    Samples,
    Projects,
    Plugins,
    Presets
};

struct ManagedDirectory
{
    juce::String name;
    juce::File path;
    DirectoryCategory category { DirectoryCategory::Samples };
};

struct IndexedSample
{
    juce::String fileName;
    juce::File file;
    juce::String extension;
    int64_t sizeBytes { 0 };
};

/**
 * Manages user-configured directories (Samples, Projects, VST3 Plugins, Presets),
 * indexes supported audio files, and supports fast search filtering & JSON config persistence.
 */
class DirectoryManager
{
public:
    DirectoryManager() = default;

    void addDirectory(const juce::File& path, DirectoryCategory category, const juce::String& displayName = {});
    bool removeDirectory(const juce::File& path);
    const std::vector<ManagedDirectory>& getDirectories() const noexcept { return directories; }

    /** Scans all Samples directories and rebuilds the indexed sample list. */
    void rescanSamples();

    const std::vector<IndexedSample>& getAllSamples() const noexcept { return indexedSamples; }
    std::vector<IndexedSample> searchSamples(const juce::String& query) const;

    bool saveConfig(const juce::File& configFile) const;
    bool loadConfig(const juce::File& configFile);

    static bool isSupportedAudioFile(const juce::File& file);

private:
    std::vector<ManagedDirectory> directories;
    std::vector<IndexedSample> indexedSamples;
};

} // namespace musika::storage
