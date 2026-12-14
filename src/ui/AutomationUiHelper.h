// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/AutomationClip.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace musika::ui
{
struct AutomationCallbacks
{
    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<std::optional<double>(const engine::AutomationTarget&)> queryAutomatedValue;
};

struct AutomationFlashState
{
    std::optional<engine::AutomationTarget> target;
    double untilMs { 0.0 };

    void trigger(const engine::AutomationTarget& t)
    {
        target = t;
        untilMs = juce::Time::getMillisecondCounterHiRes() + 750.0;
    }

    bool isActiveFor(const engine::AutomationTarget& t, double nowMs) const noexcept
    {
        return target.has_value() && nowMs < untilMs && target->matchesTarget(t);
    }
};

inline void addAutomationMenuItems(juce::PopupMenu& menu,
                                   const std::vector<std::pair<int, juce::String>>& clips,
                                   int createItemId = 9001,
                                   int linkItemBaseId = 9100)
{
    menu.addItem(createItemId, "Create automation clip");
    juce::PopupMenu linkSub;
    if (clips.empty())
    {
        linkSub.addItem(-1, "(No automation clips)", false);
    }
    else
    {
        for (std::size_t i = 0; i < clips.size(); ++i)
            linkSub.addItem(linkItemBaseId + static_cast<int>(i), clips[i].second);
    }
    menu.addSubMenu("Link to existing automation clip", linkSub);
}

inline bool handleAutomationMenuChoice(int choice,
                                         const engine::AutomationTarget& target,
                                         const std::vector<std::pair<int, juce::String>>& clips,
                                         const std::function<void(const engine::AutomationTarget&)>& onCreate,
                                         const std::function<void(int, const engine::AutomationTarget&)>& onLink,
                                         int createItemId = 9001,
                                         int linkItemBaseId = 9100)
{
    if (choice == createItemId)
    {
        if (onCreate)
            onCreate(target);
        return true;
    }
    if (choice >= linkItemBaseId && choice < linkItemBaseId + static_cast<int>(clips.size()))
    {
        const int clipChannelId = clips[static_cast<std::size_t>(choice - linkItemBaseId)].first;
        if (onLink)
            onLink(clipChannelId, target);
        return true;
    }
    return false;
}

inline void showTargetAutomationMenu(juce::Component& ownerGuard,
                                     juce::Component& anchor,
                                     const engine::AutomationTarget& target,
                                     const std::function<void(const engine::AutomationTarget&)>& onCreate,
                                     const std::function<void(int, const engine::AutomationTarget&)>& onLink,
                                     const std::function<std::vector<std::pair<int, juce::String>>()>& listClips)
{
    if (!onCreate && !onLink)
        return;

    const auto clips = listClips ? listClips() : std::vector<std::pair<int, juce::String>> {};
    juce::PopupMenu menu;
    addAutomationMenuItems(menu, clips);

    juce::Component::SafePointer<juce::Component> safeOwner(&ownerGuard);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safeOwner, target, clips, onCreate, onLink](int choice)
        {
            if (!safeOwner || choice == 0)
                return;
            handleAutomationMenuChoice(choice, target, clips, onCreate, onLink);
        });
}

inline void paintKnobAutomationIndicator(juce::Graphics& g,
                                         juce::Rectangle<float> bounds,
                                         std::optional<double> normValue,
                                         bool flashing,
                                         float startAngle = 1.25f * std::numbers::pi_v<float>,
                                         float endAngle = 2.75f * std::numbers::pi_v<float>)
{
    if (!normValue.has_value() && !flashing)
        return;

    const auto area = bounds.reduced(2.5f);
    const float radius = std::min(area.getWidth(), area.getHeight()) * 0.5f;
    if (radius <= 2.0f)
        return;

    const auto centre = area.getCentre();
    const juce::Colour amber(0xffff9c2a);

    if (flashing)
    {
        g.setColour(amber.withAlpha(0.75f));
        g.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre), 2.0f);
    }

    if (normValue.has_value())
    {
        const float n = static_cast<float>(std::clamp(*normValue, 0.0, 1.0));
        const float angle = startAngle + n * (endAngle - startAngle);
        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);
        g.setColour(amber.withAlpha(0.92f));
        g.strokePath(arc, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto pt = centre.getPointOnCircumference(radius, angle);
        g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(pt));
    }
}

inline void paintLinearAutomationIndicator(juce::Graphics& g,
                                           juce::Rectangle<float> bounds,
                                           bool vertical,
                                           std::optional<double> normValue,
                                           bool flashing)
{
    if (!normValue.has_value() && !flashing)
        return;

    const juce::Colour amber(0xffff9c2a);
    if (flashing)
    {
        g.setColour(amber.withAlpha(0.75f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.8f);
    }
    if (normValue.has_value())
    {
        const float n = static_cast<float>(std::clamp(*normValue, 0.0, 1.0));
        if (vertical)
        {
            const float y = bounds.getBottom() - n * bounds.getHeight();
            g.setColour(amber.withAlpha(0.9f));
            g.fillRoundedRectangle(bounds.getX() + 2.0f, y - 1.5f, std::max(4.0f, bounds.getWidth() - 4.0f), 3.0f, 1.5f);
        }
        else
        {
            const float x = bounds.getX() + n * bounds.getWidth();
            g.setColour(amber.withAlpha(0.9f));
            g.fillRoundedRectangle(x - 1.5f, bounds.getY() + 2.0f, 3.0f, std::max(4.0f, bounds.getHeight() - 4.0f), 1.5f);
        }
    }
}

inline void paintToggleAutomationIndicator(juce::Graphics& g,
                                           juce::Rectangle<float> bounds,
                                           std::optional<double> normValue,
                                           bool flashing)
{
    if (!normValue.has_value() && !flashing)
        return;

    const juce::Colour amber(0xffff9c2a);
    if (flashing)
    {
        g.setColour(amber.withAlpha(0.8f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.8f);
    }
    if (normValue.has_value())
    {
        const bool active = *normValue >= 0.5;
        const juce::Rectangle<float> dot(bounds.getRight() - 7.0f, bounds.getY() + 2.0f, 5.0f, 5.0f);
        g.setColour(active ? amber : amber.withAlpha(0.4f));
        g.fillEllipse(dot);
    }
}
} // namespace musika::ui
