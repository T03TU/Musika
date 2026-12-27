// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Project.h"
#include "../engine/ProjectHistory.h"
#include "../plugins/PluginManager.h"
#include "../storage/DirectoryManager.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace musika::ui
{

enum class NodeKind
{
    projectRoot,
    historyItem,
    dawCategory,
    recentFolder,
    directoryFolder,
    pluginEntry,
    pluginPreset,
    audioSample,
    projectFile,
    midiRouteItem,
    automatableParam,
    initializedControl
};

enum class IconType
{
    projectFolder,
    historyFolder,
    undoArrow,
    note,
    plug,
    keys,
    knob,
    waveform,
    recentFolder,
    folder,
    gear,
    projectFile
};

enum class AccentRole
{
    normal,
    coral,
    mint,
    muted,
    amber
};

enum class TabId : int
{
    all = 0,
    project,
    plugins,
    presets,
    sounds,
    starred,
    count
};

enum class WatermarkType
{
    backupFolder,
    synthPlugin,
    projectTree,
    audioWave
};

struct AudioStats
{
    double sampleRateHz { 0.0 };
    int bitDepth { 0 };
    double durationSeconds { 0.0 };
    int numChannels { 0 };
};

struct InspectorMetadata
{
    juce::String title;
    juce::String dateModified;
    juce::String sizeFormatted;
    juce::String fullPath;
    WatermarkType watermark { WatermarkType::projectTree };
    std::optional<AudioStats> audioStats;
};

enum class PayloadKind
{
    none,
    audioFile,
    instrument,
    effect,
    pattern,
    preset,
    projectFile,
    automationClip
};

struct BuiltInGenerator
{
    engine::ProcessorKind kind;
    const char* name;
    const char* nodeId;
    const char* thumbnail;
    const char* payload;
};

inline constexpr BuiltInGenerator basicSynth { engine::ProcessorKind::tone, "Basic Synth",
    "plugin:builtin:basic_synth", "builtin:basic_synth", "builtin:tone" };
inline constexpr BuiltInGenerator hexionSynth { engine::ProcessorKind::hexion, "Hexion",
    "plugin:builtin:hexion", "builtin:hexion", "builtin:hexion" };
inline constexpr BuiltInGenerator octaformSynth { engine::ProcessorKind::octaform, "OCTAFORM",
    "plugin:builtin:octaform", "builtin:octaform", "builtin:octaform" };
inline constexpr BuiltInGenerator kinetikSynth { engine::ProcessorKind::kinetik, "KINETIK",
    "plugin:builtin:kinetik", "builtin:kinetik", "builtin:kinetik" };
inline constexpr std::array builtInGenerators { basicSynth, hexionSynth, octaformSynth, kinetikSynth };

struct DragPayload
{
    PayloadKind kind { PayloadKind::none };
    juce::String value;

    bool isDraggable() const noexcept { return kind != PayloadKind::none && value.isNotEmpty(); }
    juce::String toDragDescription() const;
};

struct BrowserNode
{
    juce::String id;
    juce::String parentId;
    juce::String label;
    juce::String lowerLabel;
    NodeKind kind { NodeKind::directoryFolder };
    IconType icon { IconType::folder };
    AccentRole accent { AccentRole::normal };
    bool isGroupBox { false };
    bool hasThumbnail { false };
    juce::String thumbnailKey;
    juce::File thumbnailFile;
    juce::File sourceFile;
    juce::StringArray tags;
    bool starred { false };
    DragPayload payload;

    int patternId { 0 };
    int channelId { 0 };
    int busIndex { -1 };
    int effectSlot { -1 };
    int automationChannelId { 0 };
    std::optional<engine::AutomationTarget> automationTarget;
    std::uint64_t historyRevision { 0 };

    InspectorMetadata metadata;
    std::vector<BrowserNode> children;
};

struct BrowserTabConfig
{
    TabId id { TabId::all };
    juce::String label;
    bool showThumbnails { true };
    bool onlyStarred { false };
    juce::StringArray lockedTags;
    std::set<juce::String> expandedNodeIds;
    int scrollOffsetY { 0 };
};

struct FlattenedRow
{
    const BrowserNode* node { nullptr };
    int depth { 0 };
    int topY { 0 };
    int height { 23 };
    bool isExpanded { false };
    bool hasChildren { false };
    bool isLastChild { false };
    bool inRecessedGroup { false };
    bool showThumbnail { false };
    std::uint32_t ancestorContinuationMask { 0 };
};

struct BrowserLayoutSolver
{
    std::vector<FlattenedRow> rows;
    int totalHeight { 0 };

    /** O(log N) binary-search viewport culling returning [firstIndex, endIndex). */
    std::pair<int, int> visibleRange(int scrollY, int viewportHeight) const noexcept;

    /** O(log N) hit test returning the row index at content coordinate y, or -1. */
    int rowIndexAtY(int y) const noexcept;
};

struct RecentEntry
{
    juce::String id;
    juce::String label;
    NodeKind kind { NodeKind::audioSample };
    IconType icon { IconType::waveform };
    juce::String thumbnailKey;
    juce::File thumbnailFile;
    juce::File sourceFile;
    DragPayload payload;
    juce::StringArray tags;
    juce::Time lastUsed;
};

class BrowserStateStore
{
public:
    BrowserStateStore();

    std::array<BrowserTabConfig, static_cast<std::size_t>(TabId::count)>& tabs() noexcept { return tabConfigs; }
    const std::array<BrowserTabConfig, static_cast<std::size_t>(TabId::count)>& tabs() const noexcept { return tabConfigs; }

    BrowserTabConfig& tab(TabId id) noexcept { return tabConfigs[static_cast<std::size_t>(id)]; }
    const BrowserTabConfig& tab(TabId id) const noexcept { return tabConfigs[static_cast<std::size_t>(id)]; }

    bool isStarred(const juce::String& nodeId) const;
    bool toggleStarred(const juce::String& nodeId);
    const std::set<juce::String>& starredIds() const noexcept { return starred; }

    void recordRecent(RecentEntry entry);
    const std::vector<RecentEntry>& recentEntries() const noexcept { return recents; }

    void resetTab(TabId id);
    void resetAll();
    bool save(const juce::File& file) const;
    bool load(const juce::File& file);

    static juce::String tabName(TabId id);

private:
    static BrowserTabConfig makeDefaultTab(TabId id);

    std::array<BrowserTabConfig, static_cast<std::size_t>(TabId::count)> tabConfigs;
    std::set<juce::String> starred;
    std::vector<RecentEntry> recents;
};

class BrowserFilterPipeline
{
public:
    static constexpr int rootRowHeight = 26;
    static constexpr int standardRowHeight = 23;
    static constexpr int thumbnailRowHeight = 88;

    static bool nodeAllowedInTab(const BrowserNode& node, const BrowserTabConfig& tab);

    static BrowserLayoutSolver buildLayout(const std::vector<BrowserNode>& roots,
                                           const BrowserTabConfig& tab,
                                           const juce::String& searchQuery,
                                           const juce::String& activeTag);

    static const BrowserNode* findNodeById(const std::vector<BrowserNode>& roots, const juce::String& id);
    static juce::StringArray collectAllTags(const std::vector<BrowserNode>& roots);
};

class BrowserTreeBuilder
{
public:
    struct DawSnapshot
    {
        const engine::Project* project { nullptr };
        const engine::ProjectHistory* history { nullptr };
        const plugins::PluginManager* plugins { nullptr };
        const std::vector<engine::MidiLink>* globalMidiLinks { nullptr };
        juce::File projectFile;
        juce::File backupDirectory;
        juce::String backupProjectName;
    };

    static std::vector<BrowserNode> buildRoots(const storage::DirectoryManager& directoryManager,
                                               const DawSnapshot& daw,
                                               const BrowserStateStore& state);

    static juce::String formatByteSize(int64_t bytes);
    static juce::String formatTimestamp(juce::Time time);
};

} // namespace musika::ui
