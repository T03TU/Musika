// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "storage/DirectoryManager.h"
#include "storage/NfoSidecar.h"
#include "ui/BrowserModel.h"
#include "ui/BrowserPanel.h"
#include "ui/ChannelRackComponent.h"
#include "ui/Workspace.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>

using namespace musika::storage;
using namespace musika::ui;

TEST_CASE("NfoSidecar parses Bitmap, Tags, Tip, and resolves paired PNG snapshots", "[browser][storage]")
{
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("MusikaNfoTest_" + juce::String(juce::Time::currentTimeMillis()));
    tempRoot.createDirectory();

    const auto presetFile = tempRoot.getChildFile("3x Osc.fst");
    const auto nfoFile = tempRoot.getChildFile("3x Osc.nfo");
    const auto pngFile = tempRoot.getChildFile("3x Osc.png");
    presetFile.replaceWithText("preset-bytes");
    pngFile.replaceWithText("png-bytes");
    nfoFile.replaceWithText("Tip=Classic 3-oscillator synth\nBitmap=3x Osc.png\nTags=Synth, Generator, Classic\nColIndex=4\n");

    const auto meta = NfoSidecar::resolveForAsset(presetFile);
    REQUIRE(meta.valid);
    CHECK(meta.tip == "Classic 3-oscillator synth");
    CHECK(meta.bitmapFile == pngFile);
    CHECK(meta.tags.contains("Synth"));
    CHECK(meta.tags.contains("Generator"));
    CHECK(meta.colorIndex == 4);

    // Fallback <stem>.png resolution without an .nfo file
    const auto fallbackPreset = tempRoot.getChildFile("Sytrus.fst");
    const auto fallbackPng = tempRoot.getChildFile("Sytrus.png");
    fallbackPreset.replaceWithText("preset-bytes");
    fallbackPng.replaceWithText("png-bytes");

    const auto fallbackMeta = NfoSidecar::resolveForAsset(fallbackPreset);
    REQUIRE(fallbackMeta.valid);
    CHECK(fallbackMeta.bitmapFile == fallbackPng);

    tempRoot.deleteRecursively();
}

TEST_CASE("BrowserLayoutSolver computes prefix-sum Y offsets and O(log N) viewport culling for mixed row heights", "[browser]")
{
    std::vector<BrowserNode> roots;
    BrowserNode root;
    root.id = "bench-root";
    root.label = "Massive Library";
    root.lowerLabel = "massive library";
    root.kind = NodeKind::directoryFolder;
    root.children.reserve(50000);

    for (int i = 0; i < 50000; ++i)
    {
        BrowserNode leaf;
        leaf.id = "item-" + juce::String(i);
        leaf.parentId = root.id;
        leaf.label = (i % 10 == 0) ? ("Synth Preset " + juce::String(i)) : ("Kick Sample " + juce::String(i));
        leaf.lowerLabel = leaf.label.toLowerCase();
        leaf.kind = (i % 10 == 0) ? NodeKind::pluginPreset : NodeKind::audioSample;
        leaf.hasThumbnail = (i % 10 == 0);
        leaf.tags = (i % 10 == 0) ? juce::StringArray { "Synth", "Preset" } : juce::StringArray { "Sample", "Drums" };
        root.children.push_back(std::move(leaf));
    }
    roots.push_back(std::move(root));

    BrowserStateStore store;
    auto& tab = store.tab(TabId::all);
    tab.expandedNodeIds.insert("bench-root");
    tab.showThumbnails = true;

    const auto layout = BrowserFilterPipeline::buildLayout(roots, tab, {}, {});
    REQUIRE(layout.rows.size() == 50001);
    CHECK(layout.rows[0].height == BrowserFilterPipeline::rootRowHeight);
    CHECK(layout.rows[1].height == BrowserFilterPipeline::thumbnailRowHeight);
    CHECK(layout.rows[2].height == BrowserFilterPipeline::standardRowHeight);

    const int expectedTotal = BrowserFilterPipeline::rootRowHeight
        + 5000 * BrowserFilterPipeline::thumbnailRowHeight
        + 45000 * BrowserFilterPipeline::standardRowHeight;
    CHECK(layout.totalHeight == expectedTotal);

    // O(log N) viewport culling in the middle of the 50,000-node list
    const auto [first, end] = layout.visibleRange(500000, 600);
    REQUIRE(first < end);
    CHECK((end - first) < 35);
    CHECK(layout.rows[static_cast<std::size_t>(first)].topY + layout.rows[static_cast<std::size_t>(first)].height > 500000);
    CHECK(layout.rows[static_cast<std::size_t>(end - 1)].topY < 500600);

    // Hit test matches row bounds
    const int hit = layout.rowIndexAtY(layout.rows[static_cast<std::size_t>(first)].topY + 4);
    CHECK(hit == first);

    // Search + tag pruning auto-expands ancestors quickly
    const auto t0 = std::chrono::steady_clock::now();
    const auto filtered = BrowserFilterPipeline::buildLayout(roots, tab, "preset 49990", "Synth");
    const auto elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    REQUIRE(filtered.rows.size() == 2);
    CHECK(filtered.rows[0].node->id == "bench-root");
    CHECK(filtered.rows[1].node->label == "Synth Preset 49990");
    CHECK(elapsedMs < 250.0);
}

TEST_CASE("BrowserStateStore persists starred items, MRU recents, and per-tab state", "[browser]")
{
    const auto tempFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("MusikaBrowserState_" + juce::String(juce::Time::currentTimeMillis()) + ".json");

    BrowserStateStore store;
    REQUIRE(store.toggleStarred("plugin:builtin:basic_synth"));
    store.tab(TabId::plugins).showThumbnails = false;
    store.tab(TabId::plugins).scrollOffsetY = 142;
    store.recordRecent({
        "plugin:builtin:basic_synth",
        "Basic Synth",
        NodeKind::pluginEntry,
        IconType::gear,
        "builtin:basic_synth",
        {},
        {},
        { PayloadKind::instrument, "builtin:tone" },
        { "Synth" },
        juce::Time::getCurrentTime()
    });

    REQUIRE(store.save(tempFile));

    BrowserStateStore loaded;
    REQUIRE(loaded.load(tempFile));
    CHECK(loaded.isStarred("plugin:builtin:basic_synth"));
    CHECK_FALSE(loaded.tab(TabId::plugins).showThumbnails);
    CHECK(loaded.tab(TabId::plugins).scrollOffsetY == 142);
    REQUIRE(loaded.recentEntries().size() == 1);
    CHECK(loaded.recentEntries()[0].label == "Basic Synth");
    CHECK(loaded.recentEntries()[0].payload.toDragDescription() == "musika-instrument:builtin:tone");

    tempFile.deleteFile();
}

TEST_CASE("BrowserPanel exposes six tabs, left-only scrollbar, live DAW state, and reactive metadata", "[browser][ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DirectoryManager dirManager;
    juce::AudioDeviceManager deviceManager;

    musika::engine::Project project;
    project.addChannel("Lead Synth", {}, nullptr);
    musika::engine::ProjectHistory history;
    history.reset(project, "Last reset");
    musika::plugins::PluginManager pluginManager;

    BrowserPanel panel(dirManager, deviceManager);
    panel.setSize(280, 680);
    panel.syncDawState({ &project, &history, &pluginManager, nullptr, {} });

    // Zone 2: No right-edge scrollbar (left-edge micro-scrollbar rail is used instead)
    CHECK_FALSE(panel.hasRightScrollBar());

    // Zone 3: Current project live state is present in ALL and PROJECT tabs
    panel.setActiveTab(TabId::project);
    bool foundCurrentProject = false;
    bool foundLeadSynth = false;
    for (const auto& row : panel.getLayout().rows)
    {
        if (row.node->id == "current-project")
            foundCurrentProject = true;
        if (row.node->label == "Lead Synth")
            foundLeadSynth = true;
    }
    CHECK(foundCurrentProject);
    CHECK(foundLeadSynth);

    // Zone 1 & 4: PLUGINS tab renders built-in visual thumbnail rows (88px)
    panel.setActiveTab(TabId::plugins);
    bool foundThumbRow = false;
    for (const auto& row : panel.getLayout().rows)
    {
        if (row.node->label == "Basic Synth" && row.showThumbnail && row.height == BrowserFilterPipeline::thumbnailRowHeight)
            foundThumbRow = true;
    }
    CHECK(foundThumbRow);

    // STARRED tab starts empty, then surfaces starred plugin
    panel.setActiveTab(TabId::starred);
    CHECK(panel.getLayout().rows.empty());
    CHECK(panel.toggleStarredNode("plugin:builtin:basic_synth"));
    CHECK_FALSE(panel.getLayout().rows.empty());

    // Zone 6: Search auto-expands ancestors and narrows to matching item
    panel.setActiveTab(TabId::all);
    panel.setSearchQuery("Compressor");
    bool foundCompressor = false;
    for (const auto& row : panel.getLayout().rows)
        if (row.node->label == "Compressor")
            foundCompressor = true;
    CHECK(foundCompressor);
}

TEST_CASE("Hexion is searchable under Browser generators and its drag reaches the Rack and workspace", "[browser][ui]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    DirectoryManager dirManager;
    juce::AudioDeviceManager deviceManager;
    BrowserPanel panel(dirManager, deviceManager);
    panel.setSize(280, 680);
    panel.setActiveTab(TabId::plugins);
    panel.setSearchQuery("Hexion");
    const auto& rows = panel.getLayout().rows;
    const auto match = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.node->label == "Hexion"; });
    REQUIRE(match != rows.end());
    CHECK(match->node->parentId == "plugins-root/generators");
    const auto desc = match->node->payload.toDragDescription();
    REQUIRE(desc == "musika-instrument:builtin:hexion");

    musika::engine::Project project;
    ChannelRackComponent rack(project.patterns.front().data, project);
    Workspace workspace;
    juce::String rackPayload, workspacePayload;
    rack.onAddInstrument = [&](const auto& payload) { rackPayload = payload; };
    workspace.onAddInstrument = [&](const auto& payload) { workspacePayload = payload; };
    const juce::DragAndDropTarget::SourceDetails drag(desc, &panel, { 10, 10 });
    REQUIRE(rack.isInterestedInDragSource(drag));
    REQUIRE(workspace.isInterestedInDragSource(drag));
    rack.itemDropped(drag);
    workspace.itemDropped(drag);
    CHECK(rackPayload == "builtin:hexion");
    CHECK(workspacePayload == rackPayload);
}
