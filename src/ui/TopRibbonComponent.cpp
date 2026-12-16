// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "TopRibbonComponent.h"
#include "WorkspaceTheme.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
namespace
{
constexpr int outerPadX = 6;
constexpr int outerPadY = 4;
constexpr int rowGap = 4;
constexpr int sectionGap = 6;
const juce::String dragSourcePrefix { "musika.ribbon.section:" };

struct SectionMeta
{
    RibbonSectionId id;
    const char* key;
    const char* defaultName;
    int defaultRow;
    int defaultOrder;
};

constexpr std::array<SectionMeta, ribbonSectionCount> sectionTable { {
    { RibbonSectionId::project,   "project",   "Project",   0, 0 },
    { RibbonSectionId::pattern,   "pattern",   "Pattern",   0, 1 },
    { RibbonSectionId::transport, "transport", "Transport", 0, 2 },
    { RibbonSectionId::metronome, "metronome", "Metronome", 0, 3 },
    { RibbonSectionId::tempo,     "tempo",     "Tempo",     0, 4 },
    { RibbonSectionId::input,     "input",     "Input",     1, 0 },
    { RibbonSectionId::monitor,   "monitor",   "Monitor",   1, 3 },
    { RibbonSectionId::settings,  "settings",  "Settings",  1, 1 },
    { RibbonSectionId::editors,   "editors",   "Editors",   1, 2 },
    { RibbonSectionId::workspace, "workspace", "Workspace", 1, 4 }
} };

const char* displayModeToString(RibbonDisplayMode m) noexcept
{
    switch (m)
    {
        case RibbonDisplayMode::AutoHide:      return "autoHide";
        case RibbonDisplayMode::Hidden:        return "hidden";
        case RibbonDisplayMode::Floating:      return "floating";
        case RibbonDisplayMode::AlwaysVisible:
        default:                             return "alwaysVisible";
    }
}

RibbonDisplayMode displayModeFromString(const juce::String& value) noexcept
{
    if (value == "autoHide") return RibbonDisplayMode::AutoHide;
    if (value == "hidden")   return RibbonDisplayMode::Hidden;
    if (value == "floating") return RibbonDisplayMode::Floating;
    return RibbonDisplayMode::AlwaysVisible;
}

const char* densityToString(RibbonDensity d) noexcept
{
    switch (d)
    {
        case RibbonDensity::Compact:     return "compact";
        case RibbonDensity::Comfortable: return "comfortable";
        case RibbonDensity::Default:
        default:                         return "default";
    }
}

RibbonDensity densityFromString(const juce::String& value) noexcept
{
    if (value == "compact")     return RibbonDensity::Compact;
    if (value == "comfortable") return RibbonDensity::Comfortable;
    return RibbonDensity::Default;
}

const SectionMeta& metaFor(RibbonSectionId id) noexcept
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx < sectionTable.size())
        return sectionTable[idx];
    return sectionTable.front();
}

juce::String monitorModeToString(AudioMonitorComponent::Mode mode)
{
    switch (mode)
    {
        case AudioMonitorComponent::Mode::Combined:     return "combined";
        case AudioMonitorComponent::Mode::Oscilloscope: return "oscilloscope";
        case AudioMonitorComponent::Mode::StereoMeter:  return "meter";
    }
    return "combined";
}

AudioMonitorComponent::Mode monitorModeFromString(const juce::String& value)
{
    if (value.equalsIgnoreCase("oscilloscope"))
        return AudioMonitorComponent::Mode::Oscilloscope;
    if (value.equalsIgnoreCase("meter") || value.equalsIgnoreCase("stereometer"))
        return AudioMonitorComponent::Mode::StereoMeter;
    return AudioMonitorComponent::Mode::Combined;
}
} // namespace

juce::String defaultSectionName(RibbonSectionId id)
{
    return metaFor(id).defaultName;
}

juce::String sectionXmlKey(RibbonSectionId id)
{
    return metaFor(id).key;
}

std::optional<RibbonSectionId> sectionFromXmlKey(const juce::String& key)
{
    for (const auto& meta : sectionTable)
    {
        if (key.equalsIgnoreCase(meta.key))
            return meta.id;
    }
    return std::nullopt;
}

juce::String RibbonSectionConfig::displayName() const
{
    const auto trimmed = customName.trim();
    return trimmed.isNotEmpty() ? trimmed : defaultSectionName(id);
}

RibbonPreferences RibbonPreferences::defaults()
{
    RibbonPreferences result;
    result.showSectionHeaders = true;
    result.monitorMode = AudioMonitorComponent::Mode::Combined;
    for (std::size_t i = 0; i < ribbonSectionCount; ++i)
    {
        const auto& meta = sectionTable[i];
        result.sections[i] = RibbonSectionConfig {
            meta.id,
            meta.defaultRow,
            meta.defaultOrder,
            true,
            {}
        };
    }
    return result;
}

void RibbonPreferences::sanitise()
{
    for (std::size_t i = 0; i < ribbonSectionCount; ++i)
    {
        auto& cfg = sections[i];
        cfg.id = static_cast<RibbonSectionId>(i);
        cfg.row = juce::jlimit(0, 1, cfg.row);
        cfg.customName = cfg.customName.trim();
    }

    for (int row = 0; row <= 1; ++row)
    {
        std::vector<std::size_t> indices;
        for (std::size_t i = 0; i < ribbonSectionCount; ++i)
        {
            if (sections[i].row == row)
                indices.push_back(i);
        }

        std::stable_sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b)
        {
            if (sections[a].order != sections[b].order)
                return sections[a].order < sections[b].order;
            return a < b;
        });

        for (int order = 0; order < static_cast<int>(indices.size()); ++order)
            sections[indices[static_cast<std::size_t>(order)]].order = order;
    }
}

std::vector<RibbonSectionId> RibbonPreferences::orderedSectionsForRow(int row, bool includeHidden) const
{
    std::vector<const RibbonSectionConfig*> matching;
    for (const auto& cfg : sections)
    {
        if (cfg.row == row && (includeHidden || cfg.visible))
            matching.push_back(&cfg);
    }

    std::stable_sort(matching.begin(), matching.end(), [](const RibbonSectionConfig* a, const RibbonSectionConfig* b)
    {
        if (a->order != b->order)
            return a->order < b->order;
        return static_cast<int>(a->id) < static_cast<int>(b->id);
    });

    std::vector<RibbonSectionId> result;
    result.reserve(matching.size());
    for (const auto* cfg : matching)
        result.push_back(cfg->id);
    return result;
}

void RibbonPreferences::moveSection(RibbonSectionId id, int targetRow, int targetOrder)
{
    const int clampedRow = juce::jlimit(0, 1, targetRow);
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= ribbonSectionCount)
        return;

    auto rowList = orderedSectionsForRow(clampedRow, true);
    rowList.erase(std::remove(rowList.begin(), rowList.end(), id), rowList.end());

    const int insertPos = juce::jlimit(0, static_cast<int>(rowList.size()), targetOrder);
    rowList.insert(rowList.begin() + insertPos, id);

    sections[idx].row = clampedRow;
    for (int i = 0; i < static_cast<int>(rowList.size()); ++i)
        sections[static_cast<std::size_t>(rowList[static_cast<std::size_t>(i)])].order = i;

    sanitise();
}

void RibbonPreferences::setSectionVisible(RibbonSectionId id, bool visible)
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx < ribbonSectionCount)
        sections[idx].visible = visible;
}

void RibbonPreferences::setSectionName(RibbonSectionId id, const juce::String& name)
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx < ribbonSectionCount)
        sections[idx].customName = name.trim();
}

void RibbonPreferences::resetSection(RibbonSectionId id)
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= ribbonSectionCount)
        return;

    const auto& meta = metaFor(id);
    sections[idx] = RibbonSectionConfig {
        meta.id,
        meta.defaultRow,
        meta.defaultOrder,
        true,
        {}
    };
    sanitise();
}

void RibbonPreferences::resetAll()
{
    *this = defaults();
}

std::unique_ptr<juce::XmlElement> RibbonPreferences::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement>("ribbon");
    xml->setAttribute("showSectionHeaders", showSectionHeaders);
    xml->setAttribute("monitorMode", monitorModeToString(monitorMode));
    xml->setAttribute("displayMode", displayModeToString(displayMode));
    xml->setAttribute("density", densityToString(density));

    for (const auto& cfg : sections)
    {
        auto* item = xml->createNewChildElement("Section");
        item->setAttribute("id", sectionXmlKey(cfg.id));
        item->setAttribute("row", cfg.row);
        item->setAttribute("order", cfg.order);
        item->setAttribute("visible", cfg.visible);
        if (cfg.customName.isNotEmpty())
            item->setAttribute("customName", cfg.customName);
    }

    return xml;
}

RibbonPreferences RibbonPreferences::fromXml(const juce::XmlElement* xml)
{
    auto result = defaults();
    if (xml == nullptr)
        return result;

    result.showSectionHeaders = xml->getBoolAttribute("showSectionHeaders", true);
    result.monitorMode = monitorModeFromString(xml->getStringAttribute("monitorMode", "combined"));
    result.displayMode = displayModeFromString(xml->getStringAttribute("displayMode", "alwaysVisible"));
    result.density = densityFromString(xml->getStringAttribute("density", "default"));

    for (const auto* child : xml->getChildIterator())
    {
        if (!child->hasTagName("Section"))
            continue;

        const auto idOpt = sectionFromXmlKey(child->getStringAttribute("id"));
        if (!idOpt.has_value())
            continue;

        auto& cfg = result.sections[static_cast<std::size_t>(*idOpt)];
        cfg.row = child->getIntAttribute("row", cfg.row);
        cfg.order = child->getIntAttribute("order", cfg.order);
        cfg.visible = child->getBoolAttribute("visible", cfg.visible);
        cfg.customName = child->getStringAttribute("customName", {});
    }

    result.sanitise();
    return result;
}

class TopRibbonComponent::SectionFrame final : public juce::Component
{
public:
    SectionFrame(TopRibbonComponent& ownerRef, RibbonSectionId sectionId)
        : owner(ownerRef), id(sectionId)
    {
        addAndMakeVisible(body);
        setRepaintsOnMouseActivity(true);
    }

    juce::Component& getBody() noexcept { return body; }
    const juce::Component& getBody() const noexcept { return body; }

    void setDisplayTitle(const juce::String& title)
    {
        if (displayTitle != title)
        {
            displayTitle = title;
            repaint();
        }
    }

    void setShowHeader(bool shouldShow)
    {
        if (showHeader != shouldShow)
        {
            showHeader = shouldShow;
            resized();
            repaint();
        }
    }

    void setLayoutCallback(LayoutCallback cb)
    {
        layoutCallback = std::move(cb);
        if (layoutCallback && getWidth() > 0 && getHeight() > 0)
            layoutCallback(body.getLocalBounds());
    }

    void resized() override
    {
        auto area = getLocalBounds();
        if (showHeader)
            area.removeFromTop(sectionHeaderHeight);
        area.reduce(4, 2);
        body.setBounds(area);
        if (layoutCallback)
            layoutCallback(body.getLocalBounds());
    }

    void paint(juce::Graphics& g) override
    {
        const auto& pal = workspace::colours(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const float radius = juce::jmin(6.0f, workspace::cornerRadius(*this));

        g.setColour(pal.panel.brighter(0.03f));
        g.fillRoundedRectangle(bounds, radius);
        g.setColour(pal.line.withAlpha(0.75f));
        g.drawRoundedRectangle(bounds, radius, 1.0f);

        if (!showHeader)
            return;

        auto headerRect = getLocalBounds().removeFromTop(sectionHeaderHeight).reduced(6, 0);
        const bool hovered = isMouseOver(true);

        if (hovered)
        {
            const float gripX = static_cast<float>(headerRect.getRight() - 10);
            const float gripY = static_cast<float>(headerRect.getCentreY()) - 2.0f;
            g.setColour(pal.muted.withAlpha(0.7f));
            for (int col = 0; col < 3; ++col)
            {
                for (int row = 0; row < 2; ++row)
                    g.fillEllipse(gripX + col * 3.5f, gripY + row * 3.5f, 1.5f, 1.5f);
            }
            headerRect.removeFromRight(14);
        }

        g.setColour(hovered ? pal.text.withAlpha(0.88f) : pal.muted);
        g.setFont(workspace::font(9.5f, juce::Font::bold));
        g.drawText(displayTitle.toUpperCase(), headerRect, juce::Justification::centredLeft, true);

        g.setColour(pal.line.withAlpha(0.45f));
        g.drawHorizontalLine(sectionHeaderHeight, 4.0f, static_cast<float>(getWidth() - 4));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        dragStarted = false;
        if (event.mods.isPopupMenu())
        {
            owner.showSectionContextMenu(id, *this);
            return;
        }
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragStarted || event.mods.isPopupMenu() || !event.mods.isLeftButtonDown())
            return;
        if (event.getDistanceFromDragStart() < 6)
            return;

        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragStarted = true;
            container->startDragging(dragSourcePrefix + sectionXmlKey(id), this);
        }
    }

private:
    TopRibbonComponent& owner;
    RibbonSectionId id;
    juce::Component body;
    juce::String displayTitle;
    bool showHeader { true };
    bool dragStarted { false };
    LayoutCallback layoutCallback;
};

TopRibbonComponent::TopRibbonComponent()
    : prefs(RibbonPreferences::defaults())
{
    for (std::size_t i = 0; i < ribbonSectionCount; ++i)
    {
        const auto id = static_cast<RibbonSectionId>(i);
        slots[i].frame = std::make_unique<SectionFrame>(*this, id);
        addAndMakeVisible(*slots[i].frame);
    }
    applyPreferencesToFrames();
}

TopRibbonComponent::~TopRibbonComponent() = default;

void TopRibbonComponent::configureSection(RibbonSectionId id, const SectionMetrics& metrics, LayoutCallback layout)
{
    auto& slot = slots[indexOf(id)];
    slot.metrics = metrics;
    slot.layout = std::move(layout);
    slot.frame->setLayoutCallback(slot.layout);
    updateLayout();
}

juce::Component& TopRibbonComponent::sectionBody(RibbonSectionId id)
{
    return slots[indexOf(id)].frame->getBody();
}

const juce::Component& TopRibbonComponent::sectionBody(RibbonSectionId id) const
{
    return slots[indexOf(id)].frame->getBody();
}

void TopRibbonComponent::setPreferences(const RibbonPreferences& newPreferences)
{
    prefs = newPreferences;
    prefs.sanitise();
    if (prefs.displayMode != RibbonDisplayMode::AutoHide)
        autoHideExpanded = false;
    applyPreferencesToFrames();
    updateLayout();
    repaint();
}

void TopRibbonComponent::setAutoHideExpanded(bool expanded)
{
    if (autoHideExpanded == expanded)
        return;
    autoHideExpanded = expanded;
    applyPreferencesToFrames();
    updateLayout();
    repaint();
}

int TopRibbonComponent::preferredHeight() const
{
    if (prefs.displayMode == RibbonDisplayMode::Hidden)
        return 0;
    if (isCollapsedAutoHide())
        return autoHideStripHeight;

    const bool hasRow0 = !prefs.orderedSectionsForRow(0).empty();
    const bool hasRow1 = !prefs.orderedSectionsForRow(1).empty();

    int height = outerPadY * 2;
    if (hasRow0)
        height += effectiveRowHeight(0);
    if (hasRow1)
        height += effectiveRowHeight(1);
    if (hasRow0 && hasRow1)
        height += rowGap;

    return juce::jmax(outerPadY * 2 + 24, height);
}

juce::Rectangle<int> TopRibbonComponent::rowBounds(int row) const
{
    if (row == 0 || row == 1)
        return cachedRowBounds[static_cast<std::size_t>(row)];
    return {};
}

juce::Rectangle<int> TopRibbonComponent::sectionBounds(RibbonSectionId id) const
{
    const auto& frame = *slots[indexOf(id)].frame;
    return frame.isVisible() ? frame.getBounds() : juce::Rectangle<int>();
}

void TopRibbonComponent::resized()
{
    updateLayout();
}

void TopRibbonComponent::paint(juce::Graphics& g)
{
    const auto& pal = workspace::colours(*this);
    if (isCollapsedAutoHide())
    {
        g.fillAll(pal.background);
        const auto pill = juce::Rectangle<float>(44.0f, 4.0f)
            .withCentre(getLocalBounds().toFloat().getCentre());
        g.setColour(pal.line.brighter(0.25f));
        g.fillRoundedRectangle(pill, 2.0f);
        return;
    }

    if (isFloatingStyle())
    {
        const auto area = getLocalBounds().toFloat().reduced(0.5f);
        const float r = workspace::cornerRadius(*this) + 2.0f;
        g.setColour(juce::Colours::black.withAlpha(0.32f));
        g.fillRoundedRectangle(area.translated(0.0f, 2.0f), r);
        g.setColour(pal.panel.withAlpha(0.97f));
        g.fillRoundedRectangle(area, r);
        g.setColour(pal.accent.withAlpha(0.45f));
        g.drawRoundedRectangle(area, r, 1.0f);
        return;
    }

    g.fillAll(pal.panel);
    g.setColour(pal.line);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void TopRibbonComponent::paintOverChildren(juce::Graphics& g)
{
    if (!activeDropTarget.has_value())
        return;

    const auto& pal = workspace::colours(*this);
    g.setColour(pal.accent);
    g.fillRoundedRectangle(activeDropTarget->indicatorBounds.toFloat(), 1.5f);
}

bool TopRibbonComponent::isInterestedInDragSource(const SourceDetails& details)
{
    return details.description.toString().startsWith(dragSourcePrefix);
}

void TopRibbonComponent::itemDragEnter(const SourceDetails& details)
{
    activeDropTarget = dropTargetAt(details.localPosition);
    repaint();
}

void TopRibbonComponent::itemDragMove(const SourceDetails& details)
{
    activeDropTarget = dropTargetAt(details.localPosition);
    repaint();
}

void TopRibbonComponent::itemDragExit(const SourceDetails&)
{
    activeDropTarget.reset();
    repaint();
}

void TopRibbonComponent::itemDropped(const SourceDetails& details)
{
    const auto key = details.description.toString().fromFirstOccurrenceOf(dragSourcePrefix, false, false);
    const auto idOpt = sectionFromXmlKey(key);
    const auto target = dropTargetAt(details.localPosition);

    activeDropTarget.reset();

    if (idOpt.has_value() && target.has_value())
    {
        const int visibleIndex = target->order;
        int mappedOrder = visibleIndex;
        const auto visibleIds = prefs.orderedSectionsForRow(target->row, false);
        const auto allIds = prefs.orderedSectionsForRow(target->row, true);
        if (visibleIndex < static_cast<int>(visibleIds.size()))
        {
            const auto targetId = visibleIds[static_cast<std::size_t>(visibleIndex)];
            const auto it = std::find(allIds.begin(), allIds.end(), targetId);
            if (it != allIds.end())
                mappedOrder = static_cast<int>(std::distance(allIds.begin(), it));
        }
        else
        {
            mappedOrder = static_cast<int>(allIds.size());
        }
        const auto draggedIt = std::find(allIds.begin(), allIds.end(), *idOpt);
        if (draggedIt != allIds.end())
        {
            const int draggedOrder = static_cast<int>(std::distance(allIds.begin(), draggedIt));
            if (draggedOrder < mappedOrder)
                --mappedOrder;
        }
        prefs.moveSection(*idOpt, target->row, mappedOrder);
        applyPreferencesToFrames();
        updateLayout();
        if (onLayoutHeightChanged)
            onLayoutHeightChanged();
        notifyPreferencesChanged();
    }
    repaint();
}

int TopRibbonComponent::effectiveRowHeight(int row) const noexcept
{
    const float scale = densityScale();
    const int base = static_cast<int>(std::round(((row == 0) ? row0Height : row1Height) * scale));
    const int headerH = prefs.showSectionHeaders
        ? static_cast<int>(std::round(static_cast<float>(sectionHeaderHeight) * juce::jlimit(0.85f, 1.15f, scale)))
        : 0;
    return base + headerH;
}

void TopRibbonComponent::applyPreferencesToFrames()
{
    const bool hideAll = (prefs.displayMode == RibbonDisplayMode::Hidden) || isCollapsedAutoHide();
    for (std::size_t i = 0; i < ribbonSectionCount; ++i)
    {
        const auto& cfg = prefs.sections[i];
        auto& frame = *slots[i].frame;
        frame.setVisible(cfg.visible && !hideAll);
        frame.setShowHeader(prefs.showSectionHeaders);
        frame.setDisplayTitle(cfg.displayName());
    }
}

void TopRibbonComponent::updateLayout()
{
    if (prefs.displayMode == RibbonDisplayMode::Hidden || isCollapsedAutoHide())
    {
        cachedRowBounds = {};
        return;
    }

    const float scale = densityScale();
    auto area = getLocalBounds().reduced(outerPadX, outerPadY);
    cachedRowBounds = {};

    const auto layoutRow = [&](int row)
    {
        const auto ids = prefs.orderedSectionsForRow(row);
        if (ids.empty())
            return;

        const int h = juce::jmin(effectiveRowHeight(row), area.getHeight());
        auto rowArea = area.removeFromTop(h);
        cachedRowBounds[static_cast<std::size_t>(row)] = rowArea;
        if (row == 0 && !prefs.orderedSectionsForRow(1).empty())
            area.removeFromTop(rowGap);

        const int count = static_cast<int>(ids.size());
        const int totalGaps = juce::jmax(0, count - 1) * sectionGap;
        const int available = juce::jmax(0, rowArea.getWidth() - totalGaps);

        int sumPref = 0;
        int sumMin = 0;
        int flexCount = 0;
        for (const auto id : ids)
        {
            const auto& m = slots[indexOf(id)].metrics;
            sumPref += static_cast<int>(std::round(static_cast<float>(m.preferredWidth) * scale));
            sumMin += static_cast<int>(std::round(static_cast<float>(m.minWidth) * scale));
            if (m.flexible)
                ++flexCount;
        }

        std::vector<int> widths(ids.size(), 0);
        if (available >= sumPref)
        {
            const int extra = available - sumPref;
            const int flexDiv = flexCount > 0 ? flexCount : count;
            int remainingExtra = extra;
            int remainingFlex = flexDiv;

            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                const auto& m = slots[indexOf(ids[i])].metrics;
                int w = static_cast<int>(std::round(static_cast<float>(m.preferredWidth) * scale));
                if (flexCount == 0 || m.flexible)
                {
                    const int share = remainingFlex > 0 ? remainingExtra / remainingFlex : 0;
                    w += share;
                    remainingExtra -= share;
                    --remainingFlex;
                }
                widths[i] = w;
            }
        }
        else if (available >= sumMin && sumPref > sumMin)
        {
            const float ratio = static_cast<float>(available - sumMin) / static_cast<float>(sumPref - sumMin);
            int used = 0;
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                const auto& m = slots[indexOf(ids[i])].metrics;
                const int minW = static_cast<int>(std::round(static_cast<float>(m.minWidth) * scale));
                const int prefW = static_cast<int>(std::round(static_cast<float>(m.preferredWidth) * scale));
                const int w = minW + static_cast<int>(std::round(static_cast<float>(prefW - minW) * ratio));
                widths[i] = w;
                used += w;
            }
            if (!widths.empty())
                widths.back() = juce::jmax(1, widths.back() + (available - used));
        }
        else
        {
            const float minScale = sumMin > 0 ? static_cast<float>(available) / static_cast<float>(sumMin) : 1.0f;
            int used = 0;
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                const auto& m = slots[indexOf(ids[i])].metrics;
                const int minW = static_cast<int>(std::round(static_cast<float>(m.minWidth) * scale));
                const int w = juce::jmax(24, static_cast<int>(std::floor(static_cast<float>(minW) * minScale)));
                widths[i] = w;
                used += w;
            }
            if (!widths.empty())
                widths.back() = juce::jmax(24, widths.back() + (available - used));
        }

        int x = rowArea.getX();
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            auto& frame = *slots[indexOf(ids[i])].frame;
            frame.setBounds(x, rowArea.getY(), widths[i], rowArea.getHeight());
            x += widths[i] + sectionGap;
        }
    };

    layoutRow(0);
    layoutRow(1);
}

std::optional<TopRibbonComponent::DropTarget> TopRibbonComponent::dropTargetAt(juce::Point<int> pos) const
{
    int targetRow = 0;
    const auto r0 = cachedRowBounds[0];
    const auto r1 = cachedRowBounds[1];

    if (!r0.isEmpty() && !r1.isEmpty())
    {
        const int splitY = (r0.getBottom() + r1.getY()) / 2;
        targetRow = (pos.y >= splitY) ? 1 : 0;
    }
    else if (r0.isEmpty() && !r1.isEmpty())
    {
        targetRow = (pos.y < r1.getY() - 6) ? 0 : 1;
    }
    else if (!r0.isEmpty() && r1.isEmpty())
    {
        targetRow = (pos.y > r0.getBottom() + 6) ? 1 : 0;
    }

    const auto rowRect = cachedRowBounds[static_cast<std::size_t>(targetRow)];
    const auto ids = prefs.orderedSectionsForRow(targetRow);

    if (ids.empty() || rowRect.isEmpty())
    {
        const int y = (targetRow == 0) ? outerPadY : (r0.isEmpty() ? outerPadY : r0.getBottom() + rowGap);
        const int h = effectiveRowHeight(targetRow);
        return DropTarget { targetRow, 0, juce::Rectangle<int>(outerPadX, y, 3, h) };
    }

    int insertOrder = static_cast<int>(ids.size());
    int indicatorX = sectionBounds(ids.back()).getRight() + sectionGap / 2 - 1;

    for (int i = 0; i < static_cast<int>(ids.size()); ++i)
    {
        const auto bounds = sectionBounds(ids[static_cast<std::size_t>(i)]);
        if (pos.x < bounds.getCentreX())
        {
            insertOrder = i;
            indicatorX = (i == 0) ? (bounds.getX() - 2) : (bounds.getX() - sectionGap / 2 - 1);
            break;
        }
    }

    return DropTarget {
        targetRow,
        insertOrder,
        juce::Rectangle<int>(indicatorX, rowRect.getY() + 2, 3, rowRect.getHeight() - 4)
    };
}

void TopRibbonComponent::showSectionContextMenu(RibbonSectionId id, juce::Component& anchor)
{
    const auto& cfg = prefs.sections[indexOf(id)];
    const int otherRow = (cfg.row == 0) ? 1 : 0;

    juce::PopupMenu menu;
    menu.addItem(1, "Rename section...");
    menu.addItem(2, "Hide section");
    menu.addItem(3, otherRow == 0 ? "Move to Top Row" : "Move to Bottom Row");
    menu.addSeparator();
    menu.addItem(4, "Show Section Headers", true, prefs.showSectionHeaders);
    menu.addItem(5, "Reset Ribbon Layout");

    juce::Component::SafePointer<TopRibbonComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), [safeThis, id, otherRow](int choice)
    {
        if (safeThis == nullptr || choice == 0)
            return;

        switch (choice)
        {
            case 1:
                safeThis->promptRenameSection(id);
                break;
            case 2:
                safeThis->prefs.setSectionVisible(id, false);
                safeThis->applyPreferencesToFrames();
                safeThis->updateLayout();
                if (safeThis->onLayoutHeightChanged)
                    safeThis->onLayoutHeightChanged();
                safeThis->notifyPreferencesChanged();
                break;
            case 3:
                safeThis->prefs.moveSection(id, otherRow,
                                            static_cast<int>(safeThis->prefs.orderedSectionsForRow(otherRow, true).size()));
                safeThis->applyPreferencesToFrames();
                safeThis->updateLayout();
                if (safeThis->onLayoutHeightChanged)
                    safeThis->onLayoutHeightChanged();
                safeThis->notifyPreferencesChanged();
                break;
            case 4:
                safeThis->prefs.showSectionHeaders = !safeThis->prefs.showSectionHeaders;
                safeThis->applyPreferencesToFrames();
                safeThis->updateLayout();
                if (safeThis->onLayoutHeightChanged)
                    safeThis->onLayoutHeightChanged();
                safeThis->notifyPreferencesChanged();
                break;
            case 5:
                safeThis->prefs.resetAll();
                safeThis->applyPreferencesToFrames();
                safeThis->updateLayout();
                if (safeThis->onLayoutHeightChanged)
                    safeThis->onLayoutHeightChanged();
                safeThis->notifyPreferencesChanged();
                break;
            default:
                break;
        }
    });
}

void TopRibbonComponent::promptRenameSection(RibbonSectionId id)
{
    const auto& cfg = prefs.sections[indexOf(id)];
    auto* dialog = new juce::AlertWindow("Rename Section",
                                         "Enter a custom name for \"" + defaultSectionName(id) + "\" (leave blank to reset):",
                                         juce::MessageBoxIconType::NoIcon,
                                         this);
    dialog->addTextEditor("name", cfg.customName, "Section Name:");
    dialog->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<TopRibbonComponent> safeThis(this);
    juce::Component::SafePointer<juce::AlertWindow> safeDialog(dialog);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, safeDialog, id](int result)
    {
        if (safeThis != nullptr && safeDialog != nullptr && result == 1)
        {
            safeThis->prefs.setSectionName(id, safeDialog->getTextEditorContents("name"));
            safeThis->applyPreferencesToFrames();
            safeThis->notifyPreferencesChanged();
        }
    }), true);
}

void TopRibbonComponent::notifyPreferencesChanged()
{
    if (onPreferencesChanged)
        onPreferencesChanged(prefs);
}
}
