// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ui/PlaylistComponent.h"
#include "ui/ViewportLayout.h"
#include <catch2/catch_test_macros.hpp>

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
