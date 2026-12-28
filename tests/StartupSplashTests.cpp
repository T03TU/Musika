// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ui/StartupSplash.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <limits>

using namespace musika::ui;

namespace
{
bool hasDistinctPixels(const juce::Image& img)
{
    if (!img.isValid() || img.getWidth() <= 0 || img.getHeight() <= 0)
        return false;
    const auto first = img.getPixelAt(0, 0);
    for (int y = 0; y < img.getHeight(); y += 8)
        for (int x = 0; x < img.getWidth(); x += 8)
            if (img.getPixelAt(x, y) != first)
                return true;
    return false;
}

float brightnessDiff(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getPerceivedBrightness() - b.getPerceivedBrightness());
}
} // namespace

TEST_CASE("Splash colour resolution adapts cleanly to all 9 workspace theme presets", "[startup][splash]")
{
    for (int preset = 0; preset < workspace::presetCount; ++preset)
    {
        const auto palette = workspace::resolvePalette(preset, {});
        const auto sc = resolveSplashColours(palette);
        const bool expectedLight = palette.background.getPerceivedBrightness() > 0.5f;

        CAPTURE(preset, workspace::names[static_cast<std::size_t>(preset)]);
        CHECK(sc.isLight == expectedLight);
        CHECK(sc.accentStart.getAlpha() == 0xff);
        CHECK(sc.accentMid.getAlpha() == 0xff);
        CHECK(sc.accentEnd.getAlpha() == 0xff);
        CHECK(brightnessDiff(sc.textPrimary, sc.cardEdge) >= 0.40f);
        CHECK(sc.wave1.getFloatAlpha() > 0.04f);
        CHECK(sc.wave1.getFloatAlpha() < 0.25f);
        CHECK(sc.cardRadius == Catch::Approx(16.0f));
    }

    // Daylight Studio specifically must resolve as light mode
    const auto lightPalette = workspace::resolvePalette(8, {});
    const auto lightSplash = resolveSplashColours(lightPalette);
    CHECK(lightSplash.isLight);
    CHECK(lightSplash.wave1.getFloatAlpha() < resolveSplashColours(workspace::resolvePalette(0, {})).wave1.getFloatAlpha());
}

TEST_CASE("Splash colours respect custom ThemeOverrides, contrast, and corner radius bounds", "[startup][splash]")
{
    workspace::ThemeOverrides overrides;
    overrides.accent = juce::Colour(0xffff3366);
    overrides.audio = juce::Colour(0xff22ccff);
    overrides.signal = juce::Colour(0xffaaff00);
    overrides.background = juce::Colour(0xfff4f6f9); // forces light mode on preset 0
    overrides.panel = juce::Colour(0xffffffff);
    overrides.text = juce::Colour(0xff101418);
    overrides.contrast = 1.35f;
    overrides.cornerRadius = 0.0f;

    const auto palette = workspace::resolvePalette(0, overrides);
    const auto sc = resolveSplashColours(palette, overrides.cornerRadius);
    CHECK(sc.isLight);
    CHECK(sc.cardRadius == Catch::Approx(10.0f));

    overrides.cornerRadius = 50.0f; // clamps to max
    CHECK(resolveSplashColours(palette, overrides.cornerRadius).cardRadius == Catch::Approx(22.0f));

    overrides.cornerRadius = -20.0f; // clamps to min
    CHECK(resolveSplashColours(palette, overrides.cornerRadius).cardRadius == Catch::Approx(6.0f));

    overrides.cornerRadius = std::numeric_limits<float>::quiet_NaN();
    CHECK(resolveSplashColours(palette, overrides.cornerRadius).cardRadius == Catch::Approx(16.0f));
}

TEST_CASE("Startup config loader parses workspace.xml overrides, legacy accent, and audio setup safely", "[startup][splash]")
{
    const auto tempFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("musika_startup_splash_test.xml");
    struct Cleanup { juce::File f; ~Cleanup() { f.deleteFile(); } } cleanup { tempFile };

    // Missing file returns defaults
    tempFile.deleteFile();
    {
        const auto cfg = loadStartupConfig(tempFile);
        CHECK(cfg.themePreset == 0);
        CHECK(cfg.themeOverrides.isDefault());
        CHECK(cfg.audioDeviceSetupXml == nullptr);
    }

    // Corrupt XML returns defaults
    tempFile.replaceWithText("<workspace broken");
    {
        const auto cfg = loadStartupConfig(tempFile);
        CHECK(cfg.themePreset == 0);
        CHECK(cfg.audioDeviceSetupXml == nullptr);
    }

    // Valid XML with legacy accent fallback and DEVICESETUP
    tempFile.replaceWithText(
        "<workspace theme=\"99\" accent=\"#ff8c2e\">"
        "  <themeOverrides contrast=\"1.2\" cornerRadius=\"10.0\" background=\"#181512\"/>"
        "  <audio>"
        "    <DEVICESETUP deviceType=\"Windows Audio\" audioOutputDeviceName=\"Speakers\"/>"
        "  </audio>"
        "</workspace>");
    {
        const auto cfg = loadStartupConfig(tempFile);
        CHECK(cfg.themePreset == workspace::presetCount - 1);
        REQUIRE(cfg.themeOverrides.accent.has_value());
        CHECK(*cfg.themeOverrides.accent == juce::Colour(0xffff8c2e));
        REQUIRE(cfg.themeOverrides.background.has_value());
        CHECK(*cfg.themeOverrides.background == juce::Colour(0xff181512));
        CHECK(cfg.themeOverrides.contrast == Catch::Approx(1.2f));
        CHECK(cfg.themeOverrides.cornerRadius == Catch::Approx(10.0f));
        REQUIRE(cfg.audioDeviceSetupXml != nullptr);
        CHECK(cfg.audioDeviceSetupXml->hasTagName("DEVICESETUP"));
        CHECK(cfg.audioDeviceSetupXml->getStringAttribute("audioOutputDeviceName") == "Speakers");
    }
}

TEST_CASE("Splash milestones and version badge reflect real Musika architecture", "[startup][splash]")
{
    CHECK(clampSplashPercent(-15.0) == 0);
    CHECK(clampSplashPercent(42.6) == 43);
    CHECK(clampSplashPercent(180.0) == 100);
    CHECK(clampSplashPercent(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(clampSplashPercent(std::numeric_limits<double>::infinity()) == 0);

    const auto badge = splashVersionBadgeText("0.8.0");
    CHECK(badge.startsWith("v0.8.0"));
    CHECK(badge.contains("32-bit float DSP"));
    CHECK_FALSE(badge.contains("64-bit"));
    CHECK(splashVersionBadgeText("v1.2.3").startsWith("v1.2.3"));

    int prevPct = -1;
    const std::array<SplashStage, 9> stages {{
        SplashStage::boot,
        SplashStage::audioEngine,
        SplashStage::workspaceSettings,
        SplashStage::pluginCatalog,
        SplashStage::sampleLibrary,
        SplashStage::workspaceUi,
        SplashStage::routingAndMidi,
        SplashStage::openingProject,
        SplashStage::ready
    }};
    for (const auto stage : stages)
    {
        const auto m = splashMilestoneFor(stage);
        const juce::String text(m.label);
        CHECK(m.percent >= prevPct);
        CHECK(m.percent <= 100);
        CHECK(text.isNotEmpty());
        CHECK_FALSE(text.containsIgnoreCase("CLAP"));
        CHECK_FALSE(text.containsIgnoreCase("CoreAudio"));
        prevPct = m.percent;
    }
    CHECK(prevPct == 100);
}

TEST_CASE("StartupSplashComponent renders dark, emerald, light, and custom-icon states cleanly", "[startup][splash]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    StartupSplashComponent splash(0, {}, {}, "0.8.0");
    splash.setAnimationsEnabled(false);
    splash.setStage(SplashStage::pluginCatalog);

    CHECK(splash.targetPercent() == splashMilestoneFor(SplashStage::pluginCatalog).percent);
    CHECK_FALSE(splash.isReadyState());

    const auto renderAndCheck = [&]()
    {
        juce::Image surface(juce::Image::ARGB, splash.getWidth(), splash.getHeight(), true);
        {
            juce::Graphics g(surface);
            splash.paint(g);
        }
        const auto p0 = surface.getPixelAt(0, 0).toDisplayString(true);
        const auto pc = surface.getPixelAt(surface.getWidth() / 2, surface.getHeight() / 2).toDisplayString(true);
        const auto pt = surface.getPixelAt(surface.getWidth() / 2, 10).toDisplayString(true);
        CAPTURE(p0, pc, pt, splash.getWidth(), splash.getHeight());
        CHECK(hasDistinctPixels(surface));
    };

    // Vector fallback on Slate, Emerald Lab, Daylight Studio
    renderAndCheck();
    splash.setTheme(6, {});
    renderAndCheck();
    splash.setTheme(8, {});
    splash.setStage(SplashStage::ready);
    CHECK(splash.isReadyState());
    renderAndCheck();

    // Synthetic brand icon recolouring smoke test
    juce::Image syntheticIcon(juce::Image::ARGB, 64, 64, true);
    {
        juce::Graphics ig(syntheticIcon);
        ig.setColour(juce::Colour(0xff02090b));
        ig.fillAll();
        ig.setColour(juce::Colour(0xff2ee87a));
        ig.drawEllipse(10.0f, 10.0f, 44.0f, 44.0f, 4.0f);
    }
    const auto recoloured = recolourSplashIcon(syntheticIcon, workspace::resolvePalette(3, {}));
    CHECK(recoloured.isValid());
    CHECK(hasDistinctPixels(recoloured));

    splash.setBrandIcon(syntheticIcon);
    splash.setTheme(3, {});
    renderAndCheck();
}
