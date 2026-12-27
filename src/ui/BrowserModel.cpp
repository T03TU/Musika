// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "BrowserModel.h"
#include "../storage/BackupStore.h"
#include <algorithm>

namespace musika::ui
{
namespace
{
constexpr std::size_t maxRecentItems = 24;

juce::String payloadKindToString(PayloadKind kind)
{
    switch (kind)
    {
        case PayloadKind::audioFile:   return "audioFile";
        case PayloadKind::instrument:  return "instrument";
        case PayloadKind::effect:      return "effect";
        case PayloadKind::pattern:     return "pattern";
        case PayloadKind::preset:         return "preset";
        case PayloadKind::projectFile:    return "projectFile";
        case PayloadKind::automationClip: return "automationClip";
        case PayloadKind::none:           break;
    }
    return "none";
}

PayloadKind stringToPayloadKind(const juce::String& s)
{
    if (s == "audioFile")      return PayloadKind::audioFile;
    if (s == "instrument")     return PayloadKind::instrument;
    if (s == "effect")         return PayloadKind::effect;
    if (s == "pattern")        return PayloadKind::pattern;
    if (s == "preset")         return PayloadKind::preset;
    if (s == "projectFile")    return PayloadKind::projectFile;
    if (s == "automationClip") return PayloadKind::automationClip;
    return PayloadKind::none;
}

juce::String nodeKindToString(NodeKind kind)
{
    switch (kind)
    {
        case NodeKind::projectRoot:        return "projectRoot";
        case NodeKind::historyItem:        return "historyItem";
        case NodeKind::dawCategory:        return "dawCategory";
        case NodeKind::recentFolder:       return "recentFolder";
        case NodeKind::directoryFolder:    return "directoryFolder";
        case NodeKind::pluginEntry:        return "pluginEntry";
        case NodeKind::pluginPreset:       return "pluginPreset";
        case NodeKind::audioSample:        return "audioSample";
        case NodeKind::projectFile:        return "projectFile";
        case NodeKind::midiRouteItem:      return "midiRouteItem";
        case NodeKind::automatableParam:   return "automatableParam";
        case NodeKind::initializedControl: return "initializedControl";
    }
    return "audioSample";
}

NodeKind stringToNodeKind(const juce::String& s)
{
    if (s == "projectRoot")        return NodeKind::projectRoot;
    if (s == "historyItem")        return NodeKind::historyItem;
    if (s == "dawCategory")        return NodeKind::dawCategory;
    if (s == "recentFolder")       return NodeKind::recentFolder;
    if (s == "directoryFolder")    return NodeKind::directoryFolder;
    if (s == "pluginEntry")        return NodeKind::pluginEntry;
    if (s == "pluginPreset")       return NodeKind::pluginPreset;
    if (s == "projectFile")        return NodeKind::projectFile;
    if (s == "midiRouteItem")      return NodeKind::midiRouteItem;
    if (s == "automatableParam")   return NodeKind::automatableParam;
    if (s == "initializedControl") return NodeKind::initializedControl;
    return NodeKind::audioSample;
}

IconType iconForNodeKind(NodeKind kind)
{
    switch (kind)
    {
        case NodeKind::projectRoot:        return IconType::projectFolder;
        case NodeKind::historyItem:        return IconType::undoArrow;
        case NodeKind::dawCategory:        return IconType::folder;
        case NodeKind::recentFolder:       return IconType::recentFolder;
        case NodeKind::directoryFolder:    return IconType::folder;
        case NodeKind::pluginEntry:        return IconType::keys;
        case NodeKind::pluginPreset:       return IconType::gear;
        case NodeKind::audioSample:        return IconType::waveform;
        case NodeKind::projectFile:        return IconType::projectFile;
        case NodeKind::midiRouteItem:      return IconType::knob;
        case NodeKind::automatableParam:   return IconType::knob;
        case NodeKind::initializedControl: return IconType::knob;
    }
    return IconType::folder;
}

bool nodeHasTag(const BrowserNode& node, const juce::String& tag)
{
    if (tag.isEmpty())
        return true;
    for (const auto& t : node.tags)
        if (t.equalsIgnoreCase(tag))
            return true;
    return false;
}

bool nodeMatchesSearch(const BrowserNode& node, const juce::String& lowerQuery)
{
    if (lowerQuery.isEmpty())
        return true;
    if (node.lowerLabel.contains(lowerQuery))
        return true;
    for (const auto& t : node.tags)
        if (t.toLowerCase().contains(lowerQuery))
            return true;
    return false;
}

struct FilteredRef
{
    const BrowserNode* node { nullptr };
    bool forceExpand { false };
    std::vector<FilteredRef> children;
};

std::optional<FilteredRef> filterSubtree(const BrowserNode& node,
                                         const BrowserTabConfig& tab,
                                         const juce::String& lowerQuery,
                                         const juce::String& activeTag)
{
    const bool hasQueryOrTag = lowerQuery.isNotEmpty() || activeTag.isNotEmpty() || !tab.lockedTags.isEmpty();

    std::vector<FilteredRef> matchingChildren;
    for (const auto& child : node.children)
    {
        if (auto filtered = filterSubtree(child, tab, lowerQuery, activeTag))
            matchingChildren.push_back(std::move(*filtered));
    }

    bool selfMatchesTab = BrowserFilterPipeline::nodeAllowedInTab(node, tab);
    if (tab.onlyStarred && !node.starred)
        selfMatchesTab = false;

    bool selfMatchesLockedTags = true;
    for (const auto& locked : tab.lockedTags)
        if (!nodeHasTag(node, locked))
            selfMatchesLockedTags = false;

    const bool selfMatchesActiveTag = nodeHasTag(node, activeTag);
    const bool selfMatchesQuery = nodeMatchesSearch(node, lowerQuery);
    const bool selfMatch = selfMatchesTab && selfMatchesLockedTags && selfMatchesActiveTag && selfMatchesQuery;

    // Container nodes should surface when any descendant matches, even if the container itself doesn't match the leaf predicate.
    const bool isContainer = !node.children.empty() || node.kind == NodeKind::projectRoot
        || node.kind == NodeKind::recentFolder || node.kind == NodeKind::directoryFolder
        || node.kind == NodeKind::dawCategory;

    if (!matchingChildren.empty())
    {
        FilteredRef ref;
        ref.node = &node;
        ref.forceExpand = hasQueryOrTag || tab.onlyStarred;
        ref.children = std::move(matchingChildren);
        return ref;
    }

    if (selfMatch && (!tab.onlyStarred || node.starred))
    {
        if (hasQueryOrTag && isContainer && !node.children.empty() && !selfMatchesQuery)
            return std::nullopt;
        FilteredRef ref;
        ref.node = &node;
        ref.forceExpand = false;
        return ref;
    }

    return std::nullopt;
}

void flattenFiltered(const std::vector<FilteredRef>& refs,
                     int depth,
                     bool inRecessedGroup,
                     std::uint32_t continuationMask,
                     const BrowserTabConfig& tab,
                     BrowserLayoutSolver& solver)
{
    for (std::size_t i = 0; i < refs.size(); ++i)
    {
        const auto& ref = refs[i];
        const auto* node = ref.node;
        const bool isLast = (i + 1 == refs.size());
        const bool hasChildren = !ref.children.empty();
        const bool expanded = hasChildren && (ref.forceExpand || tab.expandedNodeIds.count(node->id) > 0);
        const bool groupActive = inRecessedGroup || (depth == 0 && node->isGroupBox);
        const bool showThumb = tab.showThumbnails && node->hasThumbnail && depth > 0;

        int rowHeight = BrowserFilterPipeline::standardRowHeight;
        if (depth == 0)
            rowHeight = BrowserFilterPipeline::rootRowHeight;
        else if (showThumb)
            rowHeight = BrowserFilterPipeline::thumbnailRowHeight;

        FlattenedRow row;
        row.node = node;
        row.depth = depth;
        row.topY = solver.totalHeight;
        row.height = rowHeight;
        row.isExpanded = expanded;
        row.hasChildren = hasChildren;
        row.isLastChild = isLast;
        row.inRecessedGroup = groupActive;
        row.showThumbnail = showThumb;
        row.ancestorContinuationMask = continuationMask;

        solver.rows.push_back(row);
        solver.totalHeight += rowHeight;

        if (expanded)
        {
            std::uint32_t nextMask = continuationMask;
            if (depth > 0 && depth < 31 && !isLast)
                nextMask |= (1u << static_cast<unsigned>(depth));
            flattenFiltered(ref.children, depth + 1, groupActive, nextMask, tab, solver);
        }
    }
}

void convertDirectoryEntry(const storage::DirectoryTreeEntry& entry,
                           const juce::String& parentId,
                           const BrowserStateStore& state,
                           BrowserNode& out)
{
    out.id = "fs:" + entry.file.getFullPathName();
    out.parentId = parentId;
    out.label = entry.name;
    out.lowerLabel = out.label.toLowerCase();
    out.sourceFile = entry.file;
    out.tags = entry.inferredTags;
    out.starred = state.isStarred(out.id);

    out.metadata.title = entry.file.getFileName();
    out.metadata.dateModified = BrowserTreeBuilder::formatTimestamp(entry.modifiedTime);
    out.metadata.sizeFormatted = BrowserTreeBuilder::formatByteSize(entry.sizeBytes);
    out.metadata.fullPath = entry.file.getFullPathName();

    switch (entry.kind)
    {
        case storage::DirectoryItemKind::Folder:
            out.kind = NodeKind::directoryFolder;
            out.icon = IconType::folder;
            out.metadata.watermark = WatermarkType::backupFolder;
            if (entry.category == storage::DirectoryCategory::Samples)
                out.tags.addIfNotAlreadyThere("Sample");
            else if (entry.category == storage::DirectoryCategory::Presets)
                out.tags.addIfNotAlreadyThere("Preset");
            else if (entry.category == storage::DirectoryCategory::Projects)
                out.tags.addIfNotAlreadyThere("Project");
            else if (entry.category == storage::DirectoryCategory::Plugins)
                out.tags.addIfNotAlreadyThere("Plugin");
            break;
        case storage::DirectoryItemKind::AudioSample:
            out.kind = NodeKind::audioSample;
            out.icon = IconType::waveform;
            out.payload = { PayloadKind::audioFile, entry.file.getFullPathName() };
            out.metadata.watermark = WatermarkType::audioWave;
            out.tags.addIfNotAlreadyThere("Sample");
            break;
        case storage::DirectoryItemKind::ProjectFile:
            out.kind = NodeKind::projectFile;
            out.icon = IconType::projectFile;
            out.payload = { PayloadKind::projectFile, entry.file.getFullPathName() };
            out.metadata.watermark = WatermarkType::projectTree;
            out.tags.addIfNotAlreadyThere("Project");
            break;
        case storage::DirectoryItemKind::PresetFile:
            out.kind = NodeKind::pluginPreset;
            out.icon = IconType::gear;
            out.payload = { PayloadKind::preset, entry.file.getFullPathName() };
            out.metadata.watermark = WatermarkType::synthPlugin;
            out.tags.addIfNotAlreadyThere("Preset");
            if (entry.sidecar.bitmapFile.existsAsFile())
            {
                out.hasThumbnail = true;
                out.thumbnailFile = entry.sidecar.bitmapFile;
                out.thumbnailKey = "file:" + entry.sidecar.bitmapFile.getFullPathName();
            }
            break;
    }

    for (const auto& child : entry.children)
    {
        BrowserNode childNode;
        convertDirectoryEntry(child, out.id, state, childNode);
        out.children.push_back(std::move(childNode));
    }
}

void collectTagsRecursive(const std::vector<BrowserNode>& nodes, juce::StringArray& out)
{
    for (const auto& node : nodes)
    {
        for (const auto& t : node.tags)
            out.addIfNotAlreadyThere(t);
        if (!node.children.empty())
            collectTagsRecursive(node.children, out);
    }
}
} // namespace

juce::String DragPayload::toDragDescription() const
{
    switch (kind)
    {
        case PayloadKind::audioFile:   return "musika-file:" + value;
        case PayloadKind::instrument:  return "musika-instrument:" + value;
        case PayloadKind::effect:      return "musika-effect:" + value;
        case PayloadKind::pattern:     return "musika-pattern:" + value;
        case PayloadKind::preset:         return "musika-preset:" + value;
        case PayloadKind::projectFile:    return "musika-project:" + value;
        case PayloadKind::automationClip: return "musika-automation:" + value;
        case PayloadKind::none:           break;
    }
    return {};
}

std::pair<int, int> BrowserLayoutSolver::visibleRange(int scrollY, int viewportHeight) const noexcept
{
    if (rows.empty() || viewportHeight <= 0)
        return { 0, 0 };

    const int viewTop = std::max(0, scrollY);
    const int viewBottom = viewTop + viewportHeight;

    // First row whose bottom (topY + height) > viewTop
    const auto firstIt = std::lower_bound(rows.begin(), rows.end(), viewTop,
        [](const FlattenedRow& row, int y) { return (row.topY + row.height) <= y; });

    if (firstIt == rows.end())
        return { 0, 0 };

    // First row whose topY >= viewBottom
    const auto endIt = std::lower_bound(firstIt, rows.end(), viewBottom,
        [](const FlattenedRow& row, int y) { return row.topY < y; });

    return { static_cast<int>(firstIt - rows.begin()), static_cast<int>(endIt - rows.begin()) };
}

int BrowserLayoutSolver::rowIndexAtY(int y) const noexcept
{
    if (rows.empty() || y < 0 || y >= totalHeight)
        return -1;

    const auto it = std::upper_bound(rows.begin(), rows.end(), y,
        [](int targetY, const FlattenedRow& row) { return targetY < row.topY; });

    if (it == rows.begin())
        return -1;

    const int idx = static_cast<int>((it - rows.begin()) - 1);
    const auto& row = rows[static_cast<std::size_t>(idx)];
    return (y >= row.topY && y < row.topY + row.height) ? idx : -1;
}

BrowserStateStore::BrowserStateStore()
{
    for (int i = 0; i < static_cast<int>(TabId::count); ++i)
        tabConfigs[static_cast<std::size_t>(i)] = makeDefaultTab(static_cast<TabId>(i));
}

juce::String BrowserStateStore::tabName(TabId id)
{
    switch (id)
    {
        case TabId::all:     return "ALL";
        case TabId::project: return "PROJECT";
        case TabId::plugins: return "PLUGINS";
        case TabId::presets: return "PRESETS";
        case TabId::sounds:  return "SOUNDS";
        case TabId::starred: return "STARRED";
        case TabId::count:   break;
    }
    return "ALL";
}

BrowserTabConfig BrowserStateStore::makeDefaultTab(TabId id)
{
    BrowserTabConfig cfg;
    cfg.id = id;
    cfg.label = tabName(id);
    cfg.showThumbnails = true;
    cfg.onlyStarred = (id == TabId::starred);

    cfg.expandedNodeIds.insert("current-project");
    cfg.expandedNodeIds.insert("current-project/history");
    cfg.expandedNodeIds.insert("recent-files");

    if (id == TabId::plugins)
    {
        cfg.expandedNodeIds.insert("plugins-root");
        cfg.expandedNodeIds.insert("plugins-root/generators");
        cfg.expandedNodeIds.insert("plugins-root/effects");
    }
    else if (id == TabId::project)
    {
        cfg.expandedNodeIds.insert("current-project/patterns");
        cfg.expandedNodeIds.insert("current-project/generators");
    }
    return cfg;
}

void BrowserStateStore::resetTab(TabId id)
{
    tabConfigs[static_cast<std::size_t>(id)] = makeDefaultTab(id);
}

void BrowserStateStore::resetAll()
{
    for (int i = 0; i < static_cast<int>(TabId::count); ++i)
        resetTab(static_cast<TabId>(i));
    starred.clear();
    recents.clear();
}

bool BrowserStateStore::isStarred(const juce::String& nodeId) const
{
    return starred.count(nodeId) > 0;
}

bool BrowserStateStore::toggleStarred(const juce::String& nodeId)
{
    if (nodeId.isEmpty())
        return false;
    if (starred.count(nodeId) > 0)
    {
        starred.erase(nodeId);
        return false;
    }
    starred.insert(nodeId);
    return true;
}

void BrowserStateStore::recordRecent(RecentEntry entry)
{
    if (entry.id.isEmpty() || entry.label.isEmpty())
        return;

    recents.erase(std::remove_if(recents.begin(), recents.end(),
        [&](const RecentEntry& item) { return item.id == entry.id; }), recents.end());

    if (entry.lastUsed == juce::Time())
        entry.lastUsed = juce::Time::getCurrentTime();

    recents.insert(recents.begin(), std::move(entry));
    if (recents.size() > maxRecentItems)
        recents.resize(maxRecentItems);
}

bool BrowserStateStore::save(const juce::File& file) const
{
    auto* root = new juce::DynamicObject();

    juce::Array<juce::var> starredArr;
    for (const auto& id : starred)
        starredArr.add(id);
    root->setProperty("starred", starredArr);

    juce::Array<juce::var> recentsArr;
    for (const auto& item : recents)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("id", item.id);
        obj->setProperty("label", item.label);
        obj->setProperty("kind", nodeKindToString(item.kind));
        obj->setProperty("thumbnailKey", item.thumbnailKey);
        obj->setProperty("thumbnailFile", item.thumbnailFile.getFullPathName());
        obj->setProperty("sourceFile", item.sourceFile.getFullPathName());
        obj->setProperty("payloadKind", payloadKindToString(item.payload.kind));
        obj->setProperty("payloadValue", item.payload.value);
        obj->setProperty("lastUsedMs", item.lastUsed.toMilliseconds());

        juce::Array<juce::var> tagArr;
        for (const auto& t : item.tags)
            tagArr.add(t);
        obj->setProperty("tags", tagArr);
        recentsArr.add(juce::var(obj));
    }
    root->setProperty("recents", recentsArr);

    juce::Array<juce::var> tabsArr;
    for (const auto& cfg : tabConfigs)
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("id", static_cast<int>(cfg.id));
        obj->setProperty("showThumbnails", cfg.showThumbnails);
        obj->setProperty("scrollOffsetY", cfg.scrollOffsetY);

        juce::Array<juce::var> expandedArr;
        for (const auto& expId : cfg.expandedNodeIds)
            expandedArr.add(expId);
        obj->setProperty("expanded", expandedArr);

        juce::Array<juce::var> lockedArr;
        for (const auto& t : cfg.lockedTags)
            lockedArr.add(t);
        obj->setProperty("lockedTags", lockedArr);

        tabsArr.add(juce::var(obj));
    }
    root->setProperty("tabs", tabsArr);

    file.getParentDirectory().createDirectory();
    return file.replaceWithText(juce::JSON::toString(juce::var(root)));
}

bool BrowserStateStore::load(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isObject())
        return false;

    starred.clear();
    if (const auto* arr = parsed.getProperty("starred", {}).getArray())
        for (const auto& v : *arr)
            if (const auto s = v.toString(); s.isNotEmpty())
                starred.insert(s);

    recents.clear();
    if (const auto* arr = parsed.getProperty("recents", {}).getArray())
    {
        for (const auto& v : *arr)
        {
            if (!v.isObject())
                continue;
            RecentEntry entry;
            entry.id = v.getProperty("id", "").toString();
            entry.label = v.getProperty("label", "").toString();
            entry.kind = stringToNodeKind(v.getProperty("kind", "audioSample").toString());
            entry.icon = iconForNodeKind(entry.kind);
            entry.thumbnailKey = v.getProperty("thumbnailKey", "").toString();
            if (const auto tf = v.getProperty("thumbnailFile", "").toString(); tf.isNotEmpty())
                entry.thumbnailFile = juce::File(tf);
            if (const auto sf = v.getProperty("sourceFile", "").toString(); sf.isNotEmpty())
                entry.sourceFile = juce::File(sf);
            entry.payload.kind = stringToPayloadKind(v.getProperty("payloadKind", "none").toString());
            entry.payload.value = v.getProperty("payloadValue", "").toString();
            entry.lastUsed = juce::Time(static_cast<juce::int64>(v.getProperty("lastUsedMs", 0)));
            if (const auto* tagArr = v.getProperty("tags", {}).getArray())
                for (const auto& tv : *tagArr)
                    entry.tags.addIfNotAlreadyThere(tv.toString());

            if (entry.id.isNotEmpty() && entry.label.isNotEmpty())
                recents.push_back(std::move(entry));
        }
    }

    if (const auto* arr = parsed.getProperty("tabs", {}).getArray())
    {
        for (const auto& v : *arr)
        {
            if (!v.isObject())
                continue;
            const int idVal = static_cast<int>(v.getProperty("id", -1));
            if (idVal < 0 || idVal >= static_cast<int>(TabId::count))
                continue;
            auto& cfg = tabConfigs[static_cast<std::size_t>(idVal)];
            cfg.showThumbnails = static_cast<bool>(v.getProperty("showThumbnails", true));
            cfg.scrollOffsetY = static_cast<int>(v.getProperty("scrollOffsetY", 0));

            if (const auto* expArr = v.getProperty("expanded", {}).getArray())
            {
                cfg.expandedNodeIds.clear();
                for (const auto& ev : *expArr)
                    cfg.expandedNodeIds.insert(ev.toString());
            }
            if (const auto* lockedArr = v.getProperty("lockedTags", {}).getArray())
            {
                cfg.lockedTags.clear();
                for (const auto& lv : *lockedArr)
                    cfg.lockedTags.addIfNotAlreadyThere(lv.toString());
            }
        }
    }

    return true;
}

bool BrowserFilterPipeline::nodeAllowedInTab(const BrowserNode& node, const BrowserTabConfig& tab)
{
    switch (tab.id)
    {
        case TabId::all:
            return true;
        case TabId::project:
            return node.kind == NodeKind::projectRoot || node.kind == NodeKind::historyItem
                || node.kind == NodeKind::dawCategory || node.kind == NodeKind::midiRouteItem
                || node.kind == NodeKind::automatableParam || node.kind == NodeKind::initializedControl
                || node.kind == NodeKind::projectFile
                || node.parentId.startsWith("current-project");
        case TabId::plugins:
            return node.kind == NodeKind::pluginEntry || node.id == "plugins-root"
                || node.parentId.startsWith("plugins-root");
        case TabId::presets:
            return node.kind == NodeKind::pluginPreset || node.kind == NodeKind::pluginEntry;
        case TabId::sounds:
            return node.kind == NodeKind::audioSample;
        case TabId::starred:
            return node.starred;
        case TabId::count:
            break;
    }
    return true;
}

BrowserLayoutSolver BrowserFilterPipeline::buildLayout(const std::vector<BrowserNode>& roots,
                                                       const BrowserTabConfig& tab,
                                                       const juce::String& searchQuery,
                                                       const juce::String& activeTag)
{
    const auto lowerQuery = searchQuery.trim().toLowerCase();
    std::vector<FilteredRef> filteredRoots;
    filteredRoots.reserve(roots.size());

    for (const auto& root : roots)
    {
        if (auto ref = filterSubtree(root, tab, lowerQuery, activeTag))
            filteredRoots.push_back(std::move(*ref));
    }

    BrowserLayoutSolver solver;
    flattenFiltered(filteredRoots, 0, false, 0u, tab, solver);
    return solver;
}

const BrowserNode* BrowserFilterPipeline::findNodeById(const std::vector<BrowserNode>& roots, const juce::String& id)
{
    for (const auto& node : roots)
    {
        if (node.id == id)
            return &node;
        if (const auto* found = findNodeById(node.children, id))
            return found;
    }
    return nullptr;
}

juce::StringArray BrowserFilterPipeline::collectAllTags(const std::vector<BrowserNode>& roots)
{
    juce::StringArray tags;
    collectTagsRecursive(roots, tags);
    tags.sort(true);
    return tags;
}

juce::String BrowserTreeBuilder::formatByteSize(int64_t bytes)
{
    if (bytes <= 0)
        return "0 B";
    if (bytes < 1024)
        return juce::String(bytes) + " B";
    const double kb = static_cast<double>(bytes) / 1024.0;
    if (kb < 1024.0)
        return juce::String(kb, 2) + " KB";
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return juce::String(mb, 2) + " MB";
    return juce::String(mb / 1024.0, 2) + " GB";
}

juce::String BrowserTreeBuilder::formatTimestamp(juce::Time time)
{
    if (time == juce::Time())
        return "Live Session";
    return time.formatted("%m/%d/%Y %I:%M:%S %p");
}

std::vector<BrowserNode> BrowserTreeBuilder::buildRoots(const storage::DirectoryManager& directoryManager,
                                                        const DawSnapshot& daw,
                                                        const BrowserStateStore& state)
{
    std::vector<BrowserNode> roots;
    const auto nowText = formatTimestamp(juce::Time::getCurrentTime());

    // -------------------------------------------------------------------------
    // 1. Virtual Root: "Current project" (Recessed Group Container, Coral)
    // -------------------------------------------------------------------------
    BrowserNode currentProject;
    currentProject.id = "current-project";
    currentProject.label = "Current project";
    currentProject.lowerLabel = "current project";
    currentProject.kind = NodeKind::projectRoot;
    currentProject.icon = IconType::projectFolder;
    currentProject.accent = AccentRole::coral;
    currentProject.isGroupBox = true;
    currentProject.tags = { "Project" };
    currentProject.starred = state.isStarred(currentProject.id);
    currentProject.metadata = {
        daw.projectFile != juce::File() ? daw.projectFile.getFileName() : "Current project (Untitled)",
        daw.projectFile != juce::File() ? formatTimestamp(daw.projectFile.getLastModificationTime()) : nowText,
        daw.projectFile != juce::File() ? formatByteSize(daw.projectFile.getSize()) : "In-Memory DAW State",
        daw.projectFile != juce::File() ? daw.projectFile.getFullPathName() : "DAW://ActiveSession/CurrentProject/",
        WatermarkType::projectTree,
        std::nullopt
    };

    // 1a. History
    BrowserNode historyNode;
    historyNode.id = "current-project/history";
    historyNode.parentId = currentProject.id;
    historyNode.label = "History";
    historyNode.lowerLabel = "history";
    historyNode.kind = NodeKind::dawCategory;
    historyNode.icon = IconType::historyFolder;
    historyNode.accent = AccentRole::coral;
    historyNode.tags = { "Project" };
    historyNode.starred = state.isStarred(historyNode.id);

    const auto summaries = daw.history != nullptr ? daw.history->summaries()
                                                  : std::vector<engine::ProjectHistory::HistorySummary> {};
    historyNode.metadata = {
        "Undo History Stack",
        nowText,
        juce::String(summaries.empty() ? 1 : summaries.size()) + (summaries.size() == 1 ? " Entry" : " Entries"),
        "DAW://ActiveSession/CurrentProject/History/",
        WatermarkType::backupFolder,
        std::nullopt
    };

    if (summaries.empty())
    {
        BrowserNode resetItem;
        resetItem.id = "current-project/history/last-reset";
        resetItem.parentId = historyNode.id;
        resetItem.label = "Last reset";
        resetItem.lowerLabel = "last reset";
        resetItem.kind = NodeKind::historyItem;
        resetItem.icon = IconType::undoArrow;
        resetItem.accent = AccentRole::normal;
        resetItem.tags = { "Project" };
        resetItem.starred = state.isStarred(resetItem.id);
        resetItem.metadata = {
            "Last reset",
            nowText,
            "Current State",
            "DAW://ActiveSession/CurrentProject/History/LastReset",
            WatermarkType::backupFolder,
            std::nullopt
        };
        historyNode.children.push_back(std::move(resetItem));
    }
    else
    {
        for (const auto& entry : summaries)
        {
            BrowserNode item;
            item.id = "current-project/history/rev-" + juce::String(entry.id);
            item.parentId = historyNode.id;
            item.label = entry.label.isNotEmpty() ? entry.label : ("Revision " + juce::String(entry.id));
            if (entry.isCurrent)
                item.label += " (current)";
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::historyItem;
            item.icon = IconType::undoArrow;
            item.accent = entry.isRedo ? AccentRole::muted : AccentRole::normal;
            item.historyRevision = entry.id;
            item.tags = { "Project" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                item.label,
                formatTimestamp(entry.timestamp),
                entry.isCurrent ? "Active Revision" : (entry.isRedo ? "Redo State" : "Undo State"),
                "DAW://ActiveSession/CurrentProject/History/Rev" + juce::String(entry.id),
                WatermarkType::backupFolder,
                std::nullopt
            };
            historyNode.children.push_back(std::move(item));
        }
    }
    currentProject.children.push_back(std::move(historyNode));

    // 1b. Patterns
    BrowserNode patternsNode;
    patternsNode.id = "current-project/patterns";
    patternsNode.parentId = currentProject.id;
    patternsNode.label = "Patterns";
    patternsNode.lowerLabel = "patterns";
    patternsNode.kind = NodeKind::dawCategory;
    patternsNode.icon = IconType::note;
    patternsNode.accent = AccentRole::coral;
    patternsNode.tags = { "Project" };
    patternsNode.starred = state.isStarred(patternsNode.id);
    const std::size_t patternCount = daw.project != nullptr ? daw.project->patterns.size() : 0;
    patternsNode.metadata = {
        "Patterns (MIDI / Piano Roll)",
        nowText,
        juce::String(patternCount) + (patternCount == 1 ? " Active Pattern" : " Active Patterns"),
        "DAW://ActiveSession/CurrentProject/Patterns/",
        WatermarkType::projectTree,
        std::nullopt
    };
    if (daw.project != nullptr)
    {
        for (const auto& pat : daw.project->patterns)
        {
            BrowserNode item;
            item.id = "current-project/patterns/" + juce::String(pat.id);
            item.parentId = patternsNode.id;
            item.label = pat.data.getName();
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::dawCategory;
            item.icon = IconType::note;
            item.patternId = pat.id;
            item.payload = { PayloadKind::pattern, juce::String(pat.id) };
            item.tags = { "Project", "Pattern" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                pat.data.getName(),
                nowText,
                juce::String(pat.data.getBars()) + (pat.data.getBars() == 1 ? " bar" : " bars"),
                "DAW://ActiveSession/CurrentProject/Patterns/" + pat.data.getName(),
                WatermarkType::projectTree,
                std::nullopt
            };
            patternsNode.children.push_back(std::move(item));
        }

        // Initialized controls folder under Current project -> Patterns
        BrowserNode initFolder;
        initFolder.id = "current-project/patterns/initialized-controls";
        initFolder.parentId = patternsNode.id;
        initFolder.label = "Initialized controls";
        initFolder.lowerLabel = "initialized controls";
        initFolder.kind = NodeKind::dawCategory;
        initFolder.icon = IconType::knob;
        initFolder.accent = AccentRole::amber;
        initFolder.tags = { "Project", "Automation" };
        initFolder.starred = state.isStarred(initFolder.id);
        for (std::size_t idx = 0; idx < daw.project->initializedControls.size(); ++idx)
        {
            const auto& initCtrl = daw.project->initializedControls[idx];
            const auto targetTitle = initCtrl.target.displayName.isNotEmpty()
                ? initCtrl.target.displayName : ("Control " + juce::String(initCtrl.target.paramIndex));
            BrowserNode item;
            item.id = initFolder.id + "/" + juce::String(idx);
            item.parentId = initFolder.id;
            item.label = targetTitle + " (" + juce::String(static_cast<int>(std::llround(initCtrl.normalizedValue * 100.0))) + "%)";
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::initializedControl;
            item.icon = IconType::knob;
            item.accent = AccentRole::amber;
            item.automationTarget = initCtrl.target;
            item.tags = { "Project", "Automation" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                targetTitle,
                nowText,
                "Initial value: " + juce::String(initCtrl.normalizedValue * 100.0, 1) + "%",
                "DAW://ActiveSession/CurrentProject/Patterns/InitializedControls/" + targetTitle,
                WatermarkType::projectTree,
                std::nullopt
            };
            initFolder.children.push_back(std::move(item));
        }
        initFolder.metadata = {
            "Initialized controls",
            nowText,
            juce::String(static_cast<int>(initFolder.children.size()))
                + (initFolder.children.size() == 1 ? " Control" : " Controls"),
            "DAW://ActiveSession/CurrentProject/Patterns/InitializedControls/",
            WatermarkType::projectTree,
            std::nullopt
        };
        patternsNode.children.push_back(std::move(initFolder));
    }
    currentProject.children.push_back(std::move(patternsNode));

    const auto allAutomatableTargets = daw.project != nullptr
        ? engine::listProjectAutomatableTargets(*daw.project)
        : std::vector<engine::AutomatableParamDescriptor> {};

    // 1c. Effects
    BrowserNode effectsNode;
    effectsNode.id = "current-project/effects";
    effectsNode.parentId = currentProject.id;
    effectsNode.label = "Effects";
    effectsNode.lowerLabel = "effects";
    effectsNode.kind = NodeKind::dawCategory;
    effectsNode.icon = IconType::plug;
    effectsNode.accent = AccentRole::coral;
    effectsNode.tags = { "Project", "Effect" };
    effectsNode.starred = state.isStarred(effectsNode.id);
    int totalEffects = 0;
    if (daw.project != nullptr)
    {
        for (int b = 0; b < static_cast<int>(daw.project->buses.size()); ++b)
        {
            const auto& bus = daw.project->buses[static_cast<std::size_t>(b)];
            const auto busLabel = b == 0 ? juce::String("Master") : ("Insert " + juce::String(b));
            for (int s = 0; s < static_cast<int>(bus.effects.size()); ++s)
            {
                const auto& slot = bus.effects[static_cast<std::size_t>(s)];
                ++totalEffects;
                BrowserNode item;
                item.id = "current-project/effects/b" + juce::String(b) + "-s" + juce::String(s);
                item.parentId = effectsNode.id;
                item.label = slot.name + " (" + busLabel + ")";
                item.lowerLabel = item.label.toLowerCase();
                item.kind = NodeKind::dawCategory;
                item.icon = IconType::plug;
                item.busIndex = b;
                item.effectSlot = s;
                item.tags = { "Project", "Effect" };
                item.starred = state.isStarred(item.id);
                item.metadata = {
                    slot.name,
                    nowText,
                    busLabel + L" \u2022 Slot " + juce::String(s + 1) + (slot.bypass ? " (Bypassed)" : ""),
                    "DAW://ActiveSession/CurrentProject/Effects/" + busLabel + "/" + slot.name,
                    WatermarkType::synthPlugin,
                    std::nullopt
                };

                for (const auto& desc : allAutomatableTargets)
                {
                    if ((desc.target.domain == engine::AutomationDomain::busEffect
                         || desc.target.domain == engine::AutomationDomain::vst3Effect)
                        && desc.target.objectId == b && desc.target.slotIndex == s)
                    {
                        BrowserNode paramNode;
                        paramNode.id = item.id + "/p-" + juce::String(static_cast<int>(desc.target.domain))
                            + "-" + juce::String(desc.target.paramIndex);
                        paramNode.parentId = item.id;
                        paramNode.label = desc.name;
                        paramNode.lowerLabel = paramNode.label.toLowerCase();
                        paramNode.kind = NodeKind::automatableParam;
                        paramNode.icon = IconType::knob;
                        paramNode.busIndex = b;
                        paramNode.effectSlot = s;
                        paramNode.automationTarget = desc.target;
                        paramNode.tags = { "Project", "Effect", "Automation" };
                        paramNode.starred = state.isStarred(paramNode.id);
                        paramNode.metadata = {
                            desc.target.displayName.isNotEmpty() ? desc.target.displayName : desc.name,
                            nowText,
                            slot.name + " Parameter",
                            "DAW://ActiveSession/CurrentProject/Effects/" + busLabel + "/" + slot.name + "/" + desc.name,
                            WatermarkType::synthPlugin,
                            std::nullopt
                        };
                        item.children.push_back(std::move(paramNode));
                    }
                }

                effectsNode.children.push_back(std::move(item));
            }
        }
    }
    effectsNode.metadata = {
        "Mixer Insert Effects",
        nowText,
        juce::String(totalEffects) + (totalEffects == 1 ? " Loaded Slot" : " Loaded Slots"),
        "DAW://ActiveSession/CurrentProject/Effects/",
        WatermarkType::synthPlugin,
        std::nullopt
    };
    currentProject.children.push_back(std::move(effectsNode));

    // 1d. Generators
    BrowserNode generatorsNode;
    generatorsNode.id = "current-project/generators";
    generatorsNode.parentId = currentProject.id;
    generatorsNode.label = "Generators";
    generatorsNode.lowerLabel = "generators";
    generatorsNode.kind = NodeKind::dawCategory;
    generatorsNode.icon = IconType::keys;
    generatorsNode.accent = AccentRole::coral;
    generatorsNode.tags = { "Project", "Generator" };
    generatorsNode.starred = state.isStarred(generatorsNode.id);
    if (daw.project != nullptr)
    {
        for (const auto& ch : daw.project->channels)
        {
            BrowserNode item;
            item.id = "current-project/generators/ch-" + juce::String(ch.id);
            item.parentId = generatorsNode.id;
            item.label = ch.name;
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::dawCategory;
            item.icon = ch.isAutomation() ? IconType::knob
                : ch.instrument.kind == engine::ProcessorKind::none ? IconType::waveform : IconType::keys;
            if (ch.isAutomation())
            {
                item.accent = AccentRole::amber;
                item.payload = { PayloadKind::automationClip, juce::String(ch.id) };
                item.automationChannelId = ch.id;
            }
            item.channelId = ch.id;
            item.tags = ch.isAutomation() ? juce::StringArray { "Project", "Generator", "Automation" }
                                          : juce::StringArray { "Project", "Generator" };
            item.starred = state.isStarred(item.id);
            const auto routeName = ch.destination == 0 ? juce::String("Master") : ("Insert " + juce::String(ch.destination));
            item.metadata = {
                ch.name,
                nowText,
                ch.isAutomation()
                    ? (juce::String("Automation Clip (") + juce::String(static_cast<int>(ch.automation->targets.size())) + " targets)")
                    : ((ch.instrument.kind == engine::ProcessorKind::none ? "Sampler" : ch.instrument.name) + L" \u2022 " + routeName),
                ch.file != juce::File() ? ch.file.getFullPathName() : ("DAW://ActiveSession/CurrentProject/Generators/" + ch.name),
                ch.instrument.kind == engine::ProcessorKind::none ? WatermarkType::audioWave : WatermarkType::synthPlugin,
                std::nullopt
            };

            if (!ch.isAutomation())
            {
                for (const auto& desc : allAutomatableTargets)
                {
                    const bool matchesChannel =
                        (desc.target.domain == engine::AutomationDomain::channel
                         || desc.target.domain == engine::AutomationDomain::sampler
                         || desc.target.domain == engine::AutomationDomain::hexion
                         || desc.target.domain == engine::AutomationDomain::vst3Instrument)
                        && desc.target.objectId == ch.id;
                    if (!matchesChannel)
                        continue;

                    BrowserNode paramNode;
                    paramNode.id = item.id + "/p-" + juce::String(static_cast<int>(desc.target.domain))
                        + "-" + juce::String(desc.target.paramIndex) + "-" + juce::String(desc.target.auxIndex);
                    paramNode.parentId = item.id;
                    paramNode.label = desc.target.domain == engine::AutomationDomain::channel
                        ? ("Channel: " + desc.name) : desc.name;
                    paramNode.lowerLabel = paramNode.label.toLowerCase();
                    paramNode.kind = NodeKind::automatableParam;
                    paramNode.icon = IconType::knob;
                    paramNode.channelId = ch.id;
                    paramNode.automationTarget = desc.target;
                    paramNode.tags = { "Project", "Generator", "Automation" };
                    paramNode.starred = state.isStarred(paramNode.id);
                    paramNode.metadata = {
                        desc.target.displayName.isNotEmpty() ? desc.target.displayName : desc.name,
                        nowText,
                        ch.name + " Automatable Parameter",
                        "DAW://ActiveSession/CurrentProject/Generators/" + ch.name + "/" + paramNode.label,
                        WatermarkType::synthPlugin,
                        std::nullopt
                    };
                    item.children.push_back(std::move(paramNode));
                }
            }

            generatorsNode.children.push_back(std::move(item));
        }
    }
    const std::size_t channelCount = daw.project != nullptr ? daw.project->channels.size() : 0;
    generatorsNode.metadata = {
        "Channel Rack Generators",
        nowText,
        juce::String(channelCount) + (channelCount == 1 ? " Active Channel" : " Active Channels"),
        "DAW://ActiveSession/CurrentProject/Generators/",
        WatermarkType::synthPlugin,
        std::nullopt
    };
    currentProject.children.push_back(std::move(generatorsNode));

    // 1e. Remote control
    BrowserNode remoteNode;
    remoteNode.id = "current-project/remote-control";
    remoteNode.parentId = currentProject.id;
    remoteNode.label = "Remote control";
    remoteNode.lowerLabel = "remote control";
    remoteNode.kind = NodeKind::dawCategory;
    remoteNode.icon = IconType::knob;
    remoteNode.accent = AccentRole::coral;
    remoteNode.tags = { "Project", "MIDI", "Automation" };
    remoteNode.starred = state.isStarred(remoteNode.id);
    int linkCount = 0;
    if (daw.project != nullptr)
    {
        for (const auto& ch : daw.project->channels)
        {
            if (!ch.isAutomation())
                continue;
            for (std::size_t ti = 0; ti < ch.automation->targets.size(); ++ti)
            {
                const auto& tlink = ch.automation->targets[ti];
                ++linkCount;
                const auto targetLabel = tlink.target.displayName.isNotEmpty()
                    ? tlink.target.displayName
                    : ("Param " + juce::String(tlink.target.paramIndex));
                BrowserNode item;
                item.id = "current-project/remote-control/auto-" + juce::String(ch.id) + "-" + juce::String(ti);
                item.parentId = remoteNode.id;
                item.label = ch.name + " -> " + targetLabel;
                item.lowerLabel = item.label.toLowerCase();
                item.kind = NodeKind::midiRouteItem;
                item.icon = IconType::knob;
                item.accent = AccentRole::amber;
                item.automationChannelId = ch.id;
                item.automationTarget = tlink.target;
                item.tags = { "Project", "Automation" };
                item.starred = state.isStarred(item.id);
                item.metadata = {
                    item.label,
                    nowText,
                    "Automation Clip Link (Formula: " + tlink.formula + ")",
                    "DAW://ActiveSession/CurrentProject/RemoteControl/Auto/" + ch.name,
                    WatermarkType::projectTree,
                    std::nullopt
                };
                remoteNode.children.push_back(std::move(item));
            }
        }
        for (std::size_t i = 0; i < daw.project->midiLinks.size(); ++i)
        {
            const auto& link = daw.project->midiLinks[i];
            ++linkCount;
            BrowserNode item;
            item.id = "current-project/remote-control/proj-" + juce::String(i);
            item.parentId = remoteNode.id;
            item.label = "CC " + juce::String(link.control.number) + " -> Parameter";
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::midiRouteItem;
            item.icon = IconType::knob;
            item.tags = { "Project", "MIDI" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                item.label,
                nowText,
                "Project MIDI Link (Ch " + juce::String(link.control.channel) + ")",
                "DAW://ActiveSession/CurrentProject/RemoteControl/CC" + juce::String(link.control.number),
                WatermarkType::projectTree,
                std::nullopt
            };
            remoteNode.children.push_back(std::move(item));
        }
    }
    if (daw.globalMidiLinks != nullptr)
    {
        for (std::size_t i = 0; i < daw.globalMidiLinks->size(); ++i)
        {
            const auto& link = (*daw.globalMidiLinks)[i];
            ++linkCount;
            BrowserNode item;
            item.id = "current-project/remote-control/global-" + juce::String(i);
            item.parentId = remoteNode.id;
            item.label = "Global CC " + juce::String(link.control.number);
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::midiRouteItem;
            item.icon = IconType::knob;
            item.tags = { "Project", "MIDI" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                item.label,
                nowText,
                "Global MIDI Link (Ch " + juce::String(link.control.channel) + ")",
                "DAW://ActiveSession/CurrentProject/RemoteControl/Global/CC" + juce::String(link.control.number),
                WatermarkType::projectTree,
                std::nullopt
            };
            remoteNode.children.push_back(std::move(item));
        }
    }
    remoteNode.metadata = {
        "Remote Control & Internal Links",
        nowText,
        juce::String(linkCount) + (linkCount == 1 ? " Linked Parameter" : " Linked Parameters"),
        "DAW://ActiveSession/CurrentProject/RemoteControl/",
        WatermarkType::projectTree,
        std::nullopt
    };
    currentProject.children.push_back(std::move(remoteNode));

    // 1f. Samples (in-project audio)
    BrowserNode projSamplesNode;
    projSamplesNode.id = "current-project/samples";
    projSamplesNode.parentId = currentProject.id;
    projSamplesNode.label = "Samples";
    projSamplesNode.lowerLabel = "samples";
    projSamplesNode.kind = NodeKind::dawCategory;
    projSamplesNode.icon = IconType::waveform;
    projSamplesNode.accent = AccentRole::coral;
    projSamplesNode.tags = { "Project", "Sample" };
    projSamplesNode.starred = state.isStarred(projSamplesNode.id);
    int64_t projectAudioBytes = 0;
    std::set<juce::String> seenPaths;
    if (daw.project != nullptr)
    {
        auto addProjectAudio = [&](const juce::File& f)
        {
            if (f == juce::File())
                return;
            const auto path = f.getFullPathName();
            if (!seenPaths.insert(path).second)
                return;
            const auto size = f.existsAsFile() ? f.getSize() : 0;
            projectAudioBytes += size;
            BrowserNode item;
            item.id = "current-project/samples/" + path;
            item.parentId = projSamplesNode.id;
            item.label = f.getFileName();
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::audioSample;
            item.icon = IconType::waveform;
            item.sourceFile = f;
            item.payload = { PayloadKind::audioFile, path };
            item.tags = { "Project", "Sample" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                f.getFileName(),
                f.existsAsFile() ? formatTimestamp(f.getLastModificationTime()) : "Missing",
                formatByteSize(size),
                path,
                WatermarkType::audioWave,
                std::nullopt
            };
            projSamplesNode.children.push_back(std::move(item));
        };
        for (const auto& ch : daw.project->channels)
            addProjectAudio(ch.file);
        for (const auto& asset : daw.project->assets)
            addProjectAudio(asset.file);
    }
    projSamplesNode.metadata = {
        "Project Audio & Streamed Clips",
        nowText,
        formatByteSize(projectAudioBytes),
        "DAW://ActiveSession/CurrentProject/Samples/",
        WatermarkType::audioWave,
        std::nullopt
    };
    currentProject.children.push_back(std::move(projSamplesNode));

    // 1g. Backups (Autosaved & overwritten snapshots for the active project)
    {
        BrowserNode backupsNode;
        backupsNode.id = "current-project/backups";
        backupsNode.parentId = currentProject.id;
        backupsNode.label = "Backups";
        backupsNode.lowerLabel = "backups";
        backupsNode.kind = NodeKind::dawCategory;
        backupsNode.icon = IconType::historyFolder;
        backupsNode.accent = AccentRole::coral;
        backupsNode.tags = { "Project", "Backup" };
        backupsNode.starred = state.isStarred(backupsNode.id);

        std::vector<juce::File> backupFiles;
        if (daw.backupDirectory != juce::File() && daw.backupDirectory.isDirectory())
            backupFiles = storage::BackupStore::list(daw.backupDirectory, daw.backupProjectName);

        backupsNode.metadata = {
            "Project Backups",
            nowText,
            juce::String(backupFiles.size()) + (backupFiles.size() == 1 ? " Backup" : " Backups"),
            daw.backupDirectory != juce::File() ? daw.backupDirectory.getFullPathName()
                                                : juce::String("DAW://ActiveSession/CurrentProject/Backups/"),
            WatermarkType::backupFolder,
            std::nullopt
        };

        for (const auto& f : backupFiles)
        {
            const auto path = f.getFullPathName();
            BrowserNode item;
            item.id = "current-project/backups/" + path;
            item.parentId = backupsNode.id;
            item.label = f.getFileNameWithoutExtension();
            item.lowerLabel = item.label.toLowerCase();
            item.kind = NodeKind::projectFile;
            item.icon = IconType::projectFile;
            item.sourceFile = f;
            item.payload = { PayloadKind::projectFile, path };
            item.tags = { "Project", "Backup" };
            item.starred = state.isStarred(item.id);
            item.metadata = {
                f.getFileName(),
                formatTimestamp(f.getLastModificationTime()),
                formatByteSize(f.getSize()),
                path,
                WatermarkType::backupFolder,
                std::nullopt
            };
            backupsNode.children.push_back(std::move(item));
        }
        currentProject.children.push_back(std::move(backupsNode));
    }

    roots.push_back(std::move(currentProject));

    // -------------------------------------------------------------------------
    // 2. Virtual Root: "Recent files" (Mint Accent, MRU Cache with Thumbnails)
    // -------------------------------------------------------------------------
    BrowserNode recentRoot;
    recentRoot.id = "recent-files";
    recentRoot.label = "Recent files";
    recentRoot.lowerLabel = "recent files";
    recentRoot.kind = NodeKind::recentFolder;
    recentRoot.icon = IconType::recentFolder;
    recentRoot.accent = AccentRole::mint;
    recentRoot.tags = { "Recent" };
    recentRoot.starred = state.isStarred(recentRoot.id);
    for (const auto& rec : state.recentEntries())
    {
        BrowserNode item;
        item.id = "recent:" + rec.id;
        item.parentId = recentRoot.id;
        item.label = rec.label;
        item.lowerLabel = rec.label.toLowerCase();
        item.kind = rec.kind;
        item.icon = rec.icon;
        item.thumbnailKey = rec.thumbnailKey;
        item.thumbnailFile = rec.thumbnailFile;
        item.hasThumbnail = rec.thumbnailKey.isNotEmpty() || rec.thumbnailFile.existsAsFile();
        item.sourceFile = rec.sourceFile;
        item.payload = rec.payload;
        item.tags = rec.tags;
        item.starred = state.isStarred(item.id) || state.isStarred(rec.id);
        item.metadata = {
            rec.label,
            formatTimestamp(rec.lastUsed),
            rec.sourceFile.existsAsFile() ? formatByteSize(rec.sourceFile.getSize()) : "MRU Asset",
            rec.sourceFile != juce::File() ? rec.sourceFile.getFullPathName() : ("DAW://Recent/" + rec.label),
            rec.kind == NodeKind::audioSample ? WatermarkType::audioWave : WatermarkType::synthPlugin,
            std::nullopt
        };
        recentRoot.children.push_back(std::move(item));
    }
    recentRoot.metadata = {
        "Recent files (MRU Cache)",
        nowText,
        juce::String(recentRoot.children.size()) + (recentRoot.children.size() == 1 ? " Recent Item" : " Recent Items"),
        "DAW://Browser/RecentFiles/",
        WatermarkType::synthPlugin,
        std::nullopt
    };
    roots.push_back(std::move(recentRoot));

    // -------------------------------------------------------------------------
    // 3. Virtual Root: "Plugin database" (Built-in + Scanned VST3 Thumbnails)
    // -------------------------------------------------------------------------
    BrowserNode pluginsRoot;
    pluginsRoot.id = "plugins-root";
    pluginsRoot.label = "Plugin database";
    pluginsRoot.lowerLabel = "plugin database";
    pluginsRoot.kind = NodeKind::directoryFolder;
    pluginsRoot.icon = IconType::folder;
    pluginsRoot.tags = { "Plugin" };
    pluginsRoot.starred = state.isStarred(pluginsRoot.id);

    BrowserNode pluginGens;
    pluginGens.id = "plugins-root/generators";
    pluginGens.parentId = pluginsRoot.id;
    pluginGens.label = "Generators";
    pluginGens.lowerLabel = "generators";
    pluginGens.kind = NodeKind::directoryFolder;
    pluginGens.icon = IconType::keys;
    pluginGens.tags = { "Plugin", "Generator", "Synth" };
    pluginGens.starred = state.isStarred(pluginGens.id);
    pluginGens.metadata = { "Generator Plugins", nowText, "Built-in & VST3", "DAW://Plugins/Generators/", WatermarkType::synthPlugin, std::nullopt };

    for (const auto& generator : builtInGenerators)
    {
        BrowserNode synth;
        synth.id = generator.nodeId;
        synth.parentId = pluginGens.id;
        synth.label = generator.name;
        synth.lowerLabel = synth.label.toLowerCase();
        synth.kind = NodeKind::pluginEntry;
        synth.icon = IconType::gear;
        synth.hasThumbnail = true;
        synth.thumbnailKey = generator.thumbnail;
        synth.payload = { PayloadKind::instrument, generator.payload };
        synth.tags = { "Plugin", "Synth", "Generator" };
        synth.starred = state.isStarred(synth.id);
        synth.metadata = {
            synth.label,
            "Built-in Instrument",
            generator.kind == engine::ProcessorKind::kinetik ? "MPC-style drum kit & pad sampler"
                : generator.kind == engine::ProcessorKind::octaform ? "GM1 physical-modeling workstation"
                : generator.kind == engine::ProcessorKind::hexion ? "Six-operator synthesizer" : "Internal DSP",
            "DAW://Plugins/Generators/" + synth.label,
            WatermarkType::synthPlugin,
            std::nullopt
        };
        pluginGens.children.push_back(std::move(synth));
    }

    if (daw.plugins != nullptr)
    {
        for (const auto& desc : daw.plugins->getInstruments())
        {
            BrowserNode vst;
            vst.id = "plugin:vst3:inst:" + desc.fileOrIdentifier + ":" + desc.name;
            vst.parentId = pluginGens.id;
            vst.label = desc.name;
            vst.lowerLabel = desc.name.toLowerCase();
            vst.kind = NodeKind::pluginEntry;
            vst.icon = IconType::gear;
            vst.hasThumbnail = true;
            vst.thumbnailKey = "vst3:inst:" + desc.name + "|" + desc.manufacturerName;
            vst.payload = { PayloadKind::instrument, "vst3:" + desc.createIdentifierString() };
            vst.tags = { "Plugin", "Synth", "Generator", "VST3" };
            vst.starred = state.isStarred(vst.id);
            vst.metadata = {
                desc.name,
                desc.manufacturerName.isNotEmpty() ? desc.manufacturerName : "VST3 Instrument",
                desc.version.isNotEmpty() ? ("v" + desc.version) : "VST3",
                desc.fileOrIdentifier,
                WatermarkType::synthPlugin,
                std::nullopt
            };
            pluginGens.children.push_back(std::move(vst));
        }
    }

    BrowserNode pluginFx;
    pluginFx.id = "plugins-root/effects";
    pluginFx.parentId = pluginsRoot.id;
    pluginFx.label = "Effects";
    pluginFx.lowerLabel = "effects";
    pluginFx.kind = NodeKind::directoryFolder;
    pluginFx.icon = IconType::plug;
    pluginFx.tags = { "Plugin", "Effect" };
    pluginFx.starred = state.isStarred(pluginFx.id);
    pluginFx.metadata = { "Effect Plugins", nowText, "Built-in & VST3", "DAW://Plugins/Effects/", WatermarkType::synthPlugin, std::nullopt };

    const std::array<std::pair<const char*, const char*>, 5> builtInEffects {{
        { "Equalizer",       "equalizer" },
        { "Low-pass filter", "filter" },
        { "Compressor",      "compressor" },
        { "Reverb",          "reverb" },
        { "Delay",           "delay" }
    }};
    for (const auto& [fxName, fxKey] : builtInEffects)
    {
        BrowserNode fx;
        fx.id = juce::String("plugin:builtin:") + fxKey;
        fx.parentId = pluginFx.id;
        fx.label = fxName;
        fx.lowerLabel = fx.label.toLowerCase();
        fx.kind = NodeKind::pluginEntry;
        fx.icon = IconType::plug;
        fx.hasThumbnail = true;
        fx.thumbnailKey = juce::String("builtin:") + fxKey;
        fx.payload = { PayloadKind::effect, juce::String("builtin:") + fxKey };
        fx.tags = { "Plugin", "Effect" };
        fx.starred = state.isStarred(fx.id);
        fx.metadata = {
            fxName,
            "Built-in Effect",
            "Internal DSP",
            juce::String("DAW://Plugins/Effects/") + fxName,
            WatermarkType::synthPlugin,
            std::nullopt
        };
        pluginFx.children.push_back(std::move(fx));
    }

    if (daw.plugins != nullptr)
    {
        for (const auto& desc : daw.plugins->getEffects())
        {
            BrowserNode vst;
            vst.id = "plugin:vst3:fx:" + desc.fileOrIdentifier + ":" + desc.name;
            vst.parentId = pluginFx.id;
            vst.label = desc.name;
            vst.lowerLabel = desc.name.toLowerCase();
            vst.kind = NodeKind::pluginEntry;
            vst.icon = IconType::plug;
            vst.hasThumbnail = true;
            vst.thumbnailKey = "vst3:fx:" + desc.name + "|" + desc.manufacturerName;
            vst.payload = { PayloadKind::effect, "vst3:" + desc.createIdentifierString() };
            vst.tags = { "Plugin", "Effect", "VST3" };
            vst.starred = state.isStarred(vst.id);
            vst.metadata = {
                desc.name,
                desc.manufacturerName.isNotEmpty() ? desc.manufacturerName : "VST3 Effect",
                desc.version.isNotEmpty() ? ("v" + desc.version) : "VST3",
                desc.fileOrIdentifier,
                WatermarkType::synthPlugin,
                std::nullopt
            };
            pluginFx.children.push_back(std::move(vst));
        }
    }

    const int pluginTotal = static_cast<int>(pluginGens.children.size() + pluginFx.children.size());
    pluginsRoot.metadata = {
        "Plugin database",
        nowText,
        juce::String(pluginTotal) + " Plugins",
        "DAW://Plugins/",
        WatermarkType::synthPlugin,
        std::nullopt
    };
    pluginsRoot.children.push_back(std::move(pluginGens));
    pluginsRoot.children.push_back(std::move(pluginFx));
    roots.push_back(std::move(pluginsRoot));

    // -------------------------------------------------------------------------
    // 4. Physical Disk VFS Roots (from DirectoryManager)
    // -------------------------------------------------------------------------
    for (const auto& tree : directoryManager.getDirectoryTrees())
    {
        BrowserNode folderNode;
        convertDirectoryEntry(tree, {}, state, folderNode);
        roots.push_back(std::move(folderNode));
    }

    return roots;
}

} // namespace musika::ui
