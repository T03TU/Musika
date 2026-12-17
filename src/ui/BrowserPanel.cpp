// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "BrowserPanel.h"
#include "AutomationUiHelper.h"
#include "WorkspaceTheme.h"
#include "../storage/ExternalTools.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
namespace
{
constexpr int tabBarHeight = 28;
constexpr int scrollRailWidth = 15;
constexpr int inspectorHeight = 136;
constexpr int footerHeight = 32;
constexpr int indentPerLevel = 14;

juce::Colour roleColour(AccentRole role, const workspace::Palette& palette)
{
    switch (role)
    {
        case AccentRole::coral:  return juce::Colour(0xffe59a7a);
        case AccentRole::mint:   return juce::Colour(0xffb8e0b8);
        case AccentRole::amber:  return palette.accent;
        case AccentRole::muted:  return palette.muted;
        case AccentRole::normal: break;
    }
    return palette.text;
}

juce::String formatDuration(double seconds)
{
    if (seconds <= 0.0)
        return {};
    if (seconds < 60.0)
        return juce::String(seconds, 2) + " s";
    const int mins = static_cast<int>(seconds / 60.0);
    const double rem = seconds - static_cast<double>(mins * 60);
    return juce::String(mins) + ":" + juce::String(rem, 1).paddedLeft('0', 4);
}
} // namespace

// =============================================================================
// Zone 2: Left-Edge Micro-Scrollbar Rail (15px wide)
// =============================================================================
class BrowserPanel::MicroScrollRail final : public juce::Component
{
public:
    std::function<void(int)> onScrollTo;
    std::function<void(int)> onStepScroll;

    void sync(int newScrollY, int newContentHeight, int newViewportHeight)
    {
        scrollY = newScrollY;
        contentHeight = std::max(0, newContentHeight);
        viewportHeight = std::max(1, newViewportHeight);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.canvas.darker(0.08f));
        g.setColour(palette.line.withAlpha(0.65f));
        g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));

        // Up & down chevrons
        const auto drawChevron = [&](juce::Rectangle<float> box, bool up)
        {
            juce::Path p;
            const float cx = box.getCentreX(), cy = box.getCentreY();
            if (up)
            {
                p.startNewSubPath(cx - 3.0f, cy + 1.5f);
                p.lineTo(cx, cy - 2.0f);
                p.lineTo(cx + 3.0f, cy + 1.5f);
            }
            else
            {
                p.startNewSubPath(cx - 3.0f, cy - 1.5f);
                p.lineTo(cx, cy + 2.0f);
                p.lineTo(cx + 3.0f, cy - 1.5f);
            }
            g.setColour(palette.muted);
            g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        drawChevron(upBounds().toFloat(), true);
        drawChevron(downBounds().toFloat(), false);

        // Proportional thumb
        const auto thumb = thumbBounds();
        if (!thumb.isEmpty())
        {
            g.setColour(dragging ? palette.accent : (hovered ? palette.accent.withAlpha(0.8f) : palette.muted.withAlpha(0.55f)));
            g.fillRoundedRectangle(thumb, 2.0f);
        }
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (upBounds().contains(e.getPosition()))
        {
            if (onStepScroll) onStepScroll(-66);
            return;
        }
        if (downBounds().contains(e.getPosition()))
        {
            if (onStepScroll) onStepScroll(66);
            return;
        }

        const auto thumb = thumbBounds();
        if (thumb.isEmpty())
            return;

        dragging = true;
        if (thumb.contains(e.position))
            dragOffsetY = e.position.y - thumb.getY();
        else
        {
            dragOffsetY = thumb.getHeight() * 0.5f;
            scrollFromMouseY(e.position.y);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragging)
            scrollFromMouseY(e.position.y);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragging = false;
        repaint();
    }

private:
    juce::Rectangle<int> upBounds() const { return { 0, 0, getWidth(), 14 }; }
    juce::Rectangle<int> downBounds() const { return { 0, getHeight() - 14, getWidth(), 14 }; }
    juce::Rectangle<float> trackBounds() const
    {
        return juce::Rectangle<float>(0.0f, 15.0f, static_cast<float>(getWidth() - 1),
                                      static_cast<float>(std::max(0, getHeight() - 30)));
    }

    juce::Rectangle<float> thumbBounds() const
    {
        const auto track = trackBounds();
        if (track.getHeight() <= 8.0f || contentHeight <= viewportHeight)
            return {};

        const float ratio = static_cast<float>(viewportHeight) / static_cast<float>(contentHeight);
        const float thumbH = std::clamp(track.getHeight() * ratio, 24.0f, track.getHeight());
        const float maxScroll = static_cast<float>(std::max(1, contentHeight - viewportHeight));
        const float travel = std::max(0.0f, track.getHeight() - thumbH);
        const float y = track.getY() + std::clamp(static_cast<float>(scrollY) / maxScroll, 0.0f, 1.0f) * travel;
        return { track.getCentreX() - 2.0f, y, 4.0f, thumbH };
    }

    void scrollFromMouseY(float mouseY)
    {
        const auto track = trackBounds();
        const auto thumb = thumbBounds();
        const float travel = std::max(1.0f, track.getHeight() - thumb.getHeight());
        const float frac = std::clamp((mouseY - dragOffsetY - track.getY()) / travel, 0.0f, 1.0f);
        const int maxScroll = std::max(0, contentHeight - viewportHeight);
        if (onScrollTo)
            onScrollTo(static_cast<int>(std::round(frac * static_cast<float>(maxScroll))));
    }

    int scrollY { 0 }, contentHeight { 0 }, viewportHeight { 1 };
    float dragOffsetY { 0.0f };
    bool hovered { false }, dragging { false };
};

// =============================================================================
// Zone 3 & 4: Virtualized Owner-Drawn Tree Canvas
// =============================================================================
class BrowserPanel::TreeCanvas final : public juce::Component
{
public:
    explicit TreeCanvas(BrowserPanel& ownerPanel) : owner(ownerPanel) {}

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.panel);

        const auto clip = g.getClipBounds();
        const auto [firstIdx, endIdx] = owner.layoutSolver.visibleRange(clip.getY(), clip.getHeight());
        if (firstIdx >= endIdx)
            return;

        const auto recessedBg = palette.canvas.darker(0.18f);
        const auto guideColour = palette.line.withAlpha(0.85f);
        const auto width = getWidth();

        for (int i = firstIdx; i < endIdx; ++i)
        {
            const auto& row = owner.layoutSolver.rows[static_cast<std::size_t>(i)];
            const auto* node = row.node;
            if (node == nullptr)
                continue;

            const juce::Rectangle<int> rowRect(0, row.topY, width, row.height);
            const bool isSelected = (node->id == owner.selectedNodeId);
            const bool isHovered = (i == hoveredRow);

            // Recessed container background for "Current project" group
            if (row.inRecessedGroup)
            {
                g.setColour(recessedBg);
                g.fillRect(rowRect);
            }

            // Selection / hover highlight
            if (isSelected)
            {
                g.setColour(palette.raised.brighter(0.12f));
                g.fillRect(rowRect);
            }
            else if (isHovered)
            {
                g.setColour(palette.raised.withAlpha(0.55f));
                g.fillRect(rowRect);
            }

            // Bottom separator after recessed group ends
            if (row.inRecessedGroup)
            {
                const bool nextInGroup = (i + 1 < static_cast<int>(owner.layoutSolver.rows.size()))
                    && owner.layoutSolver.rows[static_cast<std::size_t>(i + 1)].inRecessedGroup;
                if (!nextInGroup)
                {
                    g.setColour(palette.line);
                    g.drawHorizontalLine(rowRect.getBottom() - 1, 0.0f, static_cast<float>(width));
                }
            }

            // 1px vertical trunk lines & horizontal L-shaped branch connectors
            if (row.depth > 0 && !row.showThumbnail)
            {
                g.setColour(guideColour);
                for (int d = 1; d < row.depth; ++d)
                {
                    if ((row.ancestorContinuationMask & (1u << static_cast<unsigned>(d))) != 0u)
                    {
                        const int gx = 10 + (d - 1) * indentPerLevel;
                        g.drawVerticalLine(gx, static_cast<float>(rowRect.getY()), static_cast<float>(rowRect.getBottom()));
                    }
                }
                const int lx = 10 + (row.depth - 1) * indentPerLevel;
                const int midY = rowRect.getY() + 11;
                const int vertEnd = (row.isLastChild && !row.isExpanded) ? midY : rowRect.getBottom();
                g.drawVerticalLine(lx, static_cast<float>(rowRect.getY()), static_cast<float>(vertEnd));
                g.drawHorizontalLine(midY, static_cast<float>(lx), static_cast<float>(lx + 8));
            }

            const int contentLeft = row.depth == 0
                ? 8
                : (row.showThumbnail ? 20 + (row.depth - 1) * indentPerLevel
                                     : 20 + (row.depth - 1) * indentPerLevel);

            // Header strip (standard 23px row or top 22px of an 88px thumbnail row)
            const int labelRowH = row.showThumbnail ? 22 : row.height;
            const auto iconBox = juce::Rectangle<float>(static_cast<float>(contentLeft),
                                                        static_cast<float>(rowRect.getY() + (labelRowH - 14) / 2),
                                                        14.0f, 14.0f);
            const auto textCol = roleColour(node->accent, palette);
            const auto iconCol = (node->accent == AccentRole::normal && node->icon == IconType::gear)
                ? palette.muted : textCol;
            BrowserThumbnails::paintNodeIcon(g, iconBox, node->icon, iconCol);

            // Right-side caret for branch nodes or star icon on hover/starred leaves
            int rightReserve = 8;
            if (row.hasChildren)
            {
                rightReserve = 20;
                const float cx = static_cast<float>(width - 11);
                const float cy = static_cast<float>(rowRect.getY() + labelRowH / 2);
                juce::Path caret;
                if (row.isExpanded)
                {
                    caret.addTriangle(cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 3.0f);
                }
                else
                {
                    caret.addTriangle(cx - 2.0f, cy - 3.5f, cx + 3.0f, cy, cx - 2.0f, cy + 3.5f);
                }
                g.setColour(palette.muted.withAlpha(0.85f));
                g.fillPath(caret);
            }
            else if (node->starred || isHovered || isSelected)
            {
                rightReserve = 22;
                const auto starArea = starHitbox(rowRect, labelRowH).toFloat();
                paintStar(g, starArea, node->starred, palette);
            }

            // Label
            g.setColour(textCol);
            g.setFont(workspace::font(row.depth == 0 ? 13.0f : 12.5f,
                                      row.depth == 0 ? juce::Font::bold : juce::Font::plain));
            const int textX = contentLeft + 18;
            g.drawText(node->label, textX, rowRect.getY(),
                       std::max(0, width - textX - rightReserve), labelRowH,
                       juce::Justification::centredLeft, true);

            // Variable-height 88px visual plugin GUI thumbnail
            if (row.showThumbnail)
            {
                const float thumbW = std::min(168.0f, static_cast<float>(std::max(60, width - (contentLeft + 16) - 10)));
                const juce::Rectangle<float> thumbRect(static_cast<float>(contentLeft + 14),
                                                       static_cast<float>(rowRect.getY() + 24),
                                                       thumbW, 58.0f);
                owner.thumbnails.paintThumbnail(g, thumbRect, node->thumbnailKey, node->thumbnailFile, palette);
            }
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int nextHover = owner.layoutSolver.rowIndexAtY(e.y);
        if (nextHover != hoveredRow)
        {
            hoveredRow = nextHover;
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoveredRow != -1)
        {
            hoveredRow = -1;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.grabKeyboardFocus();
        const int idx = owner.layoutSolver.rowIndexAtY(e.y);
        dragStarted = false;
        dragRowIndex = idx;
        dragStartPos = e.getPosition();

        if (!juce::isPositiveAndBelow(idx, static_cast<int>(owner.layoutSolver.rows.size())))
        {
            if (e.mods.isPopupMenu())
                owner.showNodeContextMenu(nullptr, e.getScreenPosition());
            return;
        }

        const auto row = owner.layoutSolver.rows[static_cast<std::size_t>(idx)];
        const auto* node = row.node;
        if (node == nullptr)
            return;

        if (e.mods.isPopupMenu())
        {
            owner.selectNode(node, false);
            owner.showNodeContextMenu(node, e.getScreenPosition());
            return;
        }

        const int labelRowH = row.showThumbnail ? 22 : row.height;
        const juce::Rectangle<int> rowRect(0, row.topY, getWidth(), row.height);

        // Star toggle hitbox on leaf nodes
        if (!row.hasChildren && starHitbox(rowRect, labelRowH).contains(e.getPosition()))
        {
            owner.toggleStarredNode(node->id);
            return;
        }

        owner.selectNode(node, node->kind == NodeKind::audioSample);

        if (row.hasChildren)
        {
            auto& expanded = owner.stateStore.tab(owner.activeTab).expandedNodeIds;
            if (expanded.count(node->id) > 0)
                expanded.erase(node->id);
            else
                expanded.insert(node->id);
            owner.rebuildLayoutOnly();
            owner.persistState();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragStarted || e.mods.isPopupMenu())
            return;
        if (e.getPosition().getDistanceFrom(dragStartPos) < 5)
            return;
        if (!juce::isPositiveAndBelow(dragRowIndex, static_cast<int>(owner.layoutSolver.rows.size())))
            return;

        const auto& row = owner.layoutSolver.rows[static_cast<std::size_t>(dragRowIndex)];
        const auto* node = row.node;
        if (node == nullptr || !node->payload.isDraggable())
            return;

        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        {
            dragStarted = true;
            const auto dragImage = renderDragImage(*node, row.showThumbnail || node->hasThumbnail);
            const juce::Point<int> offset(-18, -14);
            container->startDragging(node->payload.toDragDescription(), this, dragImage, false, &offset, &e.source);
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        const int idx = owner.layoutSolver.rowIndexAtY(e.y);
        if (!juce::isPositiveAndBelow(idx, static_cast<int>(owner.layoutSolver.rows.size())))
            return;

        const auto& row = owner.layoutSolver.rows[static_cast<std::size_t>(idx)];
        if (row.node != nullptr && !row.hasChildren)
            owner.activateNode(*row.node);
    }

private:
    juce::ScaledImage renderDragImage(const BrowserNode& node, bool includeThumbnail) const
    {
        const auto& palette = workspace::colours(*this);
        const int logicalW = includeThumbnail ? 176 : std::clamp(node.label.length() * 8 + 42, 110, 210);
        const int logicalH = includeThumbnail ? 86 : 26;
        constexpr double scale = 2.0;

        juce::Image img(juce::Image::ARGB,
                        static_cast<int>(logicalW * scale),
                        static_cast<int>(logicalH * scale),
                        true);
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(static_cast<float>(scale)));

        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f,
                                                   static_cast<float>(logicalW),
                                                   static_cast<float>(logicalH)).reduced(0.5f);
        g.setColour(palette.raised.withAlpha(0.94f));
        g.fillRoundedRectangle(bounds, 5.0f);
        g.setColour(palette.accent.withAlpha(0.85f));
        g.drawRoundedRectangle(bounds, 5.0f, 1.2f);

        const auto iconBox = juce::Rectangle<float>(8.0f, 5.0f, 14.0f, 14.0f);
        const auto textCol = roleColour(node.accent, palette);
        const auto iconCol = (node.accent == AccentRole::normal && node.icon == IconType::gear)
            ? palette.accent : textCol;
        BrowserThumbnails::paintNodeIcon(g, iconBox, node.icon, iconCol);

        g.setColour(textCol);
        g.setFont(workspace::font(12.0f, juce::Font::bold));
        g.drawText(node.label, 26, 2, logicalW - 34, 20, juce::Justification::centredLeft, true);

        if (includeThumbnail)
        {
            const juce::Rectangle<float> thumbRect(8.0f, 23.0f, static_cast<float>(logicalW - 16), 56.0f);
            owner.thumbnails.paintThumbnail(g, thumbRect, node.thumbnailKey, node.thumbnailFile, palette);
        }

        return juce::ScaledImage(img, scale);
    }

    juce::Rectangle<int> starHitbox(juce::Rectangle<int> rowRect, int labelRowH) const
    {
        return { rowRect.getRight() - 20, rowRect.getY() + (labelRowH - 14) / 2, 16, 14 };
    }

    static void paintStar(juce::Graphics& g, juce::Rectangle<float> area, bool filled, const workspace::Palette& palette)
    {
        const float cx = area.getCentreX(), cy = area.getCentreY();
        const float outerR = 5.2f, innerR = 2.4f;
        juce::Path star;
        for (int i = 0; i < 10; ++i)
        {
            const float angle = -juce::MathConstants<float>::halfPi + static_cast<float>(i) * juce::MathConstants<float>::pi / 5.0f;
            const float r = (i % 2 == 0) ? outerR : innerR;
            const float px = cx + std::cos(angle) * r;
            const float py = cy + std::sin(angle) * r;
            if (i == 0) star.startNewSubPath(px, py);
            else star.lineTo(px, py);
        }
        star.closeSubPath();
        if (filled)
        {
            g.setColour(juce::Colour(0xffe08a2e));
            g.fillPath(star);
        }
        else
        {
            g.setColour(palette.muted.withAlpha(0.65f));
            g.strokePath(star, juce::PathStrokeType(1.0f));
        }
    }

    BrowserPanel& owner;
    int hoveredRow { -1 };
    int dragRowIndex { -1 };
    juce::Point<int> dragStartPos;
    bool dragStarted { false };
};

// =============================================================================
// Tree Viewport (No Right Scrollbar — Synced to Left MicroScrollRail)
// =============================================================================
class BrowserPanel::TreeViewport final : public juce::Viewport
{
public:
    std::function<void(int)> onScrollChanged;

    TreeViewport()
    {
        setScrollBarsShown(false, false, true, false);
    }

    void visibleAreaChanged(const juce::Rectangle<int>& area) override
    {
        if (onScrollChanged)
            onScrollChanged(area.getY());
    }
};

// =============================================================================
// Zone 5: Reactive Metadata Inspector & Waveform Scrubber
// =============================================================================
class BrowserPanel::InspectorPane final : public juce::Component
{
public:
    std::function<void(double)> onScrubFraction;
    std::function<void()> onStopPreview;

    InspectorPane()
    {
        addChildComponent(stopButton);
        stopButton.setTooltip("Stop sample preview");
        stopButton.onClick = [this] { if (onStopPreview) onStopPreview(); };
    }

    void setData(const InspectorMetadata& meta,
                 std::shared_ptr<const WaveformPeakData> peaks,
                 bool audioMode,
                 bool playing,
                 double playheadFraction)
    {
        metadata = meta;
        peakData = std::move(peaks);
        isAudio = audioMode;
        isPlaying = playing;
        playhead = std::clamp(playheadFraction, 0.0, 1.0);
        stopButton.setVisible(isAudio && isPlaying);
        resized();
        repaint();
    }

    void updatePlayback(bool playing, double playheadFraction)
    {
        isPlaying = playing;
        playhead = std::clamp(playheadFraction, 0.0, 1.0);
        stopButton.setVisible(isAudio && isPlaying);
        resized();
        repaint();
    }

    void resized() override
    {
        if (stopButton.isVisible())
            stopButton.setBounds(getWidth() - 54, 6, 46, 20);
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.canvas);
        g.setColour(palette.line);
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));

        // Subtle bottom-right vector watermark
        const juce::Rectangle<float> wmRect(static_cast<float>(getWidth() - 86),
                                            static_cast<float>(getHeight() - 78),
                                            80.0f, 74.0f);
        BrowserThumbnails::paintInspectorWatermark(g, wmRect, metadata.watermark,
                                                   palette.text.withAlpha(0.055f));

        auto area = getLocalBounds().reduced(10, 7);

        if (isAudio)
        {
            auto topRow = area.removeFromTop(18);
            if (stopButton.isVisible())
                topRow.removeFromRight(52);
            g.setColour(palette.text);
            g.setFont(workspace::font(12.0f, juce::Font::bold));
            g.drawText(metadata.title, topRow, juce::Justification::centredLeft, true);

            // Audio stats line
            auto statsRow = area.removeFromTop(16);
            juce::String statsText = metadata.sizeFormatted;
            if (peakData && peakData->valid)
            {
                const auto& st = peakData->stats;
                statsText = juce::String(st.sampleRateHz / 1000.0, 1) + " kHz"
                    + (st.bitDepth > 0 ? (L" \u2022 " + juce::String(st.bitDepth) + "-bit") : "")
                    + L" \u2022 " + formatDuration(st.durationSeconds)
                    + L" \u2022 " + metadata.sizeFormatted;
            }
            g.setColour(palette.muted);
            g.setFont(workspace::font(10.5f));
            g.drawText(statsText, statsRow, juce::Justification::centredLeft, true);

            area.removeFromTop(4);
            waveformBounds = area.removeFromTop(44);
            paintWaveform(g, waveformBounds.toFloat(), palette);

            area.removeFromTop(4);
            g.setColour(palette.muted);
            g.setFont(workspace::font(10.5f));
            g.drawFittedText(metadata.fullPath, area, juce::Justification::topLeft, 2);
            return;
        }

        waveformBounds = {};
        const auto drawField = [&](const char* label, const juce::String& value, int maxLines)
        {
            auto row = area.removeFromTop(maxLines > 1 ? 34 : 18);
            auto lbl = row.removeFromLeft(40);
            g.setColour(palette.muted);
            g.setFont(workspace::font(11.0f));
            g.drawText(label, lbl, juce::Justification::topLeft);

            g.setColour(palette.text.withAlpha(0.92f));
            g.setFont(workspace::font(11.0f));
            g.drawFittedText(value, row, juce::Justification::topLeft, maxLines);
        };

        drawField("Title", metadata.title, 1);
        drawField("Date", metadata.dateModified, 1);
        drawField("Size", metadata.sizeFormatted, 1);
        drawField("Path", metadata.fullPath, 3);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (isAudio && waveformBounds.contains(e.getPosition()))
            scrubAt(e.x);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (isAudio && !waveformBounds.isEmpty())
            scrubAt(e.x);
    }

private:
    void scrubAt(int x)
    {
        if (waveformBounds.getWidth() <= 0 || !onScrubFraction)
            return;
        const double frac = std::clamp(static_cast<double>(x - waveformBounds.getX())
                                       / static_cast<double>(waveformBounds.getWidth()), 0.0, 0.99);
        onScrubFraction(frac);
    }

    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> r, const workspace::Palette& palette)
    {
        g.setColour(palette.background);
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);

        const float midY = r.getCentreY();
        g.setColour(palette.line.withAlpha(0.45f));
        g.drawHorizontalLine(static_cast<int>(midY), r.getX() + 2.0f, r.getRight() - 2.0f);

        if (peakData && peakData->valid && !peakData->maxPeaks.empty())
        {
            const auto bins = static_cast<int>(peakData->maxPeaks.size());
            const float innerW = r.getWidth() - 4.0f;
            const float halfH = (r.getHeight() - 6.0f) * 0.5f;
            const float barW = std::max(1.0f, innerW / static_cast<float>(bins));

            g.setColour(palette.audio.withAlpha(0.85f));
            for (int i = 0; i < bins; ++i)
            {
                const float x = r.getX() + 2.0f + (static_cast<float>(i) / static_cast<float>(bins)) * innerW;
                const float top = midY - std::clamp(peakData->maxPeaks[static_cast<std::size_t>(i)], 0.0f, 1.0f) * halfH;
                const float bot = midY - std::clamp(peakData->minPeaks[static_cast<std::size_t>(i)], -1.0f, 0.0f) * halfH;
                g.fillRect(x, top, barW, std::max(1.0f, bot - top));
            }
        }
        else
        {
            g.setColour(palette.muted);
            g.setFont(workspace::font(10.5f));
            g.drawText("Decoding waveform...", r, juce::Justification::centred);
        }

        if (isPlaying)
        {
            const float px = r.getX() + 2.0f + static_cast<float>(playhead) * (r.getWidth() - 4.0f);
            g.setColour(palette.accent);
            g.drawVerticalLine(static_cast<int>(px), r.getY() + 2.0f, r.getBottom() - 2.0f);
        }
    }

    InspectorMetadata metadata;
    std::shared_ptr<const WaveformPeakData> peakData;
    juce::Rectangle<int> waveformBounds;
    juce::TextButton stopButton { "Stop" };
    bool isAudio { false };
    bool isPlaying { false };
    double playhead { 0.0 };
};

// =============================================================================
// Zone 6: Collapsible Tag Filter Pill Drawer
// =============================================================================
class BrowserPanel::TagDrawer final : public juce::Component
{
public:
    std::function<void(const juce::String&)> onSelectTag;

    void setTags(const juce::StringArray& availableTags, const juce::String& currentTag)
    {
        activeTag = currentTag;
        buttons.clear();
        removeAllChildren();

        const int limit = std::min(10, availableTags.size());
        for (int i = 0; i < limit; ++i)
        {
            const auto tag = availableTags[i];
            auto btn = std::make_unique<juce::TextButton>(tag);
            btn->setToggleState(tag.equalsIgnoreCase(activeTag), juce::dontSendNotification);
            btn->onClick = [this, tag]
            {
                if (onSelectTag)
                    onSelectTag(tag.equalsIgnoreCase(activeTag) ? juce::String() : tag);
            };
            addAndMakeVisible(*btn);
            buttons.push_back(std::move(btn));
        }

        if (activeTag.isNotEmpty())
        {
            resetButton = std::make_unique<juce::TextButton>("Reset");
            resetButton->onClick = [this] { if (onSelectTag) onSelectTag({}); };
            addAndMakeVisible(*resetButton);
        }
        else
        {
            resetButton.reset();
        }
        resized();
    }

    int preferredHeight(int width) const
    {
        if (buttons.empty() || width <= 20)
            return 0;
        int x = 6, rows = 1;
        for (const auto& btn : buttons)
        {
            const int w = std::max(44, btn->getButtonText().length() * 7 + 16);
            if (x + w > width - 6 && x > 6)
            {
                x = 6;
                ++rows;
            }
            x += w + 4;
        }
        if (resetButton)
        {
            if (x + 48 > width - 6 && x > 6)
                ++rows;
        }
        return rows * 24 + 8;
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(palette.background);
        g.setColour(palette.line);
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    }

    void resized() override
    {
        int x = 6, y = 4;
        const int maxRight = getWidth() - 6;
        for (auto& btn : buttons)
        {
            const int w = std::max(44, btn->getButtonText().length() * 7 + 16);
            if (x + w > maxRight && x > 6)
            {
                x = 6;
                y += 24;
            }
            btn->setBounds(x, y, w, 20);
            x += w + 4;
        }
        if (resetButton)
        {
            if (x + 48 > maxRight && x > 6)
            {
                x = 6;
                y += 24;
            }
            resetButton->setBounds(x, y, 48, 20);
        }
    }

private:
    juce::String activeTag;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::unique_ptr<juce::TextButton> resetButton;
};

// =============================================================================
// BrowserPanel Implementation
// =============================================================================
BrowserPanel::BrowserPanel(musika::storage::DirectoryManager& dirManager,
                           juce::AudioDeviceManager& deviceManager)
    : directoryManager(dirManager),
      audioDeviceManager(deviceManager)
{
    formatManager.registerBasicFormats();
    previewReader.startThread();
    previewPlayer.setSource(&previewTransport);
    previewPlayer.setGain(0.5f);
    audioDeviceManager.addAudioCallback(&previewPlayer);
    previewTransport.addChangeListener(this);

    setWantsKeyboardFocus(true);

    // Zone 1: Top 6 filter tabs
    for (int i = 0; i < static_cast<int>(TabId::count); ++i)
    {
        const auto tabId = static_cast<TabId>(i);
        auto& btn = tabButtons[static_cast<std::size_t>(i)];
        btn.setButtonText(BrowserStateStore::tabName(tabId));
        btn.setTooltip("Switch browser view to " + BrowserStateStore::tabName(tabId) + " (right-click for tab options)");
        btn.onClick = [this, tabId] { setActiveTab(tabId); };
        btn.addMouseListener(this, false);
        addAndMakeVisible(btn);
    }

    // Zone 2, 3, 4: Left-edge micro-scrollbar + virtualized tree viewport
    scrollRail = std::make_unique<MicroScrollRail>();
    scrollRail->onScrollTo = [this](int y)
    {
        treeViewport->setViewPosition(0, y);
    };
    scrollRail->onStepScroll = [this](int delta)
    {
        treeViewport->setViewPosition(0, std::max(0, treeViewport->getViewPositionY() + delta));
    };
    addAndMakeVisible(*scrollRail);

    treeCanvas = std::make_unique<TreeCanvas>(*this);
    treeViewport = std::make_unique<TreeViewport>();
    treeViewport->setViewedComponent(treeCanvas.get(), false);
    treeViewport->onScrollChanged = [this](int newY)
    {
        stateStore.tab(activeTab).scrollOffsetY = newY;
        scrollRail->sync(newY, layoutSolver.totalHeight, treeViewport->getViewHeight());
        treeCanvas->repaint();
    };
    addAndMakeVisible(*treeViewport);

    addChildComponent(emptyLabel);
    emptyLabel.setFont(workspace::font(12.5f));
    emptyLabel.setJustificationType(juce::Justification::centred);
    emptyLabel.setInterceptsMouseClicks(false, false);

    // Zone 5: Reactive metadata inspector & waveform preview
    inspectorPane = std::make_unique<InspectorPane>();
    inspectorPane->onScrubFraction = [this](double frac) { seekPreview(frac); };
    inspectorPane->onStopPreview = [this] { stopPreview(); };
    addAndMakeVisible(*inspectorPane);

    // Zone 6: Tag drawer & search/action footer
    tagDrawer = std::make_unique<TagDrawer>();
    tagDrawer->onSelectTag = [this](const juce::String& tag) { setActiveTag(tag); };
    addChildComponent(*tagDrawer);

    addAndMakeVisible(tagsButton);
    tagsButton.setTooltip("Toggle tag filter pills");
    tagsButton.onClick = [this]
    {
        tagDrawerVisible = !tagDrawerVisible;
        tagsButton.setToggleState(tagDrawerVisible, juce::dontSendNotification);
        tagDrawer->setVisible(tagDrawerVisible);
        resized();
    };

    addAndMakeVisible(searchBox);
    searchBox.setTextToShowWhenEmpty("Search browser...", juce::Colours::grey);
    searchBox.onTextChange = [this]
    {
        clearSearchButton.setVisible(searchBox.getText().isNotEmpty());
        resized();
        rebuildLayoutOnly();
    };

    addChildComponent(clearSearchButton);
    clearSearchButton.setTooltip("Clear search");
    clearSearchButton.onClick = [this] { setSearchQuery({}); };

    addAndMakeVisible(folderMenuButton);
    folderMenuButton.setTooltip("Add folder or rescan library");
    folderMenuButton.onClick = [this] { showFolderMenu(folderMenuButton); };

    thumbnails.onAssetReady = [this]
    {
        treeCanvas->repaint();
        if (selectedAudioFile.existsAsFile())
        {
            const double len = previewTransport.getLengthInSeconds();
            const double frac = (len > 0.0 && previewingFile == selectedAudioFile)
                ? (previewTransport.getCurrentPosition() / len) : 0.0;
            inspectorPane->setData(selectedMetadata, thumbnails.getOrRequestPeaks(selectedAudioFile),
                                   true, previewTransport.isPlaying() && previewingFile == selectedAudioFile, frac);
        }
    };

    updateTabButtonStyles();
    refreshList();
}

BrowserPanel::~BrowserPanel()
{
    stopTimer();
    previewTransport.removeChangeListener(this);
    stopPreview();
    previewPlayer.setSource(nullptr);
    audioDeviceManager.removeAudioCallback(&previewPlayer);
    previewReader.stopThread(2000);
    if (treeViewport)
        treeViewport->setViewedComponent(nullptr, false);
}

bool BrowserPanel::hasRightScrollBar() const noexcept
{
    return treeViewport != nullptr && treeViewport->isVerticalScrollBarShown();
}

void BrowserPanel::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.panel);
    g.setColour(palette.line);
    g.drawHorizontalLine(tabBarHeight, 0.0f, static_cast<float>(getWidth()));
}

void BrowserPanel::resized()
{
    auto area = getLocalBounds();

    // Zone 1: Top tab bar
    auto tabRow = area.removeFromTop(tabBarHeight).reduced(2, 3);
    const int tabCount = static_cast<int>(TabId::count);
    const int tabW = std::max(28, tabRow.getWidth() / tabCount);
    for (int i = 0; i < tabCount; ++i)
    {
        auto slot = (i + 1 == tabCount) ? tabRow : tabRow.removeFromLeft(tabW);
        tabButtons[static_cast<std::size_t>(i)].setBounds(slot.reduced(1, 0));
    }

    // Zone 6: Bottom search & tag footer
    auto footer = area.removeFromBottom(footerHeight).reduced(4, 4);
    tagsButton.setBounds(footer.removeFromLeft(44));
    footer.removeFromLeft(4);
    folderMenuButton.setBounds(footer.removeFromRight(26));
    footer.removeFromRight(4);
    if (clearSearchButton.isVisible())
    {
        clearSearchButton.setBounds(footer.removeFromRight(22));
        footer.removeFromRight(2);
    }
    searchBox.setBounds(footer);

    // Collapsible tag drawer above footer
    if (tagDrawerVisible && tagDrawer)
    {
        const int drawerH = std::min(76, tagDrawer->preferredHeight(area.getWidth()));
        tagDrawer->setVisible(drawerH > 0);
        if (drawerH > 0)
            tagDrawer->setBounds(area.removeFromBottom(drawerH));
    }

    // Zone 5: Bottom reactive metadata inspector
    const int inspH = std::min(inspectorHeight, std::max(84, area.getHeight() / 3));
    inspectorPane->setBounds(area.removeFromBottom(inspH));

    // Zone 2 (left 15px micro-scrollbar) + Zones 3 & 4 (tree viewport)
    scrollRail->setBounds(area.removeFromLeft(scrollRailWidth));
    treeViewport->setBounds(area);
    emptyLabel.setBounds(area.reduced(12).withHeight(46));

    const int contentW = std::max(1, treeViewport->getWidth());
    const int contentH = std::max(treeViewport->getHeight(), layoutSolver.totalHeight);
    treeCanvas->setSize(contentW, contentH);
    scrollRail->sync(treeViewport->getViewPositionY(), layoutSolver.totalHeight, treeViewport->getViewHeight());
}

void BrowserPanel::mouseDown(const juce::MouseEvent& e)
{
    if (!e.mods.isPopupMenu())
        return;
    for (int i = 0; i < static_cast<int>(TabId::count); ++i)
    {
        if (e.eventComponent == &tabButtons[static_cast<std::size_t>(i)])
        {
            showTabContextMenu(static_cast<TabId>(i), tabButtons[static_cast<std::size_t>(i)]);
            return;
        }
    }
}

bool BrowserPanel::keyPressed(const juce::KeyPress& key)
{
    if (layoutSolver.rows.empty())
        return false;

    int currentIdx = -1;
    for (int i = 0; i < static_cast<int>(layoutSolver.rows.size()); ++i)
    {
        if (layoutSolver.rows[static_cast<std::size_t>(i)].node->id == selectedNodeId)
        {
            currentIdx = i;
            break;
        }
    }

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        const int step = (key == juce::KeyPress::downKey) ? 1 : -1;
        const int nextIdx = std::clamp(currentIdx < 0 ? 0 : currentIdx + step,
                                       0, static_cast<int>(layoutSolver.rows.size()) - 1);
        const auto& row = layoutSolver.rows[static_cast<std::size_t>(nextIdx)];
        selectNode(row.node, row.node->kind == NodeKind::audioSample);

        // Keep row visible
        const int viewY = treeViewport->getViewPositionY();
        const int viewH = treeViewport->getViewHeight();
        if (row.topY < viewY)
            treeViewport->setViewPosition(0, row.topY);
        else if (row.topY + row.height > viewY + viewH)
            treeViewport->setViewPosition(0, row.topY + row.height - viewH);
        return true;
    }

    if (currentIdx >= 0)
    {
        const auto& row = layoutSolver.rows[static_cast<std::size_t>(currentIdx)];
        if (key == juce::KeyPress::rightKey && row.hasChildren && !row.isExpanded)
        {
            stateStore.tab(activeTab).expandedNodeIds.insert(row.node->id);
            rebuildLayoutOnly();
            persistState();
            return true;
        }
        if (key == juce::KeyPress::leftKey && row.hasChildren && row.isExpanded)
        {
            stateStore.tab(activeTab).expandedNodeIds.erase(row.node->id);
            rebuildLayoutOnly();
            persistState();
            return true;
        }
        if (key == juce::KeyPress::returnKey && !row.hasChildren)
        {
            activateNode(*row.node);
            return true;
        }
    }

    return false;
}

void BrowserPanel::refreshList()
{
    rebuildTreeAndLayout();
}

void BrowserPanel::syncDawState(const BrowserTreeBuilder::DawSnapshot& snapshot)
{
    dawSnapshot = snapshot;
    rebuildTreeAndLayout();
}

void BrowserPanel::recordRecentItem(RecentEntry entry)
{
    stateStore.recordRecent(std::move(entry));
    persistState();
    rebuildTreeAndLayout();
}

void BrowserPanel::loadBrowserState(const juce::File& file)
{
    stateFile = file;
    stateStore.load(file);
    updateTabButtonStyles();
    rebuildTreeAndLayout();
}

void BrowserPanel::saveBrowserState(const juce::File& file) const
{
    stateStore.save(file);
}

void BrowserPanel::resetCaches(const juce::File& file)
{
    thumbnails.clearCache();
    stateStore.resetAll();
    if (file != juce::File())
        file.deleteFile();
    if (stateFile != juce::File() && stateFile != file)
        stateFile.deleteFile();
    activeTag = {};
    searchBox.setText({}, juce::dontSendNotification);
    clearSearchButton.setVisible(false);
    updateTabButtonStyles();
    directoryManager.rescanAll();
    rebuildTreeAndLayout();
}

void BrowserPanel::persistState()
{
    if (stateFile != juce::File())
        stateStore.save(stateFile);
}

void BrowserPanel::setActiveTab(TabId tab)
{
    if (activeTab == tab)
        return;

    if (treeViewport)
        stateStore.tab(activeTab).scrollOffsetY = treeViewport->getViewPositionY();

    activeTab = tab;
    updateTabButtonStyles();
    rebuildLayoutOnly();

    if (treeViewport)
        treeViewport->setViewPosition(0, stateStore.tab(activeTab).scrollOffsetY);
    persistState();
}

void BrowserPanel::setSearchQuery(const juce::String& query)
{
    searchBox.setText(query, juce::dontSendNotification);
    clearSearchButton.setVisible(query.isNotEmpty());
    resized();
    rebuildLayoutOnly();
}

void BrowserPanel::setActiveTag(const juce::String& tag)
{
    activeTag = tag;
    tagDrawer->setTags(BrowserFilterPipeline::collectAllTags(treeRoots), activeTag);
    resized();
    rebuildLayoutOnly();
}

bool BrowserPanel::toggleStarredNode(const juce::String& nodeId)
{
    const bool nowStarred = stateStore.toggleStarred(nodeId);
    persistState();
    rebuildTreeAndLayout();
    return nowStarred;
}

bool BrowserPanel::revealFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    const auto targetPath = file.getFullPathName();
    std::vector<juce::String> pathIds;
    std::function<const BrowserNode*(const BrowserNode&)> findNode = [&](const BrowserNode& node) -> const BrowserNode*
    {
        if (node.sourceFile.getFullPathName() == targetPath)
            return &node;
        for (const auto& child : node.children)
        {
            if (const auto* hit = findNode(child))
            {
                pathIds.push_back(node.id);
                return hit;
            }
        }
        return nullptr;
    };

    if (activeTab != TabId::all && activeTab != TabId::sounds)
        setActiveTab(TabId::all);
    if (searchBox.getText().isNotEmpty())
        setSearchQuery({});
    if (activeTag.isNotEmpty())
        setActiveTag({});

    const BrowserNode* found = nullptr;
    for (const auto& root : treeRoots)
    {
        found = findNode(root);
        if (found != nullptr)
            break;
    }
    if (found == nullptr)
        return false;

    auto& expanded = stateStore.tab(activeTab).expandedNodeIds;
    for (const auto& id : pathIds)
        expanded.insert(id);
    rebuildLayoutOnly();
    selectNode(found, false);

    for (const auto& row : layoutSolver.rows)
    {
        if (row.node != nullptr && row.node->id == found->id && treeViewport)
        {
            const int viewH = std::max(1, treeViewport->getViewHeight());
            treeViewport->setViewPosition(0, std::max(0, row.topY - viewH / 3));
            break;
        }
    }
    persistState();
    return true;
}

void BrowserPanel::updateTabButtonStyles()
{
    for (int i = 0; i < static_cast<int>(TabId::count); ++i)
    {
        auto& btn = tabButtons[static_cast<std::size_t>(i)];
        btn.setToggleState(static_cast<TabId>(i) == activeTab, juce::dontSendNotification);
    }
}

void BrowserPanel::rebuildTreeAndLayout()
{
    treeRoots = BrowserTreeBuilder::buildRoots(directoryManager, dawSnapshot, stateStore);
    tagDrawer->setTags(BrowserFilterPipeline::collectAllTags(treeRoots), activeTag);
    rebuildLayoutOnly();

    // Ensure valid selection for Zone 5 inspector
    const auto* selected = BrowserFilterPipeline::findNodeById(treeRoots, selectedNodeId);
    if (selected == nullptr && !layoutSolver.rows.empty())
        selected = layoutSolver.rows.front().node;
    if (selected != nullptr)
        selectNode(selected, false);
}

void BrowserPanel::rebuildLayoutOnly()
{
    layoutSolver = BrowserFilterPipeline::buildLayout(treeRoots,
                                                      stateStore.tab(activeTab),
                                                      searchBox.getText(),
                                                      activeTag);

    const int contentW = std::max(1, treeViewport->getWidth());
    const int contentH = std::max(treeViewport->getHeight(), layoutSolver.totalHeight);
    treeCanvas->setSize(contentW, contentH);
    scrollRail->sync(treeViewport->getViewPositionY(), layoutSolver.totalHeight, treeViewport->getViewHeight());
    treeCanvas->repaint();

    const bool isEmpty = layoutSolver.rows.empty();
    emptyLabel.setVisible(isEmpty);
    if (isEmpty)
    {
        if (activeTab == TabId::starred)
            emptyLabel.setText("Star items to pin them here", juce::dontSendNotification);
        else if (searchBox.getText().isNotEmpty() || activeTag.isNotEmpty())
            emptyLabel.setText("No matching browser items", juce::dontSendNotification);
        else
            emptyLabel.setText("Click + to add a sample or preset folder", juce::dontSendNotification);
    }
}

void BrowserPanel::selectNode(const BrowserNode* node, bool autoPreviewAudio)
{
    if (node == nullptr)
        return;

    selectedNodeId = node->id;
    selectedMetadata = node->metadata;
    const bool isAudio = (node->kind == NodeKind::audioSample && node->sourceFile.existsAsFile());
    selectedAudioFile = isAudio ? node->sourceFile : juce::File();

    if (isAudio)
    {
        if (autoPreviewAudio)
            previewSample(selectedAudioFile, 0.0);

        const auto peaks = thumbnails.getOrRequestPeaks(selectedAudioFile);
        const bool playing = previewTransport.isPlaying() && previewingFile == selectedAudioFile;
        const double len = previewTransport.getLengthInSeconds();
        const double frac = (playing && len > 0.0) ? (previewTransport.getCurrentPosition() / len) : 0.0;
        inspectorPane->setData(selectedMetadata, peaks, true, playing, frac);
    }
    else
    {
        inspectorPane->setData(selectedMetadata, nullptr, false, false, 0.0);
    }

    treeCanvas->repaint();
}

void BrowserPanel::activateNode(const BrowserNode& node)
{
    switch (node.payload.kind)
    {
        case PayloadKind::audioFile:
            if (onAddSample && node.sourceFile.existsAsFile())
                onAddSample(node.sourceFile);
            return;
        case PayloadKind::instrument:
            if (onAddInstrument)
                onAddInstrument(node.payload.value);
            return;
        case PayloadKind::effect:
            if (onAddEffect)
                onAddEffect(node.payload.value);
            return;
        case PayloadKind::pattern:
            if (onSelectPattern && node.patternId > 0)
                onSelectPattern(node.patternId);
            return;
        case PayloadKind::projectFile:
            if (onOpenProject && node.sourceFile.existsAsFile())
                onOpenProject(node.sourceFile);
            return;
        case PayloadKind::preset:
            if (onAddSample && node.sourceFile.existsAsFile())
                onAddSample(node.sourceFile);
            return;
        case PayloadKind::automationClip:
            if (onOpenAutomationEditor && node.automationChannelId > 0)
                onOpenAutomationEditor(node.automationChannelId);
            return;
        case PayloadKind::none:
            break;
    }

    if (node.kind == NodeKind::midiRouteItem && node.automationChannelId > 0 && onOpenAutomationEditor)
        onOpenAutomationEditor(node.automationChannelId);
    else if (node.channelId > 0 && onSelectChannel)
        onSelectChannel(node.channelId);
    else if (node.busIndex >= 0 && node.effectSlot >= 0 && onOpenEffect)
        onOpenEffect(node.busIndex, node.effectSlot);
    else if (node.historyRevision > 0 && onRestoreHistory)
        onRestoreHistory(node.historyRevision);
}

void BrowserPanel::showNodeContextMenu(const BrowserNode* node, juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    const auto safe = juce::Component::SafePointer<BrowserPanel>(this);

    if (node != nullptr)
    {
        const auto nodeCopy = *node;
        std::vector<std::pair<int, juce::String>> autoClips;
        if (nodeCopy.kind == NodeKind::automatableParam && nodeCopy.automationTarget.has_value())
        {
            autoClips = listAutomationClips ? listAutomationClips() : std::vector<std::pair<int, juce::String>> {};
            addAutomationMenuItems(menu, autoClips, 30, 1000);
        }
        else if (nodeCopy.kind == NodeKind::initializedControl && nodeCopy.automationTarget.has_value())
        {
            menu.addItem(31, "Delete initialized control");
            menu.addItem(32, "Clear all initialized controls");
        }
        else if (nodeCopy.automationChannelId > 0)
        {
            menu.addItem(33, "Open Automation Clip Editor...");
        }
        else if (nodeCopy.kind == NodeKind::audioSample && nodeCopy.sourceFile.existsAsFile())
        {
            menu.addItem(1, "Preview sample");
            if (previewTransport.isPlaying())
                menu.addItem(2, "Stop preview");
            menu.addSeparator();
            menu.addItem(3, "Add to Channel Rack");
            menu.addItem(4, "Add as streamed audio source");
            if (onOpenInExternalEditor && getFileSettings)
            {
                const auto settings = getFileSettings();
                const auto defEditor = storage::ExternalTools::defaultAudioEditor(settings);
                const auto fileTools = storage::ExternalTools::toolsForMode(settings, storage::ExternalLaunchMode::withFile);
                if (defEditor.has_value() || !fileTools.empty())
                    menu.addSeparator();
                if (defEditor.has_value())
                    menu.addItem(40, "Open in audio editor (" + defEditor->displayName() + ")");
                if (!fileTools.empty())
                {
                    juce::PopupMenu openWithMenu;
                    for (std::size_t ti = 0; ti < fileTools.size() && ti < 10; ++ti)
                        openWithMenu.addItem(2000 + static_cast<int>(ti), fileTools[ti].displayName());
                    menu.addSubMenu("Open with", openWithMenu);
                }
            }
        }
        else if (nodeCopy.payload.kind == PayloadKind::instrument)
        {
            menu.addItem(5, "Add instrument to Channel Rack");
        }
        else if (nodeCopy.payload.kind == PayloadKind::effect)
        {
            menu.addItem(6, "Add effect to selected Mixer track");
        }
        else if (nodeCopy.payload.kind == PayloadKind::projectFile)
        {
            menu.addItem(7, "Open project");
        }
        else if (nodeCopy.patternId > 0)
        {
            menu.addItem(8, "Select pattern");
            const bool canDelete = dawSnapshot.project != nullptr && dawSnapshot.project->patterns.size() > 1;
            menu.addItem(22, "Delete pattern", canDelete);
        }
        else if (nodeCopy.channelId > 0)
        {
            menu.addItem(9, "Select channel");
        }
        else if (nodeCopy.busIndex >= 0 && nodeCopy.effectSlot >= 0)
        {
            menu.addItem(10, "Open effect controls");
        }
        else if (nodeCopy.historyRevision > 0)
        {
            menu.addItem(11, "Restore this revision");
        }

        menu.addSeparator();
        menu.addItem(12, nodeCopy.starred ? "Remove from Starred" : "Add to Starred");

        if (nodeCopy.sourceFile != juce::File())
            menu.addItem(13, "Reveal in Explorer");

        if (nodeCopy.kind == NodeKind::directoryFolder && nodeCopy.parentId.isEmpty() && nodeCopy.sourceFile.isDirectory())
            menu.addItem(14, "Remove folder from Library");

        menu.addSeparator();
        menu.addItem(20, "Show visual thumbnails", true, stateStore.tab(activeTab).showThumbnails);
        menu.addItem(21, "Rescan library");

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
            [safe, nodeCopy, autoClips](int choice)
            {
                if (!safe || choice == 0)
                    return;
                if (nodeCopy.kind == NodeKind::automatableParam && nodeCopy.automationTarget.has_value()
                    && handleAutomationMenuChoice(choice, *nodeCopy.automationTarget, autoClips,
                                                  safe->onCreateAutomationClip, safe->onLinkToAutomationClip, 30, 1000))
                {
                    return;
                }
                switch (choice)
                {
                    case 1: safe->previewSample(nodeCopy.sourceFile, 0.0); break;
                    case 2: safe->stopPreview(); break;
                    case 3: if (safe->onAddSample) safe->onAddSample(nodeCopy.sourceFile); break;
                    case 4: if (safe->onAddAudioSource) safe->onAddAudioSource(nodeCopy.sourceFile); break;
                    case 5: if (safe->onAddInstrument) safe->onAddInstrument(nodeCopy.payload.value); break;
                    case 6: if (safe->onAddEffect) safe->onAddEffect(nodeCopy.payload.value); break;
                    case 7: if (safe->onOpenProject) safe->onOpenProject(nodeCopy.sourceFile); break;
                    case 8: if (safe->onSelectPattern) safe->onSelectPattern(nodeCopy.patternId); break;
                    case 22: if (safe->onDeletePattern) safe->onDeletePattern(nodeCopy.patternId); break;
                    case 9: if (safe->onSelectChannel) safe->onSelectChannel(nodeCopy.channelId); break;
                    case 10: if (safe->onOpenEffect) safe->onOpenEffect(nodeCopy.busIndex, nodeCopy.effectSlot); break;
                    case 11: if (safe->onRestoreHistory) safe->onRestoreHistory(nodeCopy.historyRevision); break;
                    case 12: safe->toggleStarredNode(nodeCopy.id); break;
                    case 13: nodeCopy.sourceFile.revealToUser(); break;
                    case 14:
                        safe->directoryManager.removeDirectory(nodeCopy.sourceFile);
                        safe->directoryManager.rescanAll();
                        safe->refreshList();
                        if (safe->onLibraryChanged) safe->onLibraryChanged();
                        break;
                    case 20:
                        safe->stateStore.tab(safe->activeTab).showThumbnails = !safe->stateStore.tab(safe->activeTab).showThumbnails;
                        safe->rebuildLayoutOnly();
                        safe->persistState();
                        break;
                    case 21:
                        safe->directoryManager.rescanAll();
                        safe->refreshList();
                        break;
                    case 31:
                        if (safe->onDeleteInitializedControl && nodeCopy.automationTarget.has_value())
                            safe->onDeleteInitializedControl(*nodeCopy.automationTarget);
                        break;
                    case 32:
                        if (safe->onClearInitializedControls)
                            safe->onClearInitializedControls();
                        break;
                    case 33:
                        if (safe->onOpenAutomationEditor && nodeCopy.automationChannelId > 0)
                            safe->onOpenAutomationEditor(nodeCopy.automationChannelId);
                        break;
                    case 40:
                        if (safe->onOpenInExternalEditor && nodeCopy.sourceFile.existsAsFile())
                            safe->onOpenInExternalEditor(nodeCopy.sourceFile, std::nullopt);
                        break;
                    default:
                        if (choice >= 2000 && choice < 2010 && safe->onOpenInExternalEditor && safe->getFileSettings
                            && nodeCopy.sourceFile.existsAsFile())
                        {
                            const auto fileTools = storage::ExternalTools::toolsForMode(
                                safe->getFileSettings(), storage::ExternalLaunchMode::withFile);
                            const auto idx = static_cast<std::size_t>(choice - 2000);
                            if (idx < fileTools.size())
                                safe->onOpenInExternalEditor(nodeCopy.sourceFile, fileTools[idx]);
                        }
                        break;
                }
            });
        return;
    }

    showFolderMenu(folderMenuButton);
}

void BrowserPanel::showTabContextMenu(TabId tabId, juce::Component& anchor)
{
    juce::PopupMenu menu;
    const bool thumbs = stateStore.tab(tabId).showThumbnails;
    menu.addItem(1, "Show visual thumbnails", true, thumbs);
    menu.addItem(2, "Reset tab view");

    const auto safe = juce::Component::SafePointer<BrowserPanel>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe, tabId](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice == 1)
                safe->stateStore.tab(tabId).showThumbnails = !safe->stateStore.tab(tabId).showThumbnails;
            else if (choice == 2)
                safe->stateStore.resetTab(tabId);
            safe->rebuildLayoutOnly();
            safe->persistState();
        });
}

void BrowserPanel::showFolderMenu(juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Add sample folder...");
    menu.addItem(2, "Add preset folder...");
    menu.addItem(3, "Add project folder...");
    menu.addSeparator();
    menu.addItem(4, "Show visual thumbnails", true, stateStore.tab(activeTab).showThumbnails);
    menu.addItem(5, "Rescan all folders");

    const auto safe = juce::Component::SafePointer<BrowserPanel>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe](int choice)
        {
            if (!safe || choice == 0)
                return;
            switch (choice)
            {
                case 1: safe->promptAddFolder(storage::DirectoryCategory::Samples); break;
                case 2: safe->promptAddFolder(storage::DirectoryCategory::Presets); break;
                case 3: safe->promptAddFolder(storage::DirectoryCategory::Projects); break;
                case 4:
                    safe->stateStore.tab(safe->activeTab).showThumbnails = !safe->stateStore.tab(safe->activeTab).showThumbnails;
                    safe->rebuildLayoutOnly();
                    safe->persistState();
                    break;
                case 5:
                    safe->directoryManager.rescanAll();
                    safe->refreshList();
                    break;
                default: break;
            }
        });
}

void BrowserPanel::promptAddFolder(storage::DirectoryCategory category)
{
    juce::String title = "Select Sample Directory";
    if (category == storage::DirectoryCategory::Presets)
        title = "Select Preset Directory";
    else if (category == storage::DirectoryCategory::Projects)
        title = "Select Project Directory";

    fileChooser = std::make_unique<juce::FileChooser>(title,
        juce::File::getSpecialLocation(juce::File::userHomeDirectory));
    const auto safe = juce::Component::SafePointer<BrowserPanel>(this);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe, category](const juce::FileChooser& chooser)
        {
            if (!safe)
                return;
            const auto folder = chooser.getResult();
            if (folder.isDirectory())
            {
                if (!safe->directoryManager.addDirectory(folder, category))
                {
                    safe->emptyLabel.setText("Maximum 30 search folders or folder already added.", juce::dontSendNotification);
                    return;
                }
                safe->directoryManager.rescanAll();
                safe->stateStore.tab(safe->activeTab).expandedNodeIds.insert("fs:" + folder.getFullPathName());
                safe->refreshList();
                safe->persistState();
                if (safe->onLibraryChanged)
                    safe->onLibraryChanged();
            }
        });
}

void BrowserPanel::stopPreview()
{
    stopTimer();
    previewTransport.setSource(nullptr);
    currentReaderSource.reset();
    previewingFile = {};
    if (inspectorPane)
        inspectorPane->updatePlayback(false, 0.0);
}

void BrowserPanel::changeListenerCallback(juce::ChangeBroadcaster*)
{
    const bool playing = previewTransport.isPlaying();
    if (!playing)
        stopTimer();
    if (inspectorPane)
    {
        const double len = previewTransport.getLengthInSeconds();
        const double frac = (playing && len > 0.0) ? (previewTransport.getCurrentPosition() / len) : 0.0;
        inspectorPane->updatePlayback(playing && previewingFile == selectedAudioFile, frac);
    }
}

void BrowserPanel::timerCallback()
{
    if (!previewTransport.isPlaying())
    {
        stopTimer();
        if (inspectorPane)
            inspectorPane->updatePlayback(false, 0.0);
        return;
    }
    if (inspectorPane && previewingFile == selectedAudioFile)
    {
        const double len = previewTransport.getLengthInSeconds();
        const double frac = len > 0.0 ? (previewTransport.getCurrentPosition() / len) : 0.0;
        inspectorPane->updatePlayback(true, frac);
    }
}

void BrowserPanel::previewSample(const juce::File& file, double startFraction)
{
    stopPreview();
    if (auto* reader = formatManager.createReaderFor(file))
    {
        currentReaderSource = std::make_unique<juce::AudioFormatReaderSource>(reader, true);
        previewTransport.setSource(currentReaderSource.get(), 32768, &previewReader, reader->sampleRate);
        const double len = previewTransport.getLengthInSeconds();
        previewTransport.setPosition(std::clamp(startFraction, 0.0, 0.99) * len);
        previewTransport.start();
        previewingFile = file;
        if (previewTransport.isPlaying())
        {
            startTimerHz(20);
            if (inspectorPane)
                inspectorPane->updatePlayback(previewingFile == selectedAudioFile, startFraction);
        }
    }
}

void BrowserPanel::seekPreview(double fraction)
{
    if (!selectedAudioFile.existsAsFile())
        return;
    if (previewingFile == selectedAudioFile && currentReaderSource != nullptr)
    {
        const double len = previewTransport.getLengthInSeconds();
        previewTransport.setPosition(std::clamp(fraction, 0.0, 0.99) * len);
        if (!previewTransport.isPlaying())
        {
            previewTransport.start();
            startTimerHz(20);
        }
        inspectorPane->updatePlayback(true, fraction);
    }
    else
    {
        previewSample(selectedAudioFile, fraction);
    }
}

} // namespace musika::ui
