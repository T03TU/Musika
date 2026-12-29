// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../InstallerTypes.h"
#include "../GitHubUpdater.h"
#include "../WindowsIntegration.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace musika::installer::ui
{

// Exact Dark Studio DAW palette matching Musika Studio Setup specification.
namespace Theme
{
    inline const juce::Colour backdrop       { 0xff05080c };
    inline const juce::Colour windowBg       { 0xff080c11 };
    inline const juce::Colour sidebarBg      { 0xff0b1118 };
    inline const juce::Colour surface        { 0xff0f161f };
    inline const juce::Colour elevated       { 0xff151f2b };
    inline const juce::Colour hover          { 0xff1b2837 };
    inline const juce::Colour borderSubtle   { 0xff1e2c3d };
    inline const juce::Colour borderStrong   { 0xff2b3e54 };

    inline const juce::Colour textPrimary    { 0xffedf3fa };
    inline const juce::Colour textSecondary  { 0xff9fb0c3 };
    inline const juce::Colour textMuted      { 0xff66788d };

    inline const juce::Colour cyan           { 0xff00e5ff };
    inline const juce::Colour mint           { 0xff5bf77d };
    inline const juce::Colour lime           { 0xffa3ff12 };
    inline const juce::Colour amber          { 0xfff59e0b };
    inline const juce::Colour coral          { 0xffff4d6d };

    inline const juce::Colour successBg      { 0x18a3ff12 };
    inline const juce::Colour cyanBg         { 0x1800e5ff };
    inline const juce::Colour amberBg        { 0x1af59e0b };
    inline const juce::Colour coralBg        { 0x1aff4d6d };
    inline const juce::Colour terminalBg     { 0xff060a0f };

    inline constexpr int windowWidth         = 900;
    inline constexpr int windowHeight        = 600;
    inline constexpr int cornerRadius        = 16;
    inline constexpr int titleBarHeight      = 44;
    inline constexpr int sidebarWidth        = 236;
    inline constexpr int footerHeight        = 62;
    inline constexpr double twoPi            = 6.28318530717958647692;

    inline juce::Font uiFont(float size, int styleFlags = juce::Font::plain)
    {
        return juce::Font(juce::FontOptions("Segoe UI", size, styleFlags));
    }

    inline juce::Font monoFont(float size, int styleFlags = juce::Font::plain)
    {
        return juce::Font(juce::FontOptions("Consolas", size, styleFlags));
    }

    inline juce::ColourGradient brandGradient(float x1, float y1, float x2, float y2)
    {
        juce::ColourGradient grad(cyan, x1, y1, lime, x2, y2, false);
        grad.addColour(0.52, mint);
        return grad;
    }

    inline juce::ColourGradient dangerGradient(float x1, float y1, float x2, float y2)
    {
        return juce::ColourGradient(coral, x1, y1, amber, x2, y2, false);
    }

    inline juce::ColourGradient repairGradient(float x1, float y1, float x2, float y2)
    {
        return juce::ColourGradient(amber, x1, y1, juce::Colour(0xfffbbf24), x2, y2, false);
    }

    inline juce::String formatBytes(int64_t bytes)
    {
        if (bytes < 0)
            return "Unknown";
        const double b = static_cast<double>(bytes);
        if (b >= 1024.0 * 1024.0 * 1024.0)
            return juce::String(b / (1024.0 * 1024.0 * 1024.0), 1) + " GB";
        if (b >= 1024.0 * 1024.0)
            return juce::String(b / (1024.0 * 1024.0), 1) + " MB";
        if (b >= 1024.0)
            return juce::String(b / 1024.0, 0) + " KB";
        return juce::String(bytes) + " B";
    }

    inline juce::String formatDuration(double seconds)
    {
        if (!std::isfinite(seconds) || seconds < 0.0)
            return "--:--";
        const int total = static_cast<int>(std::round(seconds));
        const int mins = total / 60;
        const int secs = total % 60;
        return juce::String(mins).paddedLeft('0', 2) + ":" + juce::String(secs).paddedLeft('0', 2);
    }

    // Ambient tapered harmonic sine waves echoing StartupSplash aesthetics
    inline void drawAmbientWaves(juce::Graphics& g, juce::Rectangle<float> bounds, double phase,
                                 float alphaScale = 1.0f, juce::Colour tint = cyan)
    {
        struct WaveSpec { float amp; float freq; float speed; float alpha; float width; int colourSlot; };
        const std::array<WaveSpec, 3> waves {{
            { 20.0f, 0.0085f, 0.90f, 0.085f, 1.6f, 0 },
            { 14.0f, 0.0135f, 1.35f, 0.055f, 1.2f, 1 },
            {  9.0f, 0.0190f, -0.75f, 0.042f, 1.0f, 2 }
        }};

        const float cy = bounds.getY() + bounds.getHeight() * 0.54f;
        const float w = bounds.getWidth();
        if (w <= 1.0f)
            return;

        for (const auto& spec : waves)
        {
            juce::Path path;
            bool started = false;
            for (float x = 0.0f; x <= w + 8.0f; x += 8.0f)
            {
                const float normX = juce::jlimit(0.0f, 1.0f, x / w);
                const float env = std::sin(normX * static_cast<float>(twoPi * 0.5));
                const float y = cy + std::sin(x * spec.freq + static_cast<float>(phase) * spec.speed)
                                   * spec.amp * env;
                if (!started)
                {
                    path.startNewSubPath(bounds.getX() + x, y);
                    started = true;
                }
                else
                {
                    path.lineTo(bounds.getX() + x, y);
                }
            }
            const juce::Colour col = spec.colourSlot == 0 ? tint
                                   : spec.colourSlot == 1 ? tint.interpolatedWith(mint, 0.5f)
                                                          : lime;
            g.setColour(col.withAlpha(spec.alpha * alphaScale));
            g.strokePath(path, juce::PathStrokeType(spec.width, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        }
    }

    // Tracked gradient text helper matching StartupSplash
    inline void drawTrackedText(juce::Graphics& g,
                                const juce::String& text,
                                juce::Rectangle<float> area,
                                const juce::Font& font,
                                float trackingEm,
                                juce::Colour startColour,
                                juce::Colour midColour,
                                juce::Colour endColour,
                                bool leftAligned = false)
    {
        if (text.isEmpty())
            return;

        const float spacing = font.getHeight() * trackingEm;
        const int len = text.length();
        std::vector<float> advances(static_cast<std::size_t>(len), 0.0f);
        float totalW = 0.0f;

        juce::GlyphArrangement ga;
        for (int i = 0; i < len; ++i)
        {
            ga.clear();
            ga.addLineOfText(font, text.substring(i, i + 1), 0.0f, 0.0f);
            const float step = std::max(ga.getBoundingBox(0, -1, false).getWidth(), font.getHeight() * 0.30f);
            advances[static_cast<std::size_t>(i)] = step;
            totalW += step + (i + 1 < len ? spacing : 0.0f);
        }

        float x = leftAligned ? area.getX() : (area.getCentreX() - totalW * 0.5f);
        const float baselineY = area.getCentreY() + font.getAscent() * 0.36f;

        juce::ColourGradient grad(startColour, x, area.getY(),
                                  endColour, std::max(x + 1.0f, x + totalW), area.getBottom(), false);
        grad.addColour(0.52, midColour);

        g.setFont(font);
        g.setGradientFill(grad);
        for (int i = 0; i < len; ++i)
        {
            g.drawSingleLineText(text.substring(i, i + 1),
                                 static_cast<int>(std::round(x)),
                                 static_cast<int>(std::round(baselineY)));
            x += advances[static_cast<std::size_t>(i)] + spacing;
        }
    }

    // Pure vector fallback matching Musika's cyan->lime squircle waveform emblem
    inline void drawVectorBrandIcon(juce::Graphics& g, juce::Rectangle<float> bounds)
    {
        const float size = bounds.getWidth();
        const float corner = size * (112.0f / 512.0f);
        const auto base = bounds.reduced(size * 0.015f);

        juce::ColourGradient bg(elevated, base.getCentreX(), base.getY(),
                                juce::Colour(0xff060a0f), base.getX(), base.getBottom(), true);
        g.setGradientFill(bg);
        g.fillRoundedRectangle(base, corner);
        g.setColour(borderStrong);
        g.drawRoundedRectangle(base, corner, std::max(1.0f, size * 0.012f));

        const float sx = size / 512.0f;
        const auto pt = [&](float x, float y) -> juce::Point<float>
        {
            return { bounds.getX() + x * sx, bounds.getY() + y * sx };
        };

        const float ringRadius = 164.0f * sx;
        const auto ringRect = juce::Rectangle<float>(ringRadius * 2.0f, ringRadius * 2.0f)
                                  .withCentre(bounds.getCentre());
        auto grad = brandGradient(pt(60, 400).x, pt(60, 400).y, pt(450, 100).x, pt(450, 100).y);
        g.setGradientFill(grad);
        g.drawEllipse(ringRect, 20.0f * sx);

        juce::Path ribbon;
        ribbon.startNewSubPath(pt(93, 262));
        ribbon.cubicTo(pt(116, 302), pt(148, 296), pt(172, 232));
        ribbon.cubicTo(pt(192, 178), pt(212, 178), pt(232, 234));
        ribbon.cubicTo(pt(244, 268), pt(250, 288), pt(256, 288));
        ribbon.cubicTo(pt(262, 288), pt(268, 268), pt(280, 234));
        ribbon.cubicTo(pt(300, 178), pt(320, 178), pt(340, 232));
        ribbon.cubicTo(pt(364, 296), pt(396, 302), pt(419, 262));
        g.setGradientFill(grad);
        g.strokePath(ribbon, juce::PathStrokeType(26.0f * sx, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    }

    // Animated brand icon with glowing halo + rotating shimmer arc
    inline void drawBrandIcon(juce::Graphics& g,
                              juce::Rectangle<float> iconRect,
                              const juce::Image& brandImage,
                              double animPhase,
                              juce::Colour accentTint = cyan)
    {
        const float iconSize = iconRect.getWidth();
        const float corner = iconSize * (112.0f / 512.0f);

        // Soft pulsing halo
        const float breath = 0.5f + 0.5f * std::sin(static_cast<float>(animPhase) * static_cast<float>(twoPi / 3.2));
        const float haloR = iconSize * (0.68f + 0.08f * breath);
        const auto haloRect = juce::Rectangle<float>(haloR * 2.0f, haloR * 2.0f).withCentre(iconRect.getCentre());
        juce::ColourGradient halo(accentTint.withAlpha(0.26f + 0.10f * breath),
                                  iconRect.getCentreX(), iconRect.getCentreY(),
                                  juce::Colours::transparentBlack,
                                  haloRect.getX(), iconRect.getCentreY(), true);
        halo.addColour(0.55, mint.withAlpha(0.10f * (0.7f + 0.3f * breath)));
        g.setGradientFill(halo);
        g.fillEllipse(haloRect);

        // Drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(iconRect.translated(0.0f, 3.0f), corner);

        {
            juce::Graphics::ScopedSaveState clip(g);
            juce::Path mask;
            mask.addRoundedRectangle(iconRect, corner);
            g.reduceClipRegion(mask);

            if (brandImage.isValid())
                g.drawImage(brandImage, iconRect,
                            juce::RectanglePlacement::centred | juce::RectanglePlacement::stretchToFit);
            else
                drawVectorBrandIcon(g, iconRect);

            // Rotating shimmer arc
            const float ringR = iconSize * (164.0f / 512.0f);
            const float angle = static_cast<float>(std::fmod(animPhase * (twoPi / 3.6), twoPi));
            juce::Path arc;
            arc.addCentredArc(iconRect.getCentreX(), iconRect.getCentreY(),
                              ringR, ringR, 0.0f, angle, angle + 0.92f, true);
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.strokePath(arc, juce::PathStrokeType(std::max(1.5f, iconSize * 0.036f),
                                                   juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
        }

        g.setColour(borderStrong.withAlpha(0.8f));
        g.drawRoundedRectangle(iconRect, corner, 1.0f);
    }

    // Small crisp geometric icons for cards, stages, and buttons
    inline void drawCheckIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col, float stroke = 2.0f)
    {
        juce::Path p;
        p.startNewSubPath(r.getX() + r.getWidth() * 0.20f, r.getY() + r.getHeight() * 0.54f);
        p.lineTo(r.getX() + r.getWidth() * 0.42f, r.getY() + r.getHeight() * 0.76f);
        p.lineTo(r.getX() + r.getWidth() * 0.82f, r.getY() + r.getHeight() * 0.26f);
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    inline void drawCrossIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col, float stroke = 1.8f)
    {
        const auto inner = r.reduced(r.getWidth() * 0.24f);
        juce::Path p;
        p.startNewSubPath(inner.getX(), inner.getY());
        p.lineTo(inner.getRight(), inner.getBottom());
        p.startNewSubPath(inner.getRight(), inner.getY());
        p.lineTo(inner.getX(), inner.getBottom());
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }

    inline void drawSpinner(juce::Graphics& g, juce::Rectangle<float> r, double phase, juce::Colour col, float stroke = 2.0f)
    {
        const float rad = std::min(r.getWidth(), r.getHeight()) * 0.42f;
        const auto c = r.getCentre();
        g.setColour(col.withAlpha(0.18f));
        g.drawEllipse(juce::Rectangle<float>(rad * 2.0f, rad * 2.0f).withCentre(c), stroke);

        const float a = static_cast<float>(std::fmod(phase * 5.2, twoPi));
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, rad, rad, 0.0f, a, a + 1.85f, true);
        g.setColour(col);
        g.strokePath(arc, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    inline void drawPill(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text,
                         juce::Colour bg, juce::Colour border, juce::Colour fg,
                         float fontSize = 10.5f, bool withDot = false, juce::Colour dotCol = {})
    {
        const float rad = r.getHeight() * 0.5f;
        g.setColour(bg);
        g.fillRoundedRectangle(r, rad);
        g.setColour(border);
        g.drawRoundedRectangle(r.reduced(0.5f), rad, 1.0f);

        auto textArea = r.reduced(8.0f, 0.0f);
        if (withDot)
        {
            const float dotR = 3.2f;
            const float dx = textArea.getX() + dotR;
            const float dy = r.getCentreY();
            const auto dc = dotCol.isTransparent() ? fg : dotCol;
            g.setColour(dc.withAlpha(0.35f));
            g.fillEllipse(juce::Rectangle<float>(dotR * 3.6f, dotR * 3.6f).withCentre({ dx, dy }));
            g.setColour(dc);
            g.fillEllipse(juce::Rectangle<float>(dotR * 2.0f, dotR * 2.0f).withCentre({ dx, dy }));
            textArea.removeFromLeft(dotR * 2.0f + 7.0f);
        }

        g.setFont(uiFont(fontSize, juce::Font::bold));
        g.setColour(fg);
        g.drawText(text, textArea, withDot ? juce::Justification::centredLeft : juce::Justification::centred, true);
    }

    enum class ProgressStyle { brand, repair, danger };

    inline void drawProgressBar(juce::Graphics& g, juce::Rectangle<float> track,
                                double pct0to100, double phase, ProgressStyle style = ProgressStyle::brand,
                                bool paused = false)
    {
        const float rad = track.getHeight() * 0.5f;
        g.setColour(juce::Colour(0xff0d141c));
        g.fillRoundedRectangle(track, rad);
        g.setColour(borderSubtle);
        g.drawRoundedRectangle(track.reduced(0.5f), rad, 1.0f);

        const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>(pct0to100 / 100.0));
        if (frac <= 0.002f)
            return;

        const float fillW = std::max(track.getHeight(), track.getWidth() * frac);
        const auto fill = track.withWidth(fillW);

        juce::Graphics::ScopedSaveState clip(g);
        juce::Path p;
        p.addRoundedRectangle(fill, rad);
        g.reduceClipRegion(p);

        auto grad = style == ProgressStyle::repair ? repairGradient(track.getX(), track.getY(), track.getRight(), track.getY())
                  : style == ProgressStyle::danger ? dangerGradient(track.getX(), track.getY(), track.getRight(), track.getY())
                                                   : brandGradient(track.getX(), track.getY(), track.getRight(), track.getY());
        g.setGradientFill(grad);
        g.fillRect(fill);

        if (!paused && frac < 1.0f)
        {
            const float cycle = static_cast<float>(std::fmod(phase * 0.72, 1.0));
            const float sw = track.getWidth() * 0.30f;
            const float sx = (track.getX() - sw) + (track.getWidth() + sw * 2.0f) * cycle;
            juce::ColourGradient shimmer(juce::Colours::transparentWhite, sx, track.getCentreY(),
                                         juce::Colours::transparentWhite, sx + sw, track.getCentreY(), false);
            shimmer.addColour(0.5, juce::Colours::white.withAlpha(0.38f));
            g.setGradientFill(shimmer);
            g.fillRect(sx, fill.getY(), sw, fill.getHeight());
        }
    }

    inline void drawSuccessRing(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col1,
                                juce::Colour col2, bool isDanger = false)
    {
        const float size = std::min(r.getWidth(), r.getHeight());
        const auto circle = juce::Rectangle<float>(size, size).withCentre(r.getCentre());

        juce::ColourGradient halo(col1.withAlpha(0.24f), circle.getCentreX(), circle.getCentreY(),
                                  juce::Colours::transparentBlack, circle.getX() - size * 0.2f, circle.getCentreY(), true);
        g.setGradientFill(halo);
        g.fillEllipse(circle.expanded(size * 0.28f));

        g.setColour(surface);
        g.fillEllipse(circle);

        juce::ColourGradient ring(col1, circle.getX(), circle.getBottom(),
                                  col2, circle.getRight(), circle.getY(), false);
        g.setGradientFill(ring);
        g.drawEllipse(circle.reduced(2.0f), 3.2f);

        drawCheckIcon(g, circle.reduced(size * 0.26f), isDanger ? col1 : col2, 3.2f);
    }

    inline void drawCard(juce::Graphics& g, juce::Rectangle<float> r,
                         bool hovered = false, bool highlighted = false,
                         juce::Colour accent = cyan, float radius = 12.0f)
    {
        g.setColour(hovered ? elevated : surface);
        g.fillRoundedRectangle(r, radius);

        if (highlighted)
        {
            juce::ColourGradient tint(accent.withAlpha(0.08f), r.getX(), r.getY(),
                                      juce::Colours::transparentBlack, r.getRight(), r.getBottom(), false);
            g.setGradientFill(tint);
            g.fillRoundedRectangle(r, radius);
        }

        const auto borderCol = highlighted ? accent.withAlpha(hovered ? 0.85f : 0.55f)
                             : hovered     ? borderStrong
                                           : borderSubtle;
        g.setColour(borderCol);
        g.drawRoundedRectangle(r.reduced(0.5f), radius, highlighted ? 1.4f : 1.0f);
    }
} // namespace Theme

// Custom studio button supporting Primary (gradient), Repair (amber), Danger (coral), Secondary, and Ghost styles.
class StudioButton final : public juce::Button
{
public:
    enum class Variant { primary, repair, danger, secondary, ghost };

    explicit StudioButton(const juce::String& label = {}, Variant v = Variant::secondary)
        : juce::Button(label), variant(v)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(true);
    }

    void setVariant(Variant v) { variant = v; repaint(); }
    Variant getVariant() const noexcept { return variant; }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        const float radius = 8.0f;
        const bool enabled = isEnabled();
        const float alpha = enabled ? 1.0f : 0.40f;

        if (variant == Variant::primary)
        {
            auto grad = Theme::brandGradient(bounds.getX(), bounds.getY(), bounds.getRight(), bounds.getBottom());
            if (shouldDrawButtonAsDown)
                g.setGradientFill(grad);
            else
                g.setGradientFill(grad);
            g.setOpacity(alpha * (shouldDrawButtonAsDown ? 0.86f : shouldDrawButtonAsHighlighted ? 1.0f : 0.93f));
            g.fillRoundedRectangle(bounds, radius);

            if (shouldDrawButtonAsHighlighted && enabled)
            {
                g.setColour(juce::Colours::white.withAlpha(0.18f));
                g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1.2f);
            }
            g.setOpacity(alpha);
            g.setColour(juce::Colour(0xff050a0e));
        }
        else if (variant == Variant::repair)
        {
            auto grad = Theme::repairGradient(bounds.getX(), bounds.getY(), bounds.getRight(), bounds.getBottom());
            g.setGradientFill(grad);
            g.setOpacity(alpha * (shouldDrawButtonAsDown ? 0.85f : 0.95f));
            g.fillRoundedRectangle(bounds, radius);
            g.setOpacity(alpha);
            g.setColour(juce::Colour(0xff140d02));
        }
        else if (variant == Variant::danger)
        {
            auto grad = Theme::dangerGradient(bounds.getX(), bounds.getY(), bounds.getRight(), bounds.getBottom());
            g.setGradientFill(grad);
            g.setOpacity(alpha * (shouldDrawButtonAsDown ? 0.85f : 0.95f));
            g.fillRoundedRectangle(bounds, radius);
            g.setOpacity(alpha);
            g.setColour(juce::Colours::white);
        }
        else if (variant == Variant::secondary)
        {
            g.setColour((shouldDrawButtonAsDown ? Theme::hover.darker(0.1f)
                         : shouldDrawButtonAsHighlighted ? Theme::hover
                                                         : Theme::elevated).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bounds, radius);
            g.setColour((shouldDrawButtonAsHighlighted ? Theme::borderStrong : Theme::borderSubtle).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
            g.setColour(Theme::textPrimary.withMultipliedAlpha(alpha));
        }
        else // ghost
        {
            if (shouldDrawButtonAsHighlighted && enabled)
            {
                g.setColour(Theme::elevated.withAlpha(0.75f));
                g.fillRoundedRectangle(bounds, radius);
            }
            g.setColour((shouldDrawButtonAsHighlighted ? Theme::textPrimary : Theme::textSecondary).withMultipliedAlpha(alpha));
        }

        g.setFont(Theme::uiFont(12.5f, (variant == Variant::ghost) ? juce::Font::plain : juce::Font::bold));
        g.drawText(getButtonText(), getLocalBounds().reduced(10, 0), juce::Justification::centred, true);

        if (hasKeyboardFocus(true))
        {
            g.setColour(Theme::cyan.withAlpha(0.75f));
            g.drawRoundedRectangle(bounds.expanded(0.5f), radius + 1.0f, 1.5f);
        }
    }

private:
    Variant variant;
};

// Studio-styled checkbox with glowing accent tick and optional subtitle.
class StudioCheckBox final : public juce::ToggleButton
{
public:
    StudioCheckBox(const juce::String& label = {}, juce::Colour accentColour = Theme::cyan)
        : juce::ToggleButton(label), accent(accentColour)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(true);
    }

    void setAccentColour(juce::Colour c) { accent = c; repaint(); }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const float boxSize = 18.0f;
        const auto box = juce::Rectangle<float>(bounds.getX() + 1.0f,
                                                bounds.getCentreY() - boxSize * 0.5f,
                                                boxSize, boxSize);
        const bool checked = getToggleState();
        const float alpha = isEnabled() ? 1.0f : 0.45f;

        if (checked)
        {
            g.setColour(accent.withAlpha(0.20f * alpha));
            g.fillRoundedRectangle(box.expanded(2.0f), 6.0f);
            g.setColour(accent.withAlpha(alpha));
            g.fillRoundedRectangle(box, 5.0f);
            Theme::drawCheckIcon(g, box.reduced(2.5f), juce::Colour(0xff050a0e).withAlpha(alpha), 2.2f);
        }
        else
        {
            g.setColour((shouldDrawButtonAsHighlighted ? Theme::hover : Theme::elevated).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(box, 5.0f);
            g.setColour((shouldDrawButtonAsHighlighted ? Theme::borderStrong : Theme::borderSubtle).withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(box, 5.0f, 1.2f);
        }

        auto textArea = bounds.withTrimmedLeft(boxSize + 10.0f);
        g.setFont(Theme::uiFont(12.5f, checked ? juce::Font::bold : juce::Font::plain));
        g.setColour((checked ? Theme::textPrimary : Theme::textSecondary).withMultipliedAlpha(alpha));
        g.drawText(getButtonText(), textArea, juce::Justification::centredLeft, true);

        if (hasKeyboardFocus(true))
        {
            g.setColour(accent.withAlpha(0.65f));
            g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);
        }
    }

private:
    juce::Colour accent;
};

// Dark studio JUCE LookAndFeel for TextEditor, ScrollBar, ComboBox, Tooltips, etc.
class SetupLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SetupLookAndFeel()
    {
        setColour(juce::TextEditor::backgroundColourId, Theme::terminalBg);
        setColour(juce::TextEditor::textColourId, Theme::textPrimary);
        setColour(juce::TextEditor::outlineColourId, Theme::borderSubtle);
        setColour(juce::TextEditor::focusedOutlineColourId, Theme::cyan.withAlpha(0.75f));
        setColour(juce::TextEditor::highlightColourId, Theme::cyan.withAlpha(0.24f));
        setColour(juce::TextEditor::highlightedTextColourId, Theme::textPrimary);
        setColour(juce::CaretComponent::caretColourId, Theme::cyan);
        setColour(juce::ScrollBar::thumbColourId, Theme::borderStrong);
        setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
        setColour(juce::Label::textColourId, Theme::textPrimary);
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override
    {
        if (thumbSize <= 0)
            return;

        juce::Rectangle<float> thumb;
        if (isScrollbarVertical)
            thumb = { static_cast<float>(x) + 2.0f, static_cast<float>(thumbStartPosition),
                      static_cast<float>(std::max(4, width - 4)), static_cast<float>(thumbSize) };
        else
            thumb = { static_cast<float>(thumbStartPosition), static_cast<float>(y) + 2.0f,
                      static_cast<float>(thumbSize), static_cast<float>(std::max(4, height - 4)) };

        const float rad = std::min(thumb.getWidth(), thumb.getHeight()) * 0.5f;
        const auto col = (isMouseDown ? Theme::cyan : isMouseOver ? Theme::borderStrong.brighter(0.25f) : Theme::borderStrong);
        g.setColour(col.withAlpha(isMouseOver || isMouseDown ? 0.85f : 0.55f));
        g.fillRoundedRectangle(thumb, rad);
    }

    int getDefaultScrollbarWidth() override { return 8; }

    void fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& ed) override
    {
        g.setColour(ed.findColour(juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 8.0f);
    }

    void drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& ed) override
    {
        const auto col = ed.hasKeyboardFocus(true) ? ed.findColour(juce::TextEditor::focusedOutlineColourId)
                                                   : ed.findColour(juce::TextEditor::outlineColourId);
        g.setColour(col);
        g.drawRoundedRectangle(0.5f, 0.5f, static_cast<float>(width) - 1.0f,
                               static_cast<float>(height) - 1.0f, 8.0f, 1.0f);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int) override { return Theme::uiFont(12.5f, juce::Font::bold); }
    juce::Font getLabelFont(juce::Label&) override { return Theme::uiFont(12.5f); }
};

// Reusable expandable terminal log drawer used across Install / Update / Repair / Uninstall views.
class LogDrawerComponent final : public juce::Component
{
public:
    LogDrawerComponent()
    {
        toggleBtn.setButtonText("Show Live Log");
        toggleBtn.setVariant(StudioButton::Variant::ghost);
        toggleBtn.onClick = [this]
        {
            expanded = !expanded;
            toggleBtn.setButtonText(expanded ? "Hide Live Log" : "Show Live Log");
            logView.setVisible(expanded);
            if (onToggle)
                onToggle(expanded);
            resized();
        };
        addAndMakeVisible(toggleBtn);

        logView.setMultiLine(true);
        logView.setReadOnly(true);
        logView.setScrollbarsShown(true);
        logView.setCaretVisible(false);
        logView.setFont(Theme::monoFont(11.0f));
        logView.setColour(juce::TextEditor::backgroundColourId, Theme::terminalBg);
        logView.setColour(juce::TextEditor::textColourId, Theme::textSecondary);
        logView.setColour(juce::TextEditor::outlineColourId, Theme::borderSubtle);
        logView.setVisible(false);
        addAndMakeVisible(logView);
    }

    std::function<void(bool expanded)> onToggle;

    bool isExpanded() const noexcept { return expanded; }
    int preferredHeight() const noexcept { return expanded ? 156 : 30; }

    void setExpanded(bool e)
    {
        if (expanded == e)
            return;
        expanded = e;
        toggleBtn.setButtonText(expanded ? "Hide Live Log" : "Show Live Log");
        logView.setVisible(expanded);
        resized();
    }

    void clear()
    {
        lines.clear();
        logView.clear();
    }

    void appendLine(const juce::String& tag, const juce::String& message)
    {
        const auto stamp = juce::Time::getCurrentTime().formatted("%H:%M:%S");
        const auto line = "[" + stamp + "] [" + tag + "] " + message + "\n";
        lines += line;
        // Keep bounded memory for very large logs
        if (lines.length() > 65536)
            lines = lines.substring(lines.length() - 49152);
        logView.setText(lines, false);
        logView.moveCaretToEnd();
    }

    void resized() override
    {
        auto b = getLocalBounds();
        toggleBtn.setBounds(b.removeFromTop(28).removeFromLeft(130));
        if (expanded)
        {
            b.removeFromTop(4);
            logView.setBounds(b);
        }
    }

private:
    StudioButton toggleBtn;
    juce::TextEditor logView;
    juce::String lines;
    bool expanded { false };
};

// Shared banner painter (info / amber / coral / success)
inline void drawInfoBanner(juce::Graphics& g,
                           juce::Rectangle<float> r,
                           const juce::String& title,
                           const juce::String& body,
                           juce::Colour accent,
                           juce::Colour bg)
{
    g.setColour(bg);
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(accent.withAlpha(0.45f));
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);

    // Left glowing accent strip
    g.setColour(accent);
    g.fillRoundedRectangle(r.getX() + 1.0f, r.getY() + 8.0f, 3.0f, std::max(8.0f, r.getHeight() - 16.0f), 1.5f);

    auto inner = r.reduced(14.0f, 8.0f);
    auto titleRect = inner.removeFromTop(18.0f);
    g.setFont(Theme::uiFont(12.0f, juce::Font::bold));
    g.setColour(accent.interpolatedWith(Theme::textPrimary, 0.25f));
    g.drawText(title, titleRect, juce::Justification::centredLeft, true);

    g.setFont(Theme::uiFont(11.3f));
    g.setColour(Theme::textSecondary);
    g.drawFittedText(body, inner.toNearestInt(), juce::Justification::topLeft, 3, 0.96f);
}

// Reusable stage checklist painter for Install / Update / Repair / Uninstall live views
inline void drawStageChecklist(juce::Graphics& g,
                               juce::Rectangle<float> bounds,
                               const juce::StringArray& labels,
                               int activeStageIndex,
                               bool finished,
                               bool failed,
                               double animPhase,
                               juce::Colour accent = Theme::cyan)
{
    if (labels.isEmpty())
        return;

    const float rowH = std::min(30.0f, bounds.getHeight() / static_cast<float>(labels.size()));
    float y = bounds.getY();

    for (int i = 0; i < labels.size(); ++i)
    {
        const juce::Rectangle<float> row(bounds.getX(), y, bounds.getWidth(), rowH);
        const bool isDone = finished || (i < activeStageIndex);
        const bool isActive = !finished && (i == activeStageIndex);
        const auto iconRect = juce::Rectangle<float>(16.0f, 16.0f).withCentre({ row.getX() + 10.0f, row.getCentreY() });

        if (isDone)
        {
            g.setColour(Theme::lime.withAlpha(0.16f));
            g.fillEllipse(iconRect.expanded(1.5f));
            Theme::drawCheckIcon(g, iconRect.reduced(1.5f), Theme::lime, 2.0f);
        }
        else if (isActive && failed)
        {
            g.setColour(Theme::coral.withAlpha(0.18f));
            g.fillEllipse(iconRect.expanded(1.5f));
            Theme::drawCrossIcon(g, iconRect.reduced(1.5f), Theme::coral, 2.0f);
        }
        else if (isActive)
        {
            Theme::drawSpinner(g, iconRect, animPhase, accent, 2.0f);
        }
        else
        {
            g.setColour(Theme::borderStrong);
            g.drawEllipse(iconRect.reduced(2.5f), 1.3f);
        }

        const auto textRect = row.withTrimmedLeft(28.0f);
        g.setFont(Theme::uiFont(12.2f, isActive ? juce::Font::bold : juce::Font::plain));
        g.setColour(isDone ? Theme::textSecondary
                  : (isActive && failed) ? Theme::coral
                  : isActive ? Theme::textPrimary
                  : Theme::textMuted);
        g.drawText(labels[i], textRect, juce::Justification::centredLeft, true);

        y += rowH;
    }
}

// Host interface implemented by SetupWindow so all wizard views stay cleanly decoupled.
struct WizardHost
{
    std::function<void()> onStateChanged;
    std::function<void(SetupMode)> onSwitchMode;
    std::function<void()> onRefreshSystemState;
    std::function<void()> onRequestClose;
    std::function<void(const juce::String& title,
                       const juce::String& body,
                       const juce::String& confirmLabel,
                       StudioButton::Variant variant,
                       std::function<void()> onConfirm)> onShowConfirm;
    std::function<void(const juce::String& title, const juce::String& detail)> onShowError;
    // Blocking call safe from background std::jthread; displays File-Locked modal on UI thread.
    std::function<FileLockChoice(const juce::File& lockedFile, const juce::String& reason)> onRequestFileLock;
    std::function<const InstalledState&()> getInstalledState;
    std::function<const std::optional<ReleaseInfo>&()> getLatestRelease;
    std::function<bool()> isCheckingRelease;
    std::function<juce::String()> getReleaseError;
    std::function<void()> onCheckForUpdates;
    std::function<bool()> hasEmbeddedPayload;
};

struct FooterState
{
    juce::String statusText;
    juce::String backText { "Back" };
    bool showBack { false };
    bool backEnabled { true };
    juce::String nextText { "Continue" };
    bool showNext { true };
    bool nextEnabled { true };
    StudioButton::Variant nextVariant { StudioButton::Variant::primary };
};

} // namespace musika::installer::ui
