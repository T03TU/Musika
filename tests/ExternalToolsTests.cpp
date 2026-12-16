// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/ExternalTools.h"

using namespace musika::storage;

TEST_CASE("ExternalTools builds launch arguments for each launch mode", "[filesettings][storage]")
{
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto targetFile = tempDir.getChildFile("sample test.wav");

    ExternalToolSlot slot;
    slot.executable = juce::File("C:\\Program Files\\Editor\\AudioEdit.exe");

    slot.mode = ExternalLaunchMode::withFile;
    auto args = ExternalTools::buildLaunchArguments(slot, targetFile);
    REQUIRE(args.size() == 2);
    CHECK(args[0] == slot.executable.getFullPathName());
    CHECK(args[1] == targetFile.getFullPathName());

    slot.mode = ExternalLaunchMode::withPath;
    args = ExternalTools::buildLaunchArguments(slot, targetFile);
    REQUIRE(args.size() == 2);
    CHECK(args[1] == tempDir.getFullPathName());

    args = ExternalTools::buildLaunchArguments(slot, tempDir);
    REQUIRE(args.size() == 2);
    CHECK(args[1] == tempDir.getFullPathName());

    slot.mode = ExternalLaunchMode::atStartup;
    args = ExternalTools::buildLaunchArguments(slot, targetFile);
    REQUIRE(args.size() == 1);
    CHECK(args[0] == slot.executable.getFullPathName());
}

TEST_CASE("ExternalTools quotes Windows command line arguments safely", "[filesettings][storage]")
{
    CHECK(ExternalTools::quoteWindowsArgument("plain.exe") == "plain.exe");
    CHECK(ExternalTools::quoteWindowsArgument("C:\\Program Files\\App & Sound\\tool.exe")
          == "\"C:\\Program Files\\App & Sound\\tool.exe\"");
    CHECK(ExternalTools::quoteWindowsArgument("arg with \"quotes\"\\")
          == "\"arg with \\\"quotes\\\"\\\\\"");

    const auto cmd = ExternalTools::buildCommandLine({ "C:\\App Tool\\ed.exe", "C:\\My Samples\\a & b.wav" });
    CHECK(cmd == "\"C:\\App Tool\\ed.exe\" \"C:\\My Samples\\a & b.wav\"");
}

TEST_CASE("ExternalTools launch rejects missing executables and selects default audio editor", "[filesettings][storage]")
{
    ExternalToolSlot missing;
    missing.executable = juce::File("C:\\NonExistent_12345\\tool.exe");
    CHECK_FALSE(ExternalTools::launch(missing, {}));

    FileSettings settings;
    CHECK_FALSE(ExternalTools::defaultAudioEditor(settings).has_value());

    settings.tools[2].executable = juce::File("C:\\Tools\\Audacity.exe");
    settings.tools[2].mode = ExternalLaunchMode::withFile;
    settings.tools[2].defaultAudioEditor = true;
    settings.tools[5].executable = juce::File("C:\\Tools\\Startup.exe");
    settings.tools[5].mode = ExternalLaunchMode::atStartup;

    const auto def = ExternalTools::defaultAudioEditor(settings);
    REQUIRE(def.has_value());
    CHECK(def->executable == settings.tools[2].executable);

    const auto startupTools = ExternalTools::toolsForMode(settings, ExternalLaunchMode::atStartup);
    REQUIRE(startupTools.size() == 1);
    CHECK(startupTools[0].executable == settings.tools[5].executable);
}
