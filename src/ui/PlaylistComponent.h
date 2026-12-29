// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace musika::ui
{
class PlaylistComponent : public juce::Component,
                          public juce::DragAndDropTarget,
                          public juce::FileDragAndDropTarget
{
public:
    enum class ClipFocus { audio, automation, pattern };

    PlaylistComponent(engine::Project& state, juce::Viewport& viewport);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int x, int y) override;
    void fit();
    void repaintPlayhead(double prevBeat, double nextBeat);
    void refreshActivityMeters();
    void clearSelection() noexcept;
    bool selectAutomationClip(int channelId);
    bool selectClipById(int clipId);
    bool deleteSelection();
    void addLane();

    void setClipFocus(ClipFocus focus) noexcept { clipFocus = focus; repaint(); }
    ClipFocus getClipFocus() const noexcept { return clipFocus; }

    void setTimeSelection(engine::Tick startTick, engine::Tick endTick);
    const std::optional<std::pair<engine::Tick, engine::Tick>>& getTimeSelection() const noexcept { return timeSelection; }
    void clearTimeSelection() noexcept;
    const std::set<int>& getSelectedAutomationNodes() const noexcept { return selectedAutoNodes; }
    void clearAutomationNodeSelection() noexcept { selectedAutoNodes.clear(); repaint(); }
    const std::set<int>& getSelectedClips() const noexcept { return selectedClips; }
    bool isClipSelected(int clipId) const noexcept { return clipId != 0 && (clipId == selected || selectedClips.count(clipId) > 0); }
    bool isInteracting() const noexcept
    {
        return seeking || rulerSelecting || clipMarquee || original.has_value()
            || !multiOriginal.empty() || autoGesture != AutoGesture::none;
    }

    int patternId { 1 };
    engine::Tick snap { engine::ticksPerBar };
    int pixelsPerBar { 108 };
    int laneHeight { defaultLaneHeight };
    static constexpr int defaultLaneHeight = 62;
    double playhead { -1.0 };
    double startMarkerBeat { 0.0 };
    bool stepMode { false };
    bool slideMode { false };
    bool loopEnabled { true };
    std::optional<std::pair<engine::Tick, engine::Tick>> timeSelection;

    std::function<void()> onEdit;
    std::function<void()> onZoomChanged;
    std::function<void(double)> onSeek;
    std::function<void(std::optional<std::pair<engine::Tick, engine::Tick>>)> onTimeSelectionChanged;
    std::function<void(const juce::File&, int, engine::Tick)> onImport;
    std::function<void(int, int, engine::Tick)> onPlaceAudio;
    std::function<void(int, int, engine::Tick)> onPlacePattern;
    std::function<void(int channelId, int lane, engine::Tick tick)> onPlaceAutomation;
    std::function<void(int)> onRelink;
    std::function<void(int)> onOpenAudioSampler;
    std::function<void(int patternId)> onOpenPattern;
    std::function<void(int channelId)> onOpenAutomationEditor;
    std::function<void(int clipId, int paramIndex)> onAutomateAudioClip;
    std::function<void(const juce::File&)> onOpenInExternalEditor;
    std::function<void(const juce::String&)> onStatus;
    std::function<float(int laneIndex)> queryLaneActivity;

private:
    struct CachedWave
    {
        const engine::Sample* sample {};
        int frames {};
        int channels {};
        std::array<float, 512> peaks {};
    };
    const std::array<float, 512>& peaksForSample(const engine::Sample&) const;

    enum class Gesture { move, trimLeft, trimRight, slip, fadeIn, fadeOut };
    enum class AutoGesture { none, moveNodes, bendTension, marquee, drawSteps, drawHoldSteps };

    static constexpr int headerWidth = 108;
    static constexpr int rulerHeight = 32;
    static constexpr float autoHeaderHeight = 18.0f;

    float xAt(double beat) const noexcept;
    engine::Tick tickAt(int x, bool nearest = false) const noexcept;
    int laneAt(int y) const noexcept;
    bool isAudioDropPosition(int x, int y) const noexcept;
    juce::Rectangle<float> bounds(const engine::Clip&) const;
    juce::Rectangle<float> automationBodyRect(const juce::Rectangle<float>& area) const noexcept;
    engine::Clip* clipById(int);
    const engine::Clip* findHitClip(juce::Point<float> pos) const;
    void seekFromRuler(int x);
    void showClipMenu(int id, engine::Tick at);
    void showAutomationHeaderMenu(int id, engine::Tick at);
    void showAutomationNodeMenu(int clipId, int nodeIdx);
    void showAutomationCurveMenu(int clipId, int nodeIdx);
    void promptNodeValueDialog(int clipId, int nodeIdx);
    void showLaneMenu(int lane);
    void changeLaneColour(int lane);
    void renameLane(int lane);
    void eraseSelected();
    void setSingleSelection(int clipId) noexcept;
    void syncPrimarySelection() noexcept;
    void commit();

    bool handleAutomationBodyMouseDown(const engine::Clip& clip, const juce::MouseEvent& e);
    void handleAutomationBodyMouseDrag(const juce::MouseEvent& e);
    void handleAutomationBodyMouseUp();
    int hitTestAutoNode(const engine::Clip& clip, const engine::AutomationClipData& data, juce::Point<float> pos) const;
    int hitTestAutoTension(const engine::Clip& clip, const engine::AutomationClipData& data, juce::Point<float> pos) const;
    engine::Tick autoTickAtX(const engine::Clip& clip, const juce::Rectangle<float>& body, float px, bool applySnap) const noexcept;
    double autoValueAtY(const juce::Rectangle<float>& body, float py) const noexcept;
    juce::Point<float> autoPointFor(const engine::Clip& clip, const juce::Rectangle<float>& body, engine::Tick tick, double value) const noexcept;
    int insertOrUpdateAutoNode(engine::AutomationClipData& data, engine::Tick tick, double value, engine::CurveType curve);
    void zoomToFitHorizontal();

    engine::Project& project;
    juce::Viewport& view;
    mutable std::vector<CachedWave> samplerPeaks;
    int selected {};
    std::set<int> selectedClips;
    ClipFocus clipFocus { ClipFocus::pattern };
    bool seeking {};
    bool rulerSelecting {};
    engine::Tick rulerAnchorTick {};
    bool clipMarquee {};
    bool clipMarqueeAdditive {};
    std::set<int> clipMarqueeBase;
    juce::Rectangle<float> clipMarqueeRect;
    std::optional<engine::Clip> original, preview;
    std::vector<engine::Clip> multiOriginal, multiPreview;
    Gesture gesture {};

    // Automation clip inline editing state
    std::set<int> selectedAutoNodes;
    AutoGesture autoGesture { AutoGesture::none };
    int autoEditClipId {};
    int autoEditChannelId {};
    int autoDragAnchorNode { -1 };
    engine::Tick autoDragStartTick {};
    double autoDragStartValue {};
    double autoTensionStart {};
    std::vector<engine::AutomationNode> autoOriginalNodes;
    std::set<int> autoMarqueeBase;
    bool autoMarqueeToggle { false };
    juce::Rectangle<float> autoMarqueeRect;
    std::optional<double> copiedAutoValue;
    std::vector<float> lastLaneActivity;
};
}
