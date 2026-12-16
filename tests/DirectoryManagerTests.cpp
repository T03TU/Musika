// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/DirectoryManager.h"

using musika::storage::DirectoryCategory;
using musika::storage::DirectoryManager;

TEST_CASE("DirectoryManager indexes audio files and filters by search query", "[storage]")
{
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("MusikaDirTest_" + juce::String(juce::Time::currentTimeMillis()));
    tempRoot.createDirectory();

    const auto kickFile = tempRoot.getChildFile("808_Kick.wav");
    const auto snareFile = tempRoot.getChildFile("Crisp_Snare.flac");
    const auto textFile = tempRoot.getChildFile("readme.txt");

    kickFile.replaceWithText("dummy");
    snareFile.replaceWithText("dummy");
    textFile.replaceWithText("ignore");

    DirectoryManager manager;
    manager.addDirectory(tempRoot, DirectoryCategory::Samples, "Test Samples");
    manager.rescanSamples();

    REQUIRE(manager.getAllSamples().size() == 2);

    const auto kickResults = manager.searchSamples("kick");
    REQUIRE(kickResults.size() == 1);
    REQUIRE(kickResults[0].fileName == "808_Kick.wav");

    const auto configFile = tempRoot.getChildFile("config.json");
    REQUIRE(manager.saveConfig(configFile));

    DirectoryManager loaded;
    REQUIRE(loaded.loadConfig(configFile));
    REQUIRE(loaded.getDirectories().size() == 1);
    REQUIRE(loaded.getDirectories()[0].name == "Test Samples");

    tempRoot.deleteRecursively();
}

TEST_CASE("DirectoryManager enforces 30-folder cap, deduplicates, and supports setDirectories", "[filesettings][storage]")
{
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("MusikaDirCapTest_" + juce::String(juce::Time::currentTimeMillis()));
    tempRoot.createDirectory();

    DirectoryManager manager;
    for (int i = 0; i < 30; ++i)
    {
        const auto folder = tempRoot.getChildFile("Folder_" + juce::String(i));
        folder.createDirectory();
        REQUIRE(manager.addDirectory(folder, DirectoryCategory::Samples));
    }

    // 31st rejected
    const auto extra = tempRoot.getChildFile("Folder_30");
    extra.createDirectory();
    CHECK_FALSE(manager.addDirectory(extra, DirectoryCategory::Samples));
    CHECK(manager.getDirectories().size() == DirectoryManager::maxDirectories);

    // Duplicate rejected even after removing one
    const auto first = tempRoot.getChildFile("Folder_0");
    const auto second = tempRoot.getChildFile("Folder_1");
    REQUIRE(manager.removeDirectory(first));
    CHECK_FALSE(manager.addDirectory(second, DirectoryCategory::Samples));

    // setDirectories dedupes, truncates to 30, and falls back blank alias to leaf name
    std::vector<musika::storage::ManagedDirectory> batch;
    for (int i = 0; i < 35; ++i)
        batch.push_back({ "", tempRoot.getChildFile("Batch_" + juce::String(i)), DirectoryCategory::Presets });
    batch.insert(batch.begin() + 1, { "DuplicateIgnored", tempRoot.getChildFile("Batch_0"), DirectoryCategory::Presets });

    manager.setDirectories(std::move(batch));
    REQUIRE(manager.getDirectories().size() == DirectoryManager::maxDirectories);
    CHECK(manager.getDirectories()[0].name == "Batch_0");

    const auto cfg = tempRoot.getChildFile("cfg.json");
    REQUIRE(manager.saveConfig(cfg));
    DirectoryManager reloaded;
    REQUIRE(reloaded.loadConfig(cfg));
    CHECK(reloaded.getDirectories().size() == DirectoryManager::maxDirectories);

    tempRoot.deleteRecursively();
}
