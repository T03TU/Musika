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
