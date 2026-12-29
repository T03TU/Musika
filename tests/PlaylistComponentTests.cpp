// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ui/PlaylistComponent.h"
#include "ui/TimelineAutoScroller.h"
#include "ui/ViewportLayout.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>

using namespace musika;

TEST_CASE("Playlist playhead dragging follows the ruler after scrolling on both axes")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(600, 230);
    view.setViewedComponent(&playlist, false);
    playlist.fit();
    view.setViewPosition(180, 120);
    REQUIRE(view.getViewPosition() == juce::Point<int>(180, 120));

    std::vector<double> seeks;
    playlist.onSeek = [&](double beat) { seeks.push_back(beat); };
    const juce::Point<float> down(216.0f, 124.0f);
    const juce::Point<float> drag(270.0f, 185.0f);
    const auto event = [&](juce::Point<float> position, int modifiers, bool dragging)
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto time = juce::Time::getCurrentTime();
        return juce::MouseEvent(source, position, juce::ModifierKeys(modifiers), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &playlist, &playlist, time, down, time, 1, dragging);
    };
    const auto left = juce::ModifierKeys::leftButtonModifier;
    playlist.mouseDown(event(down, left, false));
    playlist.mouseDrag(event(drag, left, true));
    playlist.mouseUp(event(drag, 0, true));
    playlist.mouseDrag(event(drag, left, true));

    REQUIRE(seeks == std::vector<double> { 4.0, 6.0 });
    REQUIRE(project.clips.empty());
}

TEST_CASE("Fitting workspace content uses all space left by necessary scrollbars")
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::Viewport view;
    juce::Component content;
    view.setViewedComponent(&content, false);
    view.setSize(500, 300);
    ui::fillViewport(content, view, 250, 450);
    CHECK(view.getVerticalScrollBar().isVisible());
    CHECK_FALSE(view.getHorizontalScrollBar().isVisible());
    CHECK(content.getWidth() == view.getWidth() - view.getScrollBarThickness());

    view.setSize(800, 600);
    ui::fillViewport(content, view, 250, 450);
    CHECK_FALSE(view.getVerticalScrollBar().isVisible());
    CHECK(content.getLocalBounds() == view.getLocalBounds());
}

TEST_CASE("Playlist accepts a Rack source ID at the snapped position after scrolling")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    project.assets.push_back({ 7, {}, 48000, 96000, {}, true });
    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(500, 220);
    view.setViewedComponent(&playlist, false);
    playlist.fit();
    view.setViewPosition(145, 80);
    int edits = 0;
    playlist.onPlaceAudio = [&](int id, int lane, engine::Tick tick)
    {
        REQUIRE(project.placeAudio(id, lane, tick));
        ++edits;
    };
    const juce::DragAndDropTarget::SourceDetails valid { "musika-audio-source:7", nullptr, { 450, 170 } };
    REQUIRE(playlist.isInterestedInDragSource(valid));
    playlist.itemDropped({ valid.description, nullptr, { 450, 90 } });
    playlist.itemDropped(valid);
    playlist.itemDropped({ valid.description, nullptr, { 560, 170 } });
    CHECK(edits == 2);
    REQUIRE(project.clips.size() == 2);
    CHECK(project.clips[0].assetId == 7);
    CHECK(project.clips[0].lane == 2);
    CHECK(project.clips[0].start == 3 * engine::ticksPerBar);
    CHECK(project.clips[1].assetId == 7);
    CHECK(project.clips[1].start == 4 * engine::ticksPerBar);
    CHECK(project.assets.size() == 1);
    CHECK_FALSE(project.removeUnusedAudioSource(7));
    CHECK_FALSE(project.placeAudio(7, 2, engine::timelineLimit - engine::ticksPerStep));
    view.setViewedComponent(nullptr, false);
}

TEST_CASE("Playlist double-clicking a pattern clip invokes onOpenPattern and paints clips on channel 5+")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    for (int i = 0; i < 6; ++i)
        project.addChannel("Ch " + juce::String(i + 1), {}, {});
    engine::NamedPattern p3 { 3, engine::Pattern("Pattern 3") };
    for (int i = 0; i < 6; ++i)
        p3.data.addChannel("Ch " + juce::String(i + 1));
    p3.data.addNote(5, { 64, 0, engine::ticksPerBeat });
    project.patterns.push_back(std::move(p3));
    project.clips.push_back({ 1, 0, 0, 3 });

    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(600, 260);
    view.setViewedComponent(&playlist, false);
    playlist.fit();

    int openedPatternId = 0;
    playlist.onOpenPattern = [&](int id) { openedPatternId = id; };

    juce::Image canvas(juce::Image::ARGB, 600, 260, true);
    juce::Graphics g(canvas);
    playlist.paint(g);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> clipCenter(140.0f, 55.0f);
    const juce::MouseEvent dblClick(source, clipCenter, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                    &playlist, &playlist, now, clipCenter, now, 2, false);
    playlist.mouseDown(dblClick);
    CHECK(openedPatternId == 3);
    view.setViewedComponent(nullptr, false);
}

TEST_CASE("Playlist Ctrl+Drag selects multiple clips, moves them together, and deletes them")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    engine::NamedPattern p1 { 1, engine::Pattern("Pattern 1") };
    project.patterns.push_back(std::move(p1));
    project.clips.push_back({ 10, 0, 0, 1 });
    project.clips.push_back({ 11, 1, engine::ticksPerBar, 1 });
    project.clips.push_back({ 12, 2, 4 * engine::ticksPerBar, 1 });

    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(900, 320);
    view.setViewedComponent(&playlist, false);
    playlist.fit();

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto makeEvent = [&](juce::Point<float> pos, juce::Point<float> down, int mods, bool dragging)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(source, pos, juce::ModifierKeys(mods), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &playlist, &playlist, now, down, now, 1, dragging);
    };
    const int left = juce::ModifierKeys::leftButtonModifier;
    const int ctrlLeft = left | juce::ModifierKeys::ctrlModifier;
    const int ctrlShiftLeft = ctrlLeft | juce::ModifierKeys::shiftModifier;

    // 1. Ctrl+Drag across clips 10 and 11 (without placing a new pattern clip)
    const juce::Point<float> start(120.0f, 40.0f);
    const juce::Point<float> end(260.0f, 130.0f);
    playlist.mouseDown(makeEvent(start, start, ctrlLeft, false));
    playlist.mouseDrag(makeEvent(end, start, ctrlLeft, true));
    playlist.mouseUp(makeEvent(end, start, juce::ModifierKeys::ctrlModifier, true));
    REQUIRE(project.clips.size() == 3);
    REQUIRE(playlist.getSelectedClips() == std::set<int> { 10, 11 });
    CHECK(playlist.isClipSelected(10));
    CHECK(playlist.isClipSelected(11));
    CHECK_FALSE(playlist.isClipSelected(12));

    // 2. Ctrl+Shift+Drag adds clip 12 to the selection
    const juce::Point<float> addStart(550.0f, 165.0f);
    const juce::Point<float> addEnd(600.0f, 195.0f);
    playlist.mouseDown(makeEvent(addStart, addStart, ctrlShiftLeft, false));
    playlist.mouseDrag(makeEvent(addEnd, addStart, ctrlShiftLeft, true));
    playlist.mouseUp(makeEvent(addEnd, addStart, juce::ModifierKeys::ctrlModifier, true));
    REQUIRE(playlist.getSelectedClips() == std::set<int> { 10, 11, 12 });

    // 3. Re-select only 10 and 11, then drag clip 10 right by 1 bar -> both move by 1 bar
    playlist.mouseDown(makeEvent(start, start, ctrlLeft, false));
    playlist.mouseDrag(makeEvent(end, start, ctrlLeft, true));
    playlist.mouseUp(makeEvent(end, start, juce::ModifierKeys::ctrlModifier, true));
    REQUIRE(playlist.getSelectedClips() == std::set<int> { 10, 11 });

    const juce::Point<float> grabClip10(150.0f, 60.0f);
    const juce::Point<float> dropClip10(150.0f + static_cast<float>(playlist.pixelsPerBar), 60.0f);
    playlist.mouseDown(makeEvent(grabClip10, grabClip10, left, false));
    playlist.mouseDrag(makeEvent(dropClip10, grabClip10, left, true));
    playlist.mouseUp(makeEvent(dropClip10, grabClip10, 0, true));
    CHECK(project.clips[0].start == engine::ticksPerBar);
    CHECK(project.clips[1].start == 2 * engine::ticksPerBar);
    CHECK(project.clips[2].start == 4 * engine::ticksPerBar);

    // 4. Delete removes both selected clips
    REQUIRE(playlist.deleteSelection());
    REQUIRE(project.clips.size() == 1);
    CHECK(project.clips[0].id == 12);
    CHECK(playlist.getSelectedClips().empty());

    view.setViewedComponent(nullptr, false);
}

TEST_CASE("Playlist Ctrl+Drag on ruler sets normalized timeSelection and fires notifications")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(900, 320);
    view.setViewedComponent(&playlist, false);
    playlist.fit();

    std::vector<std::optional<std::pair<engine::Tick, engine::Tick>>> notifications;
    playlist.onTimeSelectionChanged = [&](std::optional<std::pair<engine::Tick, engine::Tick>> sel)
    {
        notifications.push_back(sel);
    };

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto makeEvent = [&](juce::Point<float> pos, juce::Point<float> down, int mods, bool dragging)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(source, pos, juce::ModifierKeys(mods), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &playlist, &playlist, now, down, now, 1, dragging);
    };
    const int left = juce::ModifierKeys::leftButtonModifier;
    const int ctrlLeft = left | juce::ModifierKeys::ctrlModifier;

    // Right-to-left Ctrl+Drag on the ruler (bar 4 -> bar 1) normalizes to [1 bar, 4 bars]
    const float barW = static_cast<float>(playlist.pixelsPerBar);
    const juce::Point<float> start(108.0f + 4.0f * barW, 16.0f);
    const juce::Point<float> end(108.0f + 1.0f * barW, 16.0f);
    playlist.mouseDown(makeEvent(start, start, ctrlLeft, false));
    playlist.mouseDrag(makeEvent(end, start, ctrlLeft, true));
    playlist.mouseUp(makeEvent(end, start, juce::ModifierKeys::ctrlModifier, true));

    const auto expected = std::make_pair(1 * engine::ticksPerBar, 4 * engine::ticksPerBar);
    REQUIRE(playlist.getTimeSelection() == std::optional<std::pair<engine::Tick, engine::Tick>> { expected });
    REQUIRE_FALSE(notifications.empty());
    CHECK(notifications.back() == std::optional<std::pair<engine::Tick, engine::Tick>> { expected });

    const std::size_t countBeforeClear = notifications.size();
    playlist.clearTimeSelection();
    CHECK_FALSE(playlist.getTimeSelection().has_value());
    REQUIRE(notifications.size() == countBeforeClear + 1);
    CHECK_FALSE(notifications.back().has_value());

    // Clearing again when already empty does not fire a duplicate notification
    playlist.clearTimeSelection();
    CHECK(notifications.size() == countBeforeClear + 1);

    view.setViewedComponent(nullptr, false);
}

TEST_CASE("TimelineAutoScroller handles off, page-turn, and continuous follow modes")
{
    ui::AutoScrollMetrics m;
    m.viewX = 100;
    m.viewWidth = 508;       // laneWidth = 400
    m.contentWidth = 1508;   // maxViewX = 1000
    m.fixedHeaderWidth = 108;
    m.leadInPx = 16;
    m.rightMarginPx = 24;
    m.continuousAnchor = 0.35f;

    // Off mode is always a no-op
    m.playheadX = m.fixedHeaderWidth + 600;
    CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::off, m).has_value());

    // Narrow viewport and non-scrollable content are no-ops
    {
        auto narrow = m;
        narrow.viewWidth = narrow.fixedHeaderWidth + 8;
        CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::page, narrow).has_value());
        CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, narrow).has_value());

        auto fits = m;
        fits.contentWidth = fits.viewWidth;
        CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::page, fits).has_value());
        CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, fits).has_value());
    }

    // Page-turn: inside visible viewport [100, 476) is a no-op
    m.playheadX = m.fixedHeaderWidth + 250;
    CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::page, m).has_value());

    // Page-turn: exiting right (playheadInLane == 476 >= visibleRight) turns page with lead-in
    m.playheadX = m.fixedHeaderWidth + 476;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::page, m) == std::optional<int> { 460 });

    // Page-turn: loop wrap jump-left (playheadInLane == 10 < visibleLeft == 100) clamps to 0
    m.playheadX = m.fixedHeaderWidth + 10;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::page, m) == std::optional<int> { 0 });

    // Page-turn: right-edge clamps to maxViewX (1000)
    m.playheadX = m.fixedHeaderWidth + 1200;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::page, m) == std::optional<int> { 1000 });

    // Continuous: 35% anchor on laneWidth 400 = 140 px
    m.playheadX = m.fixedHeaderWidth + 500;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, m) == std::optional<int> { 360 });

    // Continuous: already aligned at anchor -> no-op
    m.viewX = 360;
    CHECK_FALSE(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, m).has_value());

    // Continuous: left clamp to 0 and right clamp to maxViewX
    m.playheadX = m.fixedHeaderWidth + 50;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, m) == std::optional<int> { 0 });

    m.playheadX = m.fixedHeaderWidth + 1300;
    CHECK(ui::computeAutoScrollX(ui::AutoScrollMode::continuous, m) == std::optional<int> { 1000 });
}

TEST_CASE("Playlist Ctrl+Scroll zooms both axes within bounds and ignores plain scroll")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(900, 320);
    view.setViewedComponent(&playlist, false);
    playlist.fit();

    int zoomNotifications = 0;
    playlist.onZoomChanged = [&] { ++zoomNotifications; };

    const int startBarPx = playlist.pixelsPerBar;
    const int startLanePx = playlist.laneHeight;
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> pos(320.0f, 150.0f);
    const auto makeEvent = [&](int mods)
    {
        return juce::MouseEvent(source, pos, juce::ModifierKeys(mods), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                &playlist, &playlist, now, pos, now, 1, false);
    };
    const auto makeWheel = [](float deltaY)
    {
        juce::MouseWheelDetails w;
        w.deltaY = deltaY;
        return w;
    };

    // Plain scroll (no Ctrl) leaves zoom untouched
    playlist.mouseWheelMove(makeEvent(0), makeWheel(0.5f));
    CHECK(playlist.pixelsPerBar == startBarPx);
    CHECK(playlist.laneHeight == startLanePx);
    CHECK(zoomNotifications == 0);

    // Ctrl+Scroll Up increases both pixelsPerBar and laneHeight
    const int ctrl = juce::ModifierKeys::ctrlModifier;
    playlist.mouseWheelMove(makeEvent(ctrl), makeWheel(0.25f));
    const int zoomedInBar = playlist.pixelsPerBar;
    const int zoomedInLane = playlist.laneHeight;
    CHECK(zoomedInBar > startBarPx);
    CHECK(zoomedInLane > startLanePx);
    CHECK(zoomNotifications == 1);

    // Ctrl+Scroll Down decreases both
    playlist.mouseWheelMove(makeEvent(ctrl), makeWheel(-0.25f));
    CHECK(playlist.pixelsPerBar < zoomedInBar);
    CHECK(playlist.laneHeight < zoomedInLane);
    CHECK(zoomNotifications == 2);

    // Clamps cleanly at upper bounds (420, 140)
    for (int i = 0; i < 40; ++i)
        playlist.mouseWheelMove(makeEvent(ctrl), makeWheel(1.0f));
    CHECK(playlist.pixelsPerBar == 420);
    CHECK(playlist.laneHeight == 140);

    // Clamps cleanly at lower bounds (24, 28)
    for (int i = 0; i < 40; ++i)
        playlist.mouseWheelMove(makeEvent(ctrl), makeWheel(-1.0f));
    CHECK(playlist.pixelsPerBar == 24);
    CHECK(playlist.laneHeight == 28);

    view.setViewedComponent(nullptr, false);
}

TEST_CASE("Playlist custom lane colours and activity indicator meters paint cleanly with bounds safety")
{
    juce::ScopedJuceInitialiser_GUI gui;
    engine::Project project;
    juce::Viewport view;
    ui::PlaylistComponent playlist(project, view);
    view.setSize(600, 420);
    view.setViewedComponent(&playlist, false);
    playlist.fit();

    // Bounds safety on laneColour/setLaneColour
    CHECK(project.laneColour(-1) == 0u);
    CHECK(project.laneColour(project.lanes.size()) == 0u);
    project.setLaneColour(-1, 0xffff0000u);
    project.setLaneColour(project.lanes.size(), 0xffff0000u);
    CHECK(project.laneColour(0) == 0u);

    // Calling refreshActivityMeters without a callback is a safe no-op
    playlist.refreshActivityMeters();

    auto renderImage = [&]
    {
        juce::Image img(juce::Image::ARGB, 600, 420, true);
        juce::Graphics g(img);
        playlist.paint(g);
        return img;
    };

    constexpr int rulerHeight = 32;
    constexpr int headerWidth = 108;
    const int lane1MidY = rulerHeight + playlist.laneHeight + playlist.laneHeight / 2;
    const int lane0MidY = rulerHeight + playlist.laneHeight / 2;
    const int indicatorX = headerWidth - 7;

    const auto baseline = renderImage();

    // Setting a custom colour tints both lane 1 header and lane 1 body
    // (sample x=520 to stay outside the centered "Start your arrangement" empty-state card).
    project.setLaneColour(1, 0xffe06c75u);
    const auto coloured = renderImage();
    CHECK(coloured.getPixelAt(30, lane1MidY) != baseline.getPixelAt(30, lane1MidY));
    CHECK(coloured.getPixelAt(520, lane1MidY) != baseline.getPixelAt(520, lane1MidY));
    CHECK(coloured.getPixelAt(30, lane0MidY) == baseline.getPixelAt(30, lane0MidY));

    // Active indicator level brightens only the active lane's right-edge light bar
    float lane1Level = 0.9f;
    playlist.queryLaneActivity = [&](int lane) { return lane == 1 ? lane1Level : 0.0f; };
    playlist.refreshActivityMeters();
    const auto lit = renderImage();
    CHECK(lit.getPixelAt(indicatorX, lane1MidY) != coloured.getPixelAt(indicatorX, lane1MidY));
    CHECK(lit.getPixelAt(indicatorX, lane0MidY) == coloured.getPixelAt(indicatorX, lane0MidY));

    // Clamps out-of-range / NaN values and handles lane count growth/shrink safely
    playlist.queryLaneActivity = [](int lane)
    {
        if (lane == 0)
            return std::numeric_limits<float>::quiet_NaN();
        if (lane == 1)
            return 5.0f;
        return -2.0f;
    };
    project.lanes.add("Lane 7");
    playlist.refreshActivityMeters();
    project.lanes.remove(project.lanes.size() - 1);
    playlist.refreshActivityMeters();
    lane1Level = 0.0f;
    playlist.queryLaneActivity = [](int) { return 0.0f; };
    playlist.refreshActivityMeters();

    view.setViewedComponent(nullptr, false);
}
