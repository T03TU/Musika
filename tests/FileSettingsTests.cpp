// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/FileSettings.h"

using namespace musika::storage;

TEST_CASE("FileSettings defaults match blueprint specification", "[filesettings][storage]")
{
    FileSettings s;
    CHECK(s.autosave == AutosaveMode::occasionally);
    CHECK(s.location == BackupLocation::projectFolderIfAvailable);
    CHECK(s.maxBackups == 100);
    CHECK(s.userDataFolder == juce::File());
    CHECK(s.resolvedUserDataFolder() != juce::File());
    for (const auto& t : s.tools)
    {
        CHECK(t.isEmpty());
        CHECK_FALSE(t.defaultAudioEditor);
    }
}

TEST_CASE("FileSettings XML round-trip preserves paths with spaces and unicode", "[filesettings][storage]")
{
    FileSettings s;
    s.autosave = AutosaveMode::frequently;
    s.location = BackupLocation::globalFolder;
    s.maxBackups = 250;
    s.userDataFolder = juce::File("C:\\Musika Studio\\Daten \xC3\xBC\\User");

    s.tools[0].executable = juce::File("C:\\Program Files\\Audio Tools\\Wave Edit.exe");
    s.tools[0].name = "Wave Edit";
    s.tools[0].mode = ExternalLaunchMode::withFile;
    s.tools[0].defaultAudioEditor = true;

    s.tools[3].executable = juce::File("C:\\Tools\\loop Bridge.exe");
    s.tools[3].name = "";
    s.tools[3].mode = ExternalLaunchMode::atStartup;

    const auto xml = s.toXml();
    REQUIRE(xml != nullptr);
    CHECK(xml->hasTagName("fileSettings"));

    const auto loaded = FileSettings::fromXml(xml.get());
    CHECK(loaded == s);
    CHECK(loaded.tools[3].displayName() == "loop Bridge");
}

TEST_CASE("FileSettings sanitises out-of-range values, invalid enums, and multiple default editors", "[filesettings][storage]")
{
    FileSettings s;
    s.maxBackups = 0;
    s.autosave = static_cast<AutosaveMode>(99);
    s.location = static_cast<BackupLocation>(77);
    s.tools[0].executable = juce::File("C:\\Tools\\A.exe");
    s.tools[0].defaultAudioEditor = true;
    s.tools[1].executable = juce::File("C:\\Tools\\B.exe");
    s.tools[1].defaultAudioEditor = true;
    s.tools[2].defaultAudioEditor = true; // empty executable cannot stay default

    s.sanitise();
    CHECK(s.maxBackups == FileSettings::minBackups);
    CHECK(s.autosave == AutosaveMode::occasionally);
    CHECK(s.location == BackupLocation::projectFolderIfAvailable);
    CHECK(s.tools[0].defaultAudioEditor);
    CHECK_FALSE(s.tools[1].defaultAudioEditor);
    CHECK_FALSE(s.tools[2].defaultAudioEditor);

    s.maxBackups = 5000;
    s.sanitise();
    CHECK(s.maxBackups == FileSettings::maxBackupsLimit);
}

TEST_CASE("FileSettings fromXml handles null, wrong tag, and malformed attributes cleanly", "[filesettings][storage]")
{
    CHECK(FileSettings::fromXml(nullptr) == FileSettings{});

    juce::XmlElement wrongTag("other");
    CHECK(FileSettings::fromXml(&wrongTag) == FileSettings{});

    juce::XmlElement malformed("fileSettings");
    malformed.setAttribute("autosave", "bogus");
    malformed.setAttribute("location", "nowhere");
    malformed.setAttribute("maxBackups", "99999");
    malformed.setAttribute("userDataFolder", "relative/path/ignored");
    auto* badTool = malformed.createNewChildElement("tool");
    badTool->setAttribute("index", "99");
    badTool->setAttribute("executable", "C:\\bad.exe");

    auto* negMax = malformed.createNewChildElement("tool");
    negMax->setAttribute("index", "0");
    negMax->setAttribute("executable", "C:\\Tools\\Editor.exe");
    negMax->setAttribute("mode", "unknownMode");
    negMax->setAttribute("defaultAudioEditor", true);

    const auto parsed = FileSettings::fromXml(&malformed);
    CHECK(parsed.autosave == AutosaveMode::occasionally);
    CHECK(parsed.location == BackupLocation::projectFolderIfAvailable);
    CHECK(parsed.maxBackups == FileSettings::maxBackupsLimit);
    CHECK(parsed.userDataFolder == juce::File());
    CHECK(parsed.tools[0].executable == juce::File("C:\\Tools\\Editor.exe"));
    CHECK(parsed.tools[0].mode == ExternalLaunchMode::withFile);
    CHECK(parsed.tools[0].defaultAudioEditor);
}
