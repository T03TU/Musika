// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/DirectoryManager.h"
#include "storage/UserDataLayout.h"

using namespace musika::storage;

TEST_CASE("UserDataLayout provisions expected subtree idempotently", "[filesettings][storage]")
{
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("MusikaUserDataTest_" + juce::String(juce::Time::getHighResolutionTicks()));

    REQUIRE(UserDataLayout::provision(root).wasOk());
    CHECK(root.getChildFile("Audio").getChildFile("Recorded").isDirectory());
    CHECK(root.getChildFile("Audio").getChildFile("Rendered").isDirectory());
    CHECK(root.getChildFile("Projects").getChildFile("Backup").isDirectory());
    CHECK(root.getChildFile("Projects").getChildFile("Templates").isDirectory());
    CHECK(root.getChildFile("Presets").isDirectory());

    // Idempotent second call
    REQUIRE(UserDataLayout::provision(root).wasOk());
    CHECK(UserDataLayout::provision({}).failed());

    root.deleteRecursively();
}

TEST_CASE("UserDataLayout detects OneDrive segments case-insensitively", "[filesettings][storage]")
{
    CHECK(UserDataLayout::isCloudSyncedPath("C:\\Users\\alice\\OneDrive\\Documents\\Musika"));
    CHECK(UserDataLayout::isCloudSyncedPath("C:/Users/alice/onedrive - Contoso/Musika"));
    CHECK_FALSE(UserDataLayout::isCloudSyncedPath("C:\\MusikaData\\Audio"));
    CHECK_FALSE(UserDataLayout::isCloudSyncedPath("D:\\OneDriveBackupsNotSegment\\Musika"));
}

TEST_CASE("DirectoryManager::recordedAudioFolder honours custom userDataRoot", "[filesettings][storage]")
{
    const juce::File customRoot("D:\\CustomMusikaData");
    CHECK(DirectoryManager::recordedAudioFolder({}, customRoot)
          == customRoot.getChildFile("Audio").getChildFile("Recorded"));
    CHECK(DirectoryManager::recordedAudioFolder({})
          == UserDataLayout::defaultRoot().getChildFile("Audio").getChildFile("Recorded"));
}
