// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>
#include <optional>

namespace musika::ui
{
enum class Pane { rack, piano, playlist, mixer };

class Workspace : public juce::Component, public juce::DragAndDropTarget
{
public:
    enum class Edge { left, right, top, bottom };
    using Bounds = juce::Rectangle<int>;
    static constexpr std::array panes { Pane::rack, Pane::piano, Pane::playlist, Pane::mixer };
    static const char* name(Pane);

    Workspace();
    ~Workspace() override;

    juce::Component& content(Pane);
    void setContentLayout(Pane, std::function<void(Bounds)>);
    void setCaption(Pane, const juce::String&);
    void show(Pane);
    void close(Pane);
    void floatPane(Pane);
    void dock(Pane, Edge, std::optional<Pane> beside = {});
    void toggleMaximise();
    void reset(bool showMixer = true);
    bool isOpen(Pane) const;
    bool isDocked(Pane) const;
    bool isMaximised() const noexcept { return maximised; }
    std::optional<Pane> active() const { return activePane; }
    Bounds paneBounds(Pane) const;

    std::unique_ptr<juce::XmlElement> save() const;
    bool restore(const juce::XmlElement&);
    std::function<void()> onLayoutChanged, onFocusChanged;
    std::function<void(const juce::String&)> onAddInstrument;

    void resized() override;
    void paintOverChildren(juce::Graphics&) override;
    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

private:
    struct PaneFrame;
    struct Divider;
    struct DockNode;
    struct PaneState { bool open {}; Bounds floating; };
    struct Target { Edge edge; std::optional<Pane> beside; Bounds preview; };

    static std::size_t index(Pane pane) { return static_cast<std::size_t>(pane); }
    void activate(Pane);
    void selectFallback();
    void notifyLayout();
    Bounds fitFloating(Bounds) const;
    Bounds defaultFloating(Pane) const;
    juce::Point<int> minimum(const DockNode*) const;
    void arrange(DockNode*, Bounds, std::size_t& nextDivider);
    void changeSplit(Divider&, int position);
    void showPaneMenu(Pane, juce::Component&);
    void dragPane(Pane, Bounds, juce::Point<int> delta, juce::Point<int> pointer, bool resize);
    void endDrag(Pane, bool resize);
    std::optional<Target> targetAt(juce::Point<int>) const;

    std::array<std::unique_ptr<PaneFrame>, panes.size()> frames;
    std::array<std::unique_ptr<Divider>, panes.size() - 1> dividers;
    std::array<PaneState, panes.size()> states;
    std::unique_ptr<DockNode> root;
    std::array<Pane, panes.size()> stacking = panes;
    std::optional<Pane> activePane;
    std::optional<Target> target;
    bool maximised {};
};
}
