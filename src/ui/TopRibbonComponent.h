// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "AudioMonitorComponent.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace musika::ui
{
enum class RibbonSectionId
{
    project = 0,
    pattern,
    transport,
    metronome,
    tempo,
    input,
    monitor,
    settings,
    editors,
    workspace,
    count
};

inline constexpr std::size_t ribbonSectionCount = static_cast<std::size_t>(RibbonSectionId::count);

juce::String defaultSectionName(RibbonSectionId id);
juce::String sectionXmlKey(RibbonSectionId id);
std::optional<RibbonSectionId> sectionFromXmlKey(const juce::String& key);

struct RibbonSectionConfig
{
    RibbonSectionId id { RibbonSectionId::project };
    int row { 0 };
    int order { 0 };
    bool visible { true };
    juce::String customName;

    juce::String displayName() const;
    bool operator==(const RibbonSectionConfig&) const noexcept = default;
};

enum class RibbonDisplayMode : std::uint8_t
{
    AlwaysVisible = 0,
    AutoHide,
    Hidden,
    Floating
};

enum class RibbonDensity : std::uint8_t
{
    Compact = 0,
    Default,
    Comfortable
};

struct RibbonPreferences
{
    bool showSectionHeaders { true };
    AudioMonitorComponent::Mode monitorMode { AudioMonitorComponent::Mode::Combined };
    RibbonDisplayMode displayMode { RibbonDisplayMode::AlwaysVisible };
    RibbonDensity density { RibbonDensity::Default };
    std::array<RibbonSectionConfig, ribbonSectionCount> sections {};

    static constexpr float densityScale(RibbonDensity d) noexcept
    {
        switch (d)
        {
            case RibbonDensity::Compact:     return 0.82f;
            case RibbonDensity::Comfortable: return 1.22f;
            case RibbonDensity::Default:
            default:                         return 1.00f;
        }
    }

    static RibbonPreferences defaults();
    void sanitise();

    std::vector<RibbonSectionId> orderedSectionsForRow(int row, bool includeHidden = false) const;
    void moveSection(RibbonSectionId id, int targetRow, int targetOrder);
    void setSectionVisible(RibbonSectionId id, bool visible);
    void setSectionName(RibbonSectionId id, const juce::String& name);
    void resetSection(RibbonSectionId id);
    void resetAll();

    std::unique_ptr<juce::XmlElement> toXml() const;
    static RibbonPreferences fromXml(const juce::XmlElement* xml);

    bool operator==(const RibbonPreferences&) const noexcept = default;
};

class TopRibbonComponent final : public juce::Component,
                                 public juce::DragAndDropTarget
{
public:
    static constexpr int row0Height = 56;
    static constexpr int row1Height = 43;
    static constexpr int sectionHeaderHeight = 14;
    static constexpr int autoHideStripHeight = 10;

    struct SectionMetrics
    {
        int minWidth { 90 };
        int preferredWidth { 160 };
        bool flexible { false };
    };

    using LayoutCallback = std::function<void(juce::Rectangle<int>)>;

    TopRibbonComponent();
    ~TopRibbonComponent() override;

    void configureSection(RibbonSectionId id, const SectionMetrics& metrics, LayoutCallback layout);
    juce::Component& sectionBody(RibbonSectionId id);
    const juce::Component& sectionBody(RibbonSectionId id) const;

    void setPreferences(const RibbonPreferences& newPreferences);
    const RibbonPreferences& preferences() const noexcept { return prefs; }

    float densityScale() const noexcept { return RibbonPreferences::densityScale(prefs.density); }
    void setAutoHideExpanded(bool expanded);
    bool isAutoHideExpanded() const noexcept { return autoHideExpanded; }
    bool isFloatingStyle() const noexcept
    {
        return prefs.displayMode == RibbonDisplayMode::Floating
            || (prefs.displayMode == RibbonDisplayMode::AutoHide && autoHideExpanded);
    }
    bool isCollapsedAutoHide() const noexcept
    {
        return prefs.displayMode == RibbonDisplayMode::AutoHide && !autoHideExpanded;
    }
    bool isDragActive() const noexcept { return activeDropTarget.has_value(); }

    int preferredHeight() const;
    juce::Rectangle<int> rowBounds(int row) const;
    juce::Rectangle<int> sectionBounds(RibbonSectionId id) const;

    std::function<void(const RibbonPreferences&)> onPreferencesChanged;
    std::function<void()> onLayoutHeightChanged;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;

    bool isInterestedInDragSource(const SourceDetails& details) override;
    void itemDragEnter(const SourceDetails& details) override;
    void itemDragMove(const SourceDetails& details) override;
    void itemDragExit(const SourceDetails& details) override;
    void itemDropped(const SourceDetails& details) override;

private:
    class SectionFrame;

    struct SectionSlot
    {
        SectionMetrics metrics;
        LayoutCallback layout;
        std::unique_ptr<SectionFrame> frame;
    };

    struct DropTarget
    {
        int row { 0 };
        int order { 0 };
        juce::Rectangle<int> indicatorBounds;
    };

    static std::size_t indexOf(RibbonSectionId id) noexcept { return static_cast<std::size_t>(id); }
    int effectiveRowHeight(int row) const noexcept;
    void applyPreferencesToFrames();
    void updateLayout();
    std::optional<DropTarget> dropTargetAt(juce::Point<int> pos) const;
    void showSectionContextMenu(RibbonSectionId id, juce::Component& anchor);
    void promptRenameSection(RibbonSectionId id);
    void notifyPreferencesChanged();

    RibbonPreferences prefs;
    bool autoHideExpanded { false };
    std::array<SectionSlot, ribbonSectionCount> slots;
    std::array<juce::Rectangle<int>, 2> cachedRowBounds;
    std::optional<DropTarget> activeDropTarget;
};
}
