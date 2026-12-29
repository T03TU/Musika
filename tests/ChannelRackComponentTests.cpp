// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ui/ChannelRackComponent.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <vector>

using namespace musika;

namespace
{
juce::ToggleButton* findAudibleButton(ui::ChannelRackComponent& rack, const juce::String& channelName)
{
    const auto expectedTitle = "Enable " + channelName;
    for (int i = 0; i < rack.getNumChildComponents(); ++i)
    {
        if (auto* btn = dynamic_cast<juce::ToggleButton*>(rack.getChildComponent(i)))
            if (btn->getTitle() == expectedTitle)
                return btn;
    }
    return nullptr;
}

void sendRightClickToChild(ui::ChannelRackComponent&, juce::Component& child, bool shiftDown)
{
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto center = child.getLocalBounds().toFloat().getCentre();
    const auto now = juce::Time::getCurrentTime();
    const int baseMods = shiftDown ? juce::ModifierKeys::shiftModifier : 0;
    const juce::MouseEvent down(source, center, juce::ModifierKeys(baseMods | juce::ModifierKeys::rightButtonModifier),
                                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &child, &child, now, center, now, 1, false);
    const juce::MouseEvent up(source, center, juce::ModifierKeys(baseMods),
                              1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &child, &child, now, center, now, 1, false);
    child.mouseDown(down);
    child.mouseUp(up);
}
} // namespace

TEST_CASE("ChannelRack right-click on audible toggles literal solo across all channels and respects Shift+Right-Click")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    project.addChannel("Kick", {}, {});
    project.addChannel("Snare", {}, {});
    project.addAutomationChannel("Auto 1");

    const int kickId = project.channels[0].id;
    const int snareId = project.channels[1].id;
    const int autoId = project.channels[2].id;
    REQUIRE(kickId != snareId);
    REQUIRE(snareId != autoId);

    ui::ChannelRackComponent rack(project.patterns.front().data, project);
    rack.setBounds(0, 0, rack.contentWidth(), rack.contentHeight());
    rack.refreshRows();

    std::vector<int> soloCallbacks;
    rack.onSoloChannel = [&](int channelId) { soloCallbacks.push_back(channelId); };

    auto* kickBtn = findAudibleButton(rack, "Kick");
    auto* snareBtn = findAudibleButton(rack, "Snare");
    REQUIRE(kickBtn != nullptr);
    REQUIRE(snareBtn != nullptr);

    // Shift+Right-Click does NOT solo (leaves mute states and solo callbacks untouched)
    sendRightClickToChild(rack, *kickBtn, true);
    juce::PopupMenu::dismissAllActiveMenus();
    CHECK(soloCallbacks.empty());
    CHECK_FALSE(project.channels[0].mix.muted);
    CHECK_FALSE(project.channels[1].mix.muted);
    CHECK_FALSE(project.channels[2].mix.muted);

    // Right-click Kick solos Kick and mutes every other channel (including automation)
    sendRightClickToChild(rack, *kickBtn, false);
    REQUIRE(soloCallbacks.size() == 1);
    CHECK(soloCallbacks.back() == kickId);
    CHECK_FALSE(project.channels[0].mix.muted);
    CHECK(project.channels[1].mix.muted);
    CHECK(project.channels[2].mix.muted);

    // Switching solo from Kick to Snare solos Snare and mutes Kick and Auto 1
    snareBtn = findAudibleButton(rack, "Snare");
    REQUIRE(snareBtn != nullptr);
    sendRightClickToChild(rack, *snareBtn, false);
    REQUIRE(soloCallbacks.size() == 2);
    CHECK(soloCallbacks.back() == snareId);
    CHECK(project.channels[0].mix.muted);
    CHECK_FALSE(project.channels[1].mix.muted);
    CHECK(project.channels[2].mix.muted);

    // Right-clicking Snare again unconditionally unmutes every other channel
    snareBtn = findAudibleButton(rack, "Snare");
    REQUIRE(snareBtn != nullptr);
    sendRightClickToChild(rack, *snareBtn, false);
    REQUIRE(soloCallbacks.size() == 3);
    CHECK(soloCallbacks.back() == snareId);
    CHECK_FALSE(project.channels[0].mix.muted);
    CHECK_FALSE(project.channels[1].mix.muted);
    CHECK_FALSE(project.channels[2].mix.muted);

    // Works when a filter hides other channels (hide Automation channel)
    rack.setFilter(ui::ChannelRackComponent::Filter::audio);
    rack.setBounds(0, 0, rack.contentWidth(), rack.contentHeight());
    rack.refreshRows();
    kickBtn = findAudibleButton(rack, "Kick");
    REQUIRE(kickBtn != nullptr);

    sendRightClickToChild(rack, *kickBtn, false);
    CHECK_FALSE(project.channels[0].mix.muted);
    CHECK(project.channels[1].mix.muted);
    CHECK(project.channels[2].mix.muted); // hidden automation channel also muted

    kickBtn = findAudibleButton(rack, "Kick");
    REQUIRE(kickBtn != nullptr);
    sendRightClickToChild(rack, *kickBtn, false);
    CHECK_FALSE(project.channels[0].mix.muted);
    CHECK_FALSE(project.channels[1].mix.muted);
    CHECK_FALSE(project.channels[2].mix.muted); // hidden automation channel also unmuted
}

TEST_CASE("ChannelRack refreshActivityMeters drives left indicator light bar and respects muted state")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    project.addChannel("Kick", {}, {});
    project.addChannel("Muted", {}, {});
    project.channels[0].mix.muted = false;
    project.channels[1].mix.muted = true;

    ui::ChannelRackComponent rack(project.patterns.front().data, project);
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    rack.refreshRows();

    // Safe without callback
    rack.refreshActivityMeters();

    auto renderImage = [&]
    {
        juce::Image img(juce::Image::ARGB, rack.getWidth(), rack.getHeight(), true);
        juce::Graphics g(img);
        rack.paint(g);
        return img;
    };

    const int row0BarY = rack.instrumentRowY(0) + 27;
    const int row1BarY = rack.instrumentRowY(1) + 27;
    constexpr int barX = 9;

    const auto unlit = renderImage();

    rack.queryChannelActivity = [](int ch) { return (ch == 0 || ch == 1) ? 0.9f : 0.0f; };
    rack.refreshActivityMeters();
    const auto lit = renderImage();

    CHECK(lit.getPixelAt(barX, row0BarY) != unlit.getPixelAt(barX, row0BarY));
    CHECK(lit.getPixelAt(barX, row1BarY) == unlit.getPixelAt(barX, row1BarY)); // muted row stays unlit

    // Handles NaN, out-of-range values, and channel list resizing safely
    rack.queryChannelActivity = [](int ch)
    {
        if (ch == 0)
            return std::numeric_limits<float>::quiet_NaN();
        if (ch == 1)
            return 4.0f;
        return -1.0f;
    };
    project.addChannel("Extra", {}, {});
    rack.setSize(rack.contentWidth(), rack.contentHeight());
    rack.refreshRows();
    rack.refreshActivityMeters();
    const auto afterNan = renderImage();
    CHECK(afterNan.getPixelAt(barX, row0BarY) == unlit.getPixelAt(barX, row0BarY));
    CHECK(afterNan.getPixelAt(barX, row1BarY) == unlit.getPixelAt(barX, row1BarY));
}
