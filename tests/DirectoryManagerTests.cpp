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
