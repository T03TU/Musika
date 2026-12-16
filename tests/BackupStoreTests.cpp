// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/BackupStore.h"
#include "storage/ProjectSerializer.h"
#include <thread>

using namespace musika::storage;
using namespace musika::engine;

namespace
{
struct TempDirGuard
{
    juce::File dir;
    explicit TempDirGuard(const juce::String& prefix)
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile(prefix + "_" + juce::String(juce::Time::getHighResolutionTicks())))
    {
        dir.createDirectory();
    }
    ~TempDirGuard()
    {
        dir.deleteRecursively();
    }
};
} // namespace

TEST_CASE("BackupStore resolves project vs global vs untitled directories", "[filesettings][storage]")
{
    TempDirGuard guard("MusikaBackupDirTest");
    FileSettings settings;
    settings.userDataFolder = guard.dir.getChildFile("UserData");

    const auto projDir = guard.dir.getChildFile("MySong");
    projDir.createDirectory();
    const auto projFile = projDir.getChildFile("MySong.musika");

    // Untitled falls back to global backup folder
    settings.location = BackupLocation::projectFolderIfAvailable;
    CHECK(BackupStore::resolveDirectory(settings, {})
          == settings.userDataFolder.getChildFile("Projects").getChildFile("Backup"));

    // Saved project uses <projectDir>/Backup
    CHECK(BackupStore::resolveDirectory(settings, projFile) == projDir.getChildFile("Backup"));

    // Global policy overrides saved project
    settings.location = BackupLocation::globalFolder;
    CHECK(BackupStore::resolveDirectory(settings, projFile)
          == settings.userDataFolder.getChildFile("Projects").getChildFile("Backup"));
}

TEST_CASE("BackupStore formats and sanitises backup filenames and detects patterns", "[filesettings][storage]")
{
    const juce::Time t(2026, 5, 10, 14, 3, 9, 0, true);
    const auto autoName = BackupStore::fileName("Mix: v2?", t, false);
    const auto overName = BackupStore::fileName("", t, true);

    CHECK(autoName.endsWith(" (autosaved at 14-03-09).musika"));
    CHECK_FALSE(autoName.containsAnyOf(":?"));
    CHECK(overName == "Untitled (overwritten at 14-03-09).musika");

    CHECK(BackupStore::isBackupFileName(autoName));
    CHECK(BackupStore::isBackupFileName(overName));
    CHECK(BackupStore::isBackupFileName("Demo (autosaved at 23-59-59) (2).musika"));
    CHECK_FALSE(BackupStore::isBackupFileName("Demo.musika"));
    CHECK_FALSE(BackupStore::isBackupFileName("Demo (autosaved at 25-00-00).musika"));
    CHECK_FALSE(BackupStore::isBackupFileName("notes.txt"));
    CHECK_FALSE(BackupStore::isBackupFileName("Demo (autosaved at 12-00-00) (1).musika"));
    CHECK(BackupStore::projectNameFromBackup("Demo (autosaved at 23-59-59) (2).musika") == "Demo");
}

TEST_CASE("BackupStore atomic write handles collisions, leaves no .tmp, and prunes safely", "[filesettings][storage]")
{
    TempDirGuard guard("MusikaBackupPruneTest");
    const auto backupDir = guard.dir.getChildFile("Backup");
    backupDir.createDirectory();

    // Unrelated files & subdirectory that prune must NEVER touch
    const auto notesFile = backupDir.getChildFile("notes.txt");
    const auto songFile = backupDir.getChildFile("RealSong.musika");
    const auto subDir = backupDir.getChildFile("Sub (autosaved at 01-01-01).musika");
    notesFile.replaceWithText("keep me");
    songFile.replaceWithText("keep song");
    subDir.createDirectory();

    juce::MemoryBlock bytes("{}", 2);
    juce::File f1, f2, f3, f4;
    const juce::Time base(2026, 5, 10, 10, 0, 0, 0, true);

    REQUIRE(BackupStore::write(backupDir, BackupStore::fileName("Track", base, false), bytes, &f1).wasOk());
    // Collision on identical timestamp creates " (2)"
    REQUIRE(BackupStore::write(backupDir, BackupStore::fileName("Track", base, false), bytes, &f2).wasOk());
    CHECK(f2.getFileName().contains(" (2).musika"));

    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    REQUIRE(BackupStore::write(backupDir, BackupStore::fileName("Track", juce::Time(2026, 5, 10, 10, 1, 0, 0, true), false), bytes, &f3).wasOk());
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    REQUIRE(BackupStore::write(backupDir, BackupStore::fileName("Track", juce::Time(2026, 5, 10, 10, 2, 0, 0, true), true), bytes, &f4).wasOk());

    // Ensure explicit modification timestamps so oldest-first ordering is deterministic
    const auto t0 = juce::Time(2026, 5, 10, 10, 0, 0).toMilliseconds();
    f1.setLastModificationTime(juce::Time(t0));
    f2.setLastModificationTime(juce::Time(t0 + 1000));
    f3.setLastModificationTime(juce::Time(t0 + 2000));
    f4.setLastModificationTime(juce::Time(t0 + 3000));

    // No .tmp remnants
    CHECK(backupDir.findChildFiles(juce::File::findFiles, false, "*.tmp").isEmpty());

    const int deleted = BackupStore::prune(backupDir, 2);
    CHECK(deleted == 2);
    CHECK_FALSE(f1.exists());
    CHECK_FALSE(f2.exists());
    CHECK(f3.existsAsFile());
    CHECK(f4.existsAsFile());

    // Unrelated files & subdirectory untouched
    CHECK(notesFile.existsAsFile());
    CHECK(songFile.existsAsFile());
    CHECK(subDir.isDirectory());

    const auto listed = BackupStore::list(backupDir, "Track");
    REQUIRE(listed.size() == 2);
    CHECK(listed[0] == f4);
    CHECK(listed[1] == f3);
}

TEST_CASE("BackupStore backup serialised via ProjectSerializer reloads cleanly", "[filesettings][storage]")
{
    TempDirGuard guard("MusikaBackupRoundTrip");
    const auto projFile = guard.dir.getChildFile("MyProj.musika");
    const auto sampleFile = guard.dir.getChildFile("kick.wav");
    sampleFile.replaceWithText("not-audio-just-path");

    Project proj;
    proj.bpm = 142.5;
    proj.addChannel("Kick", sampleFile, nullptr);

    FileSettings settings;
    settings.location = BackupLocation::projectFolderIfAvailable;
    const auto backupDir = BackupStore::resolveDirectory(settings, projFile);

    juce::MemoryBlock bytes;
    REQUIRE(ProjectSerializer::serialiseToMemory(proj, backupDir, bytes).wasOk());

    const auto name = BackupStore::fileName(BackupStore::projectNameFor(projFile),
                                            juce::Time(2026, 5, 10, 11, 22, 33, 0, true), false);
    REQUIRE(BackupStore::write(backupDir, name, bytes).wasOk());

    const auto latest = BackupStore::latestFor(settings, projFile);
    REQUIRE(latest.has_value());

    Project reloaded;
    REQUIRE(ProjectSerializer::loadProject(*latest, reloaded).wasOk());
    CHECK(reloaded.bpm == 142.5);
    REQUIRE(reloaded.channels.size() == 1);
    CHECK(reloaded.channels[0].file == sampleFile);
}
