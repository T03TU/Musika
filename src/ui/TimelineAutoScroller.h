// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace musika::ui
{
enum class AutoScrollMode : std::uint8_t
{
    off = 0,
    page = 1,
    continuous = 2
};

struct AutoScrollMetrics
{
    int viewX {};
    int viewWidth {};
    int contentWidth {};
    int fixedHeaderWidth {};
    int playheadX {};
    int leadInPx { 16 };
    int rightMarginPx { 24 };
    float continuousAnchor { 0.35f };
};

inline std::optional<int> computeAutoScrollX(AutoScrollMode mode, const AutoScrollMetrics& m) noexcept
{
    if (mode == AutoScrollMode::off)
        return std::nullopt;
    if (m.viewWidth <= m.fixedHeaderWidth + 8)
        return std::nullopt;

    const int maxViewX = std::max(0, m.contentWidth - m.viewWidth);
    if (maxViewX <= 0)
        return std::nullopt;

    const int laneWidth = m.viewWidth - m.fixedHeaderWidth;
    const int playheadInLane = m.playheadX - m.fixedHeaderWidth;

    if (mode == AutoScrollMode::continuous)
    {
        const int anchor = static_cast<int>(static_cast<float>(laneWidth)
                                            * std::clamp(m.continuousAnchor, 0.1f, 0.8f));
        const int desired = std::clamp(playheadInLane - anchor, 0, maxViewX);
        return desired != m.viewX ? std::optional<int> { desired } : std::nullopt;
    }

    const int visibleLeft = m.viewX;
    const int visibleRight = m.viewX + laneWidth - std::min(std::max(0, m.rightMarginPx), laneWidth / 4);
    if (playheadInLane < visibleLeft || playheadInLane >= visibleRight)
    {
        const int leadIn = std::min(std::max(0, m.leadInPx), laneWidth / 6);
        const int desired = std::clamp(playheadInLane - leadIn, 0, maxViewX);
        return desired != m.viewX ? std::optional<int> { desired } : std::nullopt;
    }

    return std::nullopt;
}
}
