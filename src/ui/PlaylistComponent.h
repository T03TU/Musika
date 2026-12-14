#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include <optional>

namespace musika::ui
{
class PlaylistComponent : public juce::Component,
                          public juce::DragAndDropTarget,
                          public juce::FileDragAndDropTarget
{
public:
    PlaylistComponent(engine::Project& state, juce::Viewport& viewport);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int x, int y) override;
    void fit();
    void clearSelection() noexcept;
    bool deleteSelection();
    void addLane();

    int patternId { 1 };
    engine::Tick snap { engine::ticksPerBar };
    int pixelsPerBar { 108 };
    double playhead { -1.0 };
    std::function<void()> onEdit;
    std::function<void(double)> onSeek;
    std::function<void(const juce::File&, int, engine::Tick)> onImport;
    std::function<void(int, int, engine::Tick)> onPlaceAudio;
    std::function<void(int, int, engine::Tick)> onPlacePattern;
    std::function<void(int)> onRelink;
    std::function<void(int)> onOpenAudioSampler;
    std::function<void(const juce::String&)> onStatus;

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
    static constexpr int headerWidth = 108;
    static constexpr int rulerHeight = 32;
    static constexpr int laneHeight = 62;

    float xAt(double beat) const noexcept;
    engine::Tick tickAt(int x, bool nearest = false) const noexcept;
    int laneAt(int y) const noexcept;
    bool isAudioDropPosition(int x, int y) const noexcept;
    juce::Rectangle<float> bounds(const engine::Clip&) const;
    engine::Clip* clipById(int);
    void seekFromRuler(int x);
    void showClipMenu(int id, engine::Tick at);
    void renameLane(int lane);
    void eraseSelected();
    void commit();

    engine::Project& project;
    juce::Viewport& view;
    mutable std::vector<CachedWave> samplerPeaks;
    int selected {};
    bool seeking {};
    std::optional<engine::Clip> original, preview;
    Gesture gesture {};
};
}
