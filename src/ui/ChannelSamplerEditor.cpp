// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "ChannelSamplerEditor.h"
#include "../engine/SamplerCache.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace musika::ui
{
using namespace engine;
namespace
{
const juce::Identifier ringColourProp { "samplerRingColour" };
const juce::Identifier bipolarProp { "samplerKnobBipolar" };

juce::Colour resolveColourRole(const workspace::PluginColours& c, int role) noexcept
{
    switch (role)
    {
        case 1:  return c.warn;
        case 2:  return c.audio;
        case 3:  return c.crit;
        default: return c.signal;
    }
}

juce::String midiNoteLabel(int note)
{
    static constexpr const char* names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int clamped = std::clamp(note, 0, 127);
    const int octave = clamped / 12 - 1;
    return juce::String(names[clamped % 12]) + juce::String(octave);
}

juce::String formatDuration(double seconds)
{
    const int totalMs = std::max(0, static_cast<int>(std::llround(seconds * 1000.0)));
    const int mins = totalMs / 60000;
    const int secs = (totalMs / 1000) % 60;
    const int tenths = (totalMs % 1000) / 100;
    if (mins > 0)
        return juce::String(mins) + ":" + juce::String(secs).paddedLeft('0', 2) + "." + juce::String(tenths);
    return juce::String(seconds, 2) + " s";
}
} // namespace

// =============================================================================
// Theme-Synced LookAndFeel (Knobs with Value Arcs, ComboBoxes, Target Tabs)
// =============================================================================
class ChannelSamplerEditor::SamplerLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    SamplerLookAndFeel()
    {
        applyColours(workspace::resolvePluginColours(workspace::palettes.front()),
                     workspace::ThemeOverrides::defaultCornerRadius);
    }

    void applyColours(const workspace::PluginColours& c, float radius)
    {
        colors = c;
        cornerRadius = radius;
        setColour(juce::ComboBox::backgroundColourId, c.canvas);
        setColour(juce::ComboBox::outlineColourId, c.border);
        setColour(juce::ComboBox::textColourId, c.ink);
        setColour(juce::ComboBox::arrowColourId, c.textSec);
        setColour(juce::PopupMenu::backgroundColourId, c.surface);
        setColour(juce::PopupMenu::textColourId, c.ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, c.elevatedHover);
        setColour(juce::PopupMenu::highlightedTextColourId, c.ink);
        setColour(juce::Label::textColourId, c.ink);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                          float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                 static_cast<float>(w), static_cast<float>(h)).reduced(3.5f);
        const float radius = std::min(area.getWidth(), area.getHeight()) * 0.5f;
        if (radius <= 2.0f)
            return;

        const auto centre = area.getCentre();
        const float alpha = slider.isEnabled() ? 1.0f : 0.42f;
        const bool hovered = slider.isMouseOverOrDragging();

        const juce::Colour accent = slider.getProperties().contains(ringColourProp)
            ? juce::Colour::fromString(slider.getProperties()[ringColourProp].toString())
            : colors.signal;
        const juce::Colour activeAccent = hovered
            ? (colors.isLight ? accent.darker(0.14f) : accent.brighter(0.20f))
            : accent;
        const bool bipolar = static_cast<bool>(slider.getProperties().getWithDefault(bipolarProp, false));

        // Background track arc
        const float trackRadius = radius + 0.5f;
        juce::Path trackPath;
        trackPath.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                0.0f, rotaryStartAngle, rotaryEndAngle, true);
        const juce::Colour trackBg = colors.isLight ? colors.border.withAlpha(0.85f) : colors.canvas.darker(0.18f);
        g.setColour(trackBg.withMultipliedAlpha(alpha));
        g.strokePath(trackPath, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active value arc
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float anchorAngle = bipolar
            ? (rotaryStartAngle + rotaryEndAngle) * 0.5f
            : rotaryStartAngle;
        if (std::abs(angle - anchorAngle) > 0.02f)
        {
            juce::Path valArc;
            valArc.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                 0.0f, std::min(anchorAngle, angle), std::max(anchorAngle, angle), true);
            g.setColour(activeAccent.withMultipliedAlpha(alpha));
            g.strokePath(valArc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Subtle drop shadow + beveled metallic cap
        const auto cap = juce::Rectangle<float>(radius * 1.66f, radius * 1.66f).withCentre(centre);
        g.setColour(juce::Colours::black.withAlpha((colors.isLight ? 0.16f : 0.40f) * alpha));
        g.fillEllipse(cap.translated(0.0f, 1.4f));

        const juce::Colour capHi = colors.isLight
            ? (hovered ? colors.elevated : colors.elevated.interpolatedWith(colors.surface, 0.25f))
            : (hovered ? colors.elevatedHover.brighter(0.12f) : colors.elevated.brighter(0.10f));
        const juce::Colour capLo = colors.isLight
            ? colors.canvas.darker(0.06f)
            : colors.canvas.darker(0.20f);
        juce::ColourGradient grad(capHi.withMultipliedAlpha(alpha),
                                  centre.x - radius * 0.35f, centre.y - radius * 0.4f,
                                  capLo.withMultipliedAlpha(alpha),
                                  centre.x + radius * 0.5f, centre.y + radius * 0.55f, true);
        g.setGradientFill(grad);
        g.fillEllipse(cap);

        g.setColour(colors.borderStrong.withMultipliedAlpha(alpha));
        g.drawEllipse(cap, 1.2f);
        g.setColour(juce::Colours::white.withAlpha((colors.isLight ? 0.80f : 0.18f) * alpha));
        g.drawEllipse(cap.reduced(1.0f), 0.7f);

        // Pointer tick
        const float capR = cap.getWidth() * 0.5f;
        const auto inner = centre.getPointOnCircumference(capR * 0.28f, angle);
        const auto outer = centre.getPointOnCircumference(capR * 0.84f, angle);
        g.setColour((hovered ? (colors.isLight ? accent.darker(0.20f) : accent.brighter(0.25f)) : accent).withMultipliedAlpha(alpha));
        g.drawLine({ inner, outer }, 2.1f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
        const float alpha = box.isEnabled() ? 1.0f : 0.45f;
        const bool hot = box.isMouseOver() || isButtonDown;
        const float rad = std::clamp(cornerRadius * 0.67f, 2.0f, 6.0f);

        g.setColour(colors.canvas.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(area, rad);
        g.setColour((hot ? colors.borderStrong : colors.border).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(area, rad, 1.0f);

        // Chevron arrow
        const float cx = static_cast<float>(width) - 12.0f;
        const float cy = static_cast<float>(height) * 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath(cx - 3.5f, cy - 1.5f);
        chevron.lineTo(cx, cy + 2.5f);
        chevron.lineTo(cx + 3.5f, cy - 1.5f);
        g.setColour(colors.textSec.withMultipliedAlpha(alpha));
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(7, 1, std::max(1, box.getWidth() - 24), std::max(1, box.getHeight() - 2));
        label.setFont(juce::Font(juce::FontOptions(11.0f)));
        label.setColour(juce::Label::textColourId, colors.ink);
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        g.fillAll(colors.surface);
        g.setColour(colors.border);
        g.drawRect(0, 0, width, height, 1);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                           bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable*, const juce::Colour*) override
    {
        if (isSeparator)
        {
            g.setColour(colors.border);
            g.fillRect(area.reduced(8, 0).withHeight(1).withCentre(area.getCentre()));
            return;
        }
        auto r = area.reduced(3, 1);
        if (isHighlighted && isActive)
        {
            g.setColour(colors.elevatedHover);
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
        }
        g.setColour(isActive ? (isHighlighted ? colors.ink : colors.ink.withAlpha(0.9f)) : colors.textSec.withAlpha(0.45f));
        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        auto textRect = r.reduced(16, 0);
        g.drawFittedText(text, textRect, juce::Justification::centredLeft, 1);
        if (isTicked)
        {
            g.setColour(colors.signal);
            g.fillEllipse(static_cast<float>(r.getX() + 5), static_cast<float>(r.getCentreY() - 3), 6.0f, 6.0f);
        }
        if (hasSubMenu)
        {
            g.setColour(colors.textSec);
            const float ax = static_cast<float>(r.getRight() - 8);
            const float ay = static_cast<float>(r.getCentreY());
            juce::Path p;
            p.startNewSubPath(ax - 2.0f, ay - 3.5f);
            p.lineTo(ax + 2.0f, ay);
            p.lineTo(ax - 2.0f, ay + 3.5f);
            g.strokePath(p, juce::PathStrokeType(1.4f));
        }
        juce::ignoreUnused(shortcutKeyText);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool toggled = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.45f;
        const float rad = std::clamp(cornerRadius * 0.67f, 2.0f, 6.0f);

        juce::Colour bg = toggled
            ? (colors.isLight ? colors.signalSoft : colors.elevated)
            : (colors.isLight ? colors.elevated : colors.canvas.interpolatedWith(colors.surface, 0.45f));
        if (shouldDrawButtonAsDown)
            bg = bg.darker(colors.isLight ? 0.10f : 0.18f);
        else if (shouldDrawButtonAsHighlighted)
            bg = colors.isLight ? bg.darker(0.05f) : bg.brighter(0.10f);

        g.setColour(bg.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(bounds, rad);
        g.setColour((toggled ? colors.signal.withAlpha(0.60f) : colors.border).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(bounds, rad, 1.0f);

        if (toggled)
        {
            g.setColour(colors.signal.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bounds.getX() + 8.0f, bounds.getBottom() - 2.5f,
                                   std::max(4.0f, bounds.getWidth() - 16.0f), 2.0f, 1.0f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const bool toggled = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.45f;
        g.setColour((toggled ? colors.signal : colors.textSec).withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(11.5f, toggled ? juce::Font::bold : juce::Font::plain)));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 2), juce::Justification::centred, 1);
    }

private:
    workspace::PluginColours colors;
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
};

// =============================================================================
// Crisp Custom Vector Icon Button
// =============================================================================
class ChannelSamplerEditor::IconButton final : public juce::Component,
                                               public juce::SettableTooltipClient
{
public:
    enum class Icon
    {
        tabSmp,
        tabIns,
        tabMisc,
        folder,
        search,
        closeX,
        wrench,
        valve,
        stopSquare
    };

    IconButton(Icon iconKind, const workspace::PluginColours& c, const float& radiusRef,
               ColourRole activeRole = ColourRole::signal, bool isTabStyle = false)
        : icon(iconKind), colors(c), cornerRadius(radiusRef), role(activeRole), tabStyle(isTabStyle)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setActive(bool isActive)
    {
        if (active != isActive)
        {
            active = isActive;
            repaint();
        }
    }

    bool isActive() const noexcept { return active; }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        const bool hot = hovered && isEnabled();
        const juce::Colour accent = resolveColourRole(colors, static_cast<int>(role));

        if (tabStyle)
        {
            const float rad = std::clamp(cornerRadius * 0.83f, 2.0f, 7.0f);
            if (active)
            {
                g.setColour(colors.canvas.withMultipliedAlpha(alpha));
                g.fillRoundedRectangle(bounds.reduced(1.5f), rad);
                g.setColour(colors.border.withMultipliedAlpha(alpha));
                g.drawRoundedRectangle(bounds.reduced(1.5f), rad, 1.0f);
                g.setColour(accent.withMultipliedAlpha(alpha));
                g.fillRoundedRectangle(bounds.getX() + 9.0f, bounds.getBottom() - 4.5f,
                                       std::max(4.0f, bounds.getWidth() - 18.0f), 2.2f, 1.1f);
            }
            else if (hot)
            {
                g.setColour(colors.elevatedHover.withMultipliedAlpha(alpha));
                g.fillRoundedRectangle(bounds.reduced(1.5f), rad);
            }
        }
        else
        {
            const float rad = std::clamp(cornerRadius * 0.67f, 2.0f, 6.0f);
            juce::Colour bg = active ? colors.canvas : colors.elevated;
            if (pressed)
                bg = bg.darker(colors.isLight ? 0.12f : 0.20f);
            else if (hot)
                bg = colors.isLight ? bg.darker(0.06f) : bg.brighter(0.12f);

            g.setColour(bg.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bounds.reduced(0.5f), rad);
            g.setColour((active ? accent.withAlpha(0.65f) : (hot ? colors.borderStrong : colors.border))
                        .withMultipliedAlpha(alpha));
            g.drawRoundedRectangle(bounds.reduced(0.5f), rad, 1.0f);
        }

        const juce::Colour fg = (active ? accent : (hot ? colors.ink : colors.textSec)).withMultipliedAlpha(alpha);
        g.setColour(fg);
        drawGlyph(g, bounds.reduced(tabStyle ? 11.0f : 5.5f), fg);
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; pressed = false; repaint(); }
    void mouseDown(const juce::MouseEvent&) override { if (isEnabled()) { pressed = true; repaint(); } }
    void mouseUp(const juce::MouseEvent& e) override
    {
        const bool wasPressed = pressed;
        pressed = false;
        repaint();
        if (wasPressed && isEnabled() && getLocalBounds().contains(e.getPosition()) && onClick)
            onClick();
    }

    std::function<void()> onClick;

private:
    void drawGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col) const
    {
        const float cx = r.getCentreX();
        const float cy = r.getCentreY();
        const float w = r.getWidth();
        const float h = r.getHeight();
        const juce::PathStrokeType stroke(1.75f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        switch (icon)
        {
            case Icon::tabSmp:
            {
                g.setColour(col.withAlpha(0.35f));
                g.drawHorizontalLine(static_cast<int>(cy), r.getX(), r.getRight());
                g.setColour(col);
                juce::Path wave;
                wave.startNewSubPath(r.getX(), cy);
                wave.lineTo(r.getX() + w * 0.16f, cy - h * 0.24f);
                wave.lineTo(r.getX() + w * 0.30f, cy + h * 0.30f);
                wave.lineTo(r.getX() + w * 0.45f, cy - h * 0.44f);
                wave.lineTo(r.getX() + w * 0.60f, cy + h * 0.40f);
                wave.lineTo(r.getX() + w * 0.74f, cy - h * 0.22f);
                wave.lineTo(r.getX() + w * 0.88f, cy + h * 0.14f);
                wave.lineTo(r.getRight(), cy);
                g.strokePath(wave, stroke);
                break;
            }
            case Icon::tabIns:
            {
                const juce::Point<float> p0(r.getX() + 1.0f, r.getBottom() - 2.0f);
                const juce::Point<float> p1(r.getX() + w * 0.26f, r.getY() + 2.0f);
                const juce::Point<float> p2(r.getX() + w * 0.66f, cy + h * 0.08f);
                const juce::Point<float> p3(r.getRight() - 1.0f, r.getBottom() - 2.0f);
                juce::Path env;
                env.startNewSubPath(p0);
                env.lineTo(p1);
                env.lineTo(p2);
                env.lineTo(p3);
                g.strokePath(env, stroke);
                for (const auto pt : { p1, p2 })
                    g.fillEllipse(pt.x - 2.2f, pt.y - 2.2f, 4.4f, 4.4f);
                break;
            }
            case Icon::tabMisc:
            case Icon::wrench:
            {
                const float sc = std::min(w, h) * 0.42f;
                juce::Path wr;
                wr.startNewSubPath(cx - sc * 0.72f, cy + sc * 0.72f);
                wr.lineTo(cx + sc * 0.22f, cy - sc * 0.22f);
                wr.addCentredArc(cx + sc * 0.48f, cy - sc * 0.48f, sc * 0.44f, sc * 0.44f,
                                 0.0f, 0.75f, 5.25f, true);
                g.strokePath(wr, juce::PathStrokeType(tabStyle ? 2.0f : 1.7f,
                                                      juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
                g.fillEllipse(cx - sc * 0.84f, cy + sc * 0.56f, 2.8f, 2.8f);
                break;
            }
            case Icon::folder:
            {
                juce::Path f;
                f.startNewSubPath(r.getX(), r.getY() + h * 0.20f);
                f.lineTo(r.getX() + w * 0.36f, r.getY() + h * 0.20f);
                f.lineTo(r.getX() + w * 0.48f, r.getY() + h * 0.34f);
                f.lineTo(r.getRight(), r.getY() + h * 0.34f);
                f.lineTo(r.getRight(), r.getBottom() - h * 0.12f);
                f.lineTo(r.getX(), r.getBottom() - h * 0.12f);
                f.closeSubPath();
                g.strokePath(f, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered));
                break;
            }
            case Icon::search:
            {
                const float rad = std::min(w, h) * 0.30f;
                const juce::Point<float> lens(cx - w * 0.12f, cy - h * 0.12f);
                g.drawEllipse(lens.x - rad, lens.y - rad, rad * 2.0f, rad * 2.0f, 1.5f);
                g.drawLine(lens.x + rad * 0.7f, lens.y + rad * 0.7f, r.getRight() - 1.0f, r.getBottom() - 1.0f, 1.75f);
                break;
            }
            case Icon::closeX:
            {
                const float d = std::min(w, h) * 0.32f;
                g.drawLine(cx - d, cy - d, cx + d, cy + d, 1.7f);
                g.drawLine(cx + d, cy - d, cx - d, cy + d, 1.7f);
                break;
            }
            case Icon::valve:
            {
                const float tw = w * 0.62f;
                const float th = h * 0.74f;
                const auto dome = juce::Rectangle<float>(cx - tw * 0.5f, r.getY(), tw, th);
                g.drawRoundedRectangle(dome, tw * 0.42f, 1.4f);
                // Internal grid + filament
                g.drawHorizontalLine(static_cast<int>(dome.getY() + th * 0.38f), dome.getX() + 2.5f, dome.getRight() - 2.5f);
                g.drawVerticalLine(static_cast<int>(cx), dome.getY() + th * 0.42f, dome.getBottom());
                // Base pins
                const float py1 = dome.getBottom();
                const float py2 = r.getBottom();
                for (float dx : { -tw * 0.25f, 0.0f, tw * 0.25f })
                    g.drawLine(cx + dx, py1, cx + dx, py2, 1.3f);
                break;
            }
            case Icon::stopSquare:
            {
                const float s = std::min(w, h) * 0.66f;
                g.fillRoundedRectangle(cx - s * 0.5f, cy - s * 0.5f, s, s, 1.5f);
                break;
            }
        }
    }

    Icon icon;
    const workspace::PluginColours& colors;
    const float& cornerRadius;
    ColourRole role;
    bool tabStyle { false };
    bool active { false };
    bool hovered { false };
    bool pressed { false };
};

// =============================================================================
// Theme-Synced LED Switch / Pill Button
// =============================================================================
class ChannelSamplerEditor::LedToggle final : public juce::Component,
                                              public juce::SettableTooltipClient
{
public:
    LedToggle(const juce::String& labelText, const workspace::PluginColours& c,
              ColourRole activeRole, bool isHeaderPill = false)
        : text(labelText), colors(c), role(activeRole), headerPill(isHeaderPill)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setToggleState(bool shouldBeOn)
    {
        if (on != shouldBeOn)
        {
            on = shouldBeOn;
            repaint();
        }
    }

    bool getToggleState() const noexcept { return on; }

    void paint(juce::Graphics& g) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.42f;
        const bool hot = hovered && isEnabled();
        const juce::Colour litColour = resolveColourRole(colors, static_cast<int>(role));
        if (headerPill)
        {
            const auto dotBox = juce::Rectangle<float>(16.0f, 16.0f).withCentre({ getWidth() * 0.5f, 12.0f });
            if (on)
            {
                g.setColour(litColour.withAlpha(0.24f * alpha));
                g.fillEllipse(dotBox.expanded(2.5f));
            }
            g.setColour((on ? litColour.darker(colors.isLight ? 0.30f : 0.48f) : colors.canvas).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox);
            g.setColour(colors.borderStrong.withMultipliedAlpha(alpha));
            g.drawEllipse(dotBox, 1.4f);
            g.setColour((on ? litColour.brighter(colors.isLight ? 0.25f : 0.45f)
                            : (hot ? colors.textSec : colors.textMuted)).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox.reduced(4.0f));

            g.setColour((hot ? colors.ink : colors.textSec).withMultipliedAlpha(alpha));
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(text, 0, 22, getWidth(), 12, juce::Justification::centred);
            return;
        }

        const auto dot = juce::Rectangle<float>(13.0f, 13.0f).withCentre({ 8.5f, getHeight() * 0.5f });
        if (on)
        {
            g.setColour(litColour.withAlpha(0.20f * alpha));
            g.fillEllipse(dot.expanded(2.0f));
        }
        g.setColour((on ? litColour.darker(colors.isLight ? 0.35f : 0.65f) : colors.canvas).withMultipliedAlpha(alpha));
        g.fillEllipse(dot);
        g.setColour((on ? litColour.withAlpha(0.80f) : (hot ? colors.borderStrong : colors.border)).withMultipliedAlpha(alpha));
        g.drawEllipse(dot, 1.3f);

        g.setColour((on ? litColour : colors.textMuted).withMultipliedAlpha(alpha));
        g.fillEllipse(dot.reduced(4.0f));

        g.setColour((hot ? (colors.isLight ? colors.ink : colors.ink.brighter(0.1f)) : colors.ink).withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawFittedText(text, 21, 0, std::max(1, getWidth() - 22), getHeight(), juce::Justification::centredLeft, 1);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        hovered = true;
        repaint();
        if (onHover)
            onHover();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovered = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick)
            onRightClick();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || !isEnabled() || !getLocalBounds().contains(e.getPosition()))
            return;
        on = !on;
        repaint();
        if (onClick)
            onClick();
    }

    std::function<void()> onClick;
    std::function<void()> onHover;
    std::function<void()> onRightClick;

private:
    juce::String text;
    const workspace::PluginColours& colors;
    ColourRole role;
    bool headerPill { false };
    bool on { false };
    bool hovered { false };
};

// =============================================================================
// Theme-Synced Digital LCD Spinner (Drag / Wheel / Click-Step)
// =============================================================================
class ChannelSamplerEditor::LcdSpinner final : public juce::Component,
                                             public juce::SettableTooltipClient
{
public:
    LcdSpinner(int minVal, int maxVal, int initialVal,
               const workspace::PluginColours& c, const float& radiusRef,
               juce::String zeroText = {})
        : minV(minVal), maxV(maxVal), val(initialVal), colors(c), cornerRadius(radiusRef),
          zeroLabel(std::move(zeroText))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }

    void setRange(int minVal, int maxVal)
    {
        minV = minVal;
        maxV = std::max(minVal, maxVal);
        setValue(val, juce::dontSendNotification);
    }

    void setValue(int v, juce::NotificationType notify = juce::sendNotificationSync)
    {
        const int clamped = std::clamp(v, minV, maxV);
        if (val != clamped)
        {
            val = clamped;
            repaint();
            if (notify != juce::dontSendNotification && onChange)
                onChange(val, true);
        }
    }

    int getValue() const noexcept { return val; }
    juce::String formattedValue() const
    {
        if (formatter)
            return formatter(val);
        if (val == 0 && zeroLabel.isNotEmpty())
            return zeroLabel;
        return juce::String(val);
    }

    void setFormatter(std::function<juce::String(int)> fmt) { formatter = std::move(fmt); repaint(); }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        const float rad = std::clamp(cornerRadius * 0.58f, 2.0f, 5.0f);
        const juce::Colour bg = hovered
            ? (colors.isLight ? colors.lcdBg.darker(0.06f) : colors.lcdBg.brighter(0.10f))
            : colors.lcdBg;
        g.setColour(bg);
        g.fillRoundedRectangle(box, rad);
        g.setColour(colors.border);
        g.drawRoundedRectangle(box.reduced(0.5f), rad, 1.0f);

        g.setColour(colors.lcdText);
        g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        g.drawText(formattedValue(), getLocalBounds(), juce::Justification::centred);
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isMiddleButtonDown())
        {
            setValue(defaultVal);
            return;
        }
        dragStartY = e.y;
        dragStartVal = val;
        dragChanged = false;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int stepPx = e.mods.isCtrlDown() ? 14 : 6;
        const int delta = (dragStartY - e.y) / stepPx;
        const int next = std::clamp(dragStartVal + delta, minV, maxV);
        if (next != val)
        {
            val = next;
            dragChanged = true;
            repaint();
            if (onChange)
                onChange(val, false);
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragChanged && onChange)
            onChange(val, true);
        dragChanged = false;
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        const int dir = wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0);
        if (dir != 0)
            setValue(val + dir);
    }

    int defaultVal { 0 };
    std::function<void(int, bool commit)> onChange;

private:
    int minV {}, maxV {}, val {};
    const workspace::PluginColours& colors;
    const float& cornerRadius;
    juce::String zeroLabel;
    std::function<juce::String(int)> formatter;
    int dragStartY {}, dragStartVal {};
    bool dragChanged { false };
    bool hovered { false };
};

// =============================================================================
// Interactive Waveform Viewport + Peak Mipmap + Processing Pill + Scroll Strip
// =============================================================================
class ChannelSamplerEditor::WaveformView final : public juce::Component
{
public:
    WaveformView(const workspace::PluginColours& c, const float& radiusRef)
        : colors(c), cornerRadius(radiusRef)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setSampleData(std::shared_ptr<const Sample> sample, const SamplerSettings& settings,
                       const MixSettings& mixSettings, double projectBpm)
    {
        sampler = settings;
        mix = mixSettings;
        bpm = projectBpm;

        const Sample* newPtr = sample.get();
        const int newFrames = sample ? sample->audio.getNumSamples() : 0;
        const int newChannels = sample ? sample->audio.getNumChannels() : 0;
        const bool dataChanged = (newPtr != cachedPtr) || (newFrames != cachedFrames) || (newChannels != cachedChannels)
            || !displaySample;
        displaySample = std::move(sample);

        if (dataChanged)
        {
            cachedPtr = newPtr;
            cachedFrames = newFrames;
            cachedChannels = newChannels;
            rebuildPeakMipmap();
        }
        repaint();
    }

    void setProcessing(bool isProcessing)
    {
        if (processing != isProcessing)
        {
            processing = isProcessing;
            repaint();
        }
    }

    float offsetForX(int x) const noexcept
    {
        const float w = static_cast<float>(std::max(1, getWidth()));
        const float rel = std::clamp(static_cast<float>(x) / w, 0.0f, 0.999f);
        return std::clamp(viewStart + rel * (viewEnd - viewStart), 0.0f, 0.999f);
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds();
        const auto strip = bounds.withTop(bounds.getBottom() - 20);
        const auto waveArea = bounds.withTrimmedBottom(20);
        const float rad = std::clamp(cornerRadius * 0.83f, 2.0f, 7.0f);

        g.setColour(colors.canvas);
        g.fillRoundedRectangle(bounds.toFloat(), rad);

        // Beat grid
        g.setColour(colors.border.withAlpha(0.45f));
        for (int i = 1; i < 4; ++i)
        {
            const float gx = waveArea.getX() + waveArea.getWidth() * (static_cast<float>(i) / 4.0f);
            g.drawVerticalLine(static_cast<int>(gx), static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
        }

        // Zero-crossing axis
        const float midY = static_cast<float>(waveArea.getCentreY());
        g.setColour(colors.borderStrong.withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(midY), static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getRight()));

        // Start offset overlay
        if (sampler.startOffset > 0.001f)
        {
            const float norm = (sampler.startOffset - viewStart) / std::max(1.0e-4f, viewEnd - viewStart);
            const float offX = std::clamp(norm, 0.0f, 1.0f) * waveArea.getWidth();
            if (offX > 0.0f)
            {
                g.setColour(colors.warn.withAlpha(0.14f));
                g.fillRect(static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getY()), offX, static_cast<float>(waveArea.getHeight()));
            }
            g.setColour(colors.warn);
            g.drawVerticalLine(static_cast<int>(offX), static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
        }

        // Loop markers
        if (sampler.useLoopPoints)
        {
            const auto drawMarker = [&](float normPos, juce::Colour col)
            {
                const float rel = (normPos - viewStart) / std::max(1.0e-4f, viewEnd - viewStart);
                if (rel >= 0.0f && rel <= 1.0f)
                {
                    const int mx = static_cast<int>(rel * waveArea.getWidth());
                    g.setColour(col);
                    g.drawVerticalLine(mx, static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
                }
            };
            drawMarker(sampler.loopStart, colors.signal);
            drawMarker(sampler.loopEnd, colors.crit);
        }

        // Last audition click marker
        if (lastAuditionNorm >= 0.0f)
        {
            const float rel = (lastAuditionNorm - viewStart) / std::max(1.0e-4f, viewEnd - viewStart);
            if (rel >= 0.0f && rel <= 1.0f)
            {
                const int ax = static_cast<int>(rel * waveArea.getWidth());
                g.setColour(colors.audio.withAlpha(0.65f));
                g.drawVerticalLine(ax, static_cast<float>(waveArea.getY()), static_cast<float>(waveArea.getBottom()));
            }
        }

        // Fast O(width) Waveform Rendering via 4096-bin Mipmap (direct read when tightly zoomed)
        if (displaySample && cachedFrames > 0 && cachedChannels > 0)
        {
            const int startFrame = std::clamp(static_cast<int>(viewStart * cachedFrames), 0, std::max(0, cachedFrames - 1));
            const int endFrame = std::clamp(static_cast<int>(viewEnd * cachedFrames), startFrame + 1, cachedFrames);
            const int span = std::max(1, endFrame - startFrame);

            const int w = std::max(1, waveArea.getWidth());
            const float halfH = waveArea.getHeight() * 0.44f;
            const float gainScale = mix.muted ? 0.35f : std::clamp(mix.gain / 0.8f, 0.1f, 1.4f);
            const juce::Colour waveCol = mix.muted ? colors.textSec : colors.ink.interpolatedWith(colors.audio, 0.35f);
            const bool useMipmap = !peakMipmap.empty() && span > w * 2;
            const int numBins = static_cast<int>(peakMipmap.size());

            for (int px = 0; px < w; ++px)
            {
                float minVal = 1.0f;
                float maxVal = -1.0f;
                if (useMipmap)
                {
                    const double n0 = viewStart + (static_cast<double>(px) / w) * (viewEnd - viewStart);
                    const double n1 = viewStart + (static_cast<double>(px + 1) / w) * (viewEnd - viewStart);
                    const int b0 = std::clamp(static_cast<int>(n0 * numBins), 0, numBins - 1);
                    const int b1 = std::clamp(std::max(b0 + 1, static_cast<int>(std::ceil(n1 * numBins))), b0 + 1, numBins);
                    for (int b = b0; b < b1; ++b)
                    {
                        minVal = std::min(minVal, peakMipmap[static_cast<std::size_t>(b)].first);
                        maxVal = std::max(maxVal, peakMipmap[static_cast<std::size_t>(b)].second);
                    }
                }
                else
                {
                    const int f0 = startFrame + static_cast<int>((static_cast<double>(px) / w) * span);
                    const int f1 = std::min(endFrame, std::max(f0 + 1, startFrame + static_cast<int>((static_cast<double>(px + 1) / w) * span)));
                    const float* ch0 = displaySample->audio.getReadPointer(0);
                    const float* ch1 = cachedChannels > 1 ? displaySample->audio.getReadPointer(1) : nullptr;
                    for (int f = f0; f < f1; ++f)
                    {
                        const float s = ch1 != nullptr ? 0.5f * (ch0[f] + ch1[f]) : ch0[f];
                        minVal = std::min(minVal, s);
                        maxVal = std::max(maxVal, s);
                    }
                }

                const float yTop = midY - std::clamp(maxVal * gainScale, -1.0f, 1.0f) * halfH;
                const float yBot = midY - std::clamp(minVal * gainScale, -1.0f, 1.0f) * halfH;
                const int drawX = waveArea.getX() + px;
                g.setColour(waveCol.withAlpha(0.28f));
                g.drawVerticalLine(drawX, yTop, std::max(yTop + 1.0f, yBot));
                g.setColour(waveCol);
                g.fillRect(static_cast<float>(drawX), yTop, 1.0f, 1.2f);
                g.fillRect(static_cast<float>(drawX), std::max(yTop, yBot - 1.2f), 1.0f, 1.2f);
            }
        }
        else
        {
            g.setColour(colors.textSec);
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            g.drawText("Drop an audio file here or click the Folder icon to load a sample",
                       waveArea, juce::Justification::centred);
        }

        // Watermark
        g.setColour(colors.ink.withAlpha(colors.isLight ? 0.10f : 0.14f));
        g.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
        g.drawText("Sampler", waveArea.reduced(12, 6), juce::Justification::topRight);

        // Processing overlay pill
        if (processing)
        {
            const auto pill = juce::Rectangle<float>(164.0f, 28.0f).withCentre(waveArea.getCentre().toFloat());
            g.setColour(colors.surface.withAlpha(0.94f));
            g.fillRoundedRectangle(pill, 14.0f);
            g.setColour(colors.warn);
            g.drawRoundedRectangle(pill, 14.0f, 1.4f);
            g.setColour(colors.ink);
            g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
            g.drawText("Processing audio...", pill.toNearestInt(), juce::Justification::centred);
        }

        // Step badge (numeric step count + vector loop/snap square icon)
        badgeRect = juce::Rectangle<int>(waveArea.getRight() - 56, waveArea.getBottom() - 22, 48, 18);
        g.setColour(colors.surface.withAlpha(0.85f));
        g.fillRoundedRectangle(badgeRect.toFloat(), 3.5f);
        g.setColour(sampler.tempoSyncLoop ? colors.signal.withAlpha(0.75f) : colors.border);
        g.drawRoundedRectangle(badgeRect.toFloat(), 3.5f, 1.0f);

        const juce::Colour badgeFg = sampler.tempoSyncLoop ? colors.signal : colors.ink;
        g.setColour(badgeFg);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(juce::String(sampler.stepLength), badgeRect.withTrimmedRight(16), juce::Justification::centred);

        const auto sq = juce::Rectangle<float>(static_cast<float>(badgeRect.getRight() - 13),
                                               static_cast<float>(badgeRect.getCentreY() - 4), 8.0f, 8.0f);
        g.drawRoundedRectangle(sq, 1.4f, 1.3f);
        if (sampler.tempoSyncLoop)
            g.fillRect(sq.reduced(2.3f));

        // Overview / Telemetry footer strip with < > arrows
        g.setColour(colors.surface);
        g.fillRect(strip);
        g.setColour(colors.border);
        g.drawHorizontalLine(strip.getY(), static_cast<float>(strip.getX()), static_cast<float>(strip.getRight()));

        const auto leftArrow = strip.withWidth(18);
        const auto rightArrow = strip.withLeft(strip.getRight() - 18);
        const auto overviewTrack = strip.withTrimmedLeft(18).withTrimmedRight(18);
        g.setColour(colors.textSec.withAlpha(0.75f));
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("<", leftArrow, juce::Justification::centred);
        g.drawText(">", rightArrow, juce::Justification::centred);
        g.setColour(colors.border);
        g.drawVerticalLine(leftArrow.getRight(), static_cast<float>(strip.getY()), static_cast<float>(strip.getBottom()));
        g.drawVerticalLine(rightArrow.getX(), static_cast<float>(strip.getY()), static_cast<float>(strip.getBottom()));

        if (viewEnd - viewStart < 0.999f)
        {
            g.setColour(colors.warn.withAlpha(0.32f));
            const float zx = overviewTrack.getX() + viewStart * overviewTrack.getWidth();
            const float zw = std::max(8.0f, (viewEnd - viewStart) * overviewTrack.getWidth());
            g.fillRoundedRectangle(zx, static_cast<float>(overviewTrack.getY() + 2), zw, static_cast<float>(overviewTrack.getHeight() - 4), 2.0f);
        }

        juce::String telemetry = "No sample loaded";
        if (displaySample && cachedFrames > 0)
        {
            const double kHz = displaySample->sampleRate / 1000.0;
            telemetry = juce::String(kHz, 1) + " kHz  |  " + juce::String(displaySample->bitDepth)
                + "-bit PCM  |  Peak: " + juce::String(cachedPeakDb, 1) + " dBFS"
                + (sampler.tools.reverse ? "  |  REV" : "");
        }
        g.setColour(colors.textSec);
        g.setFont(juce::Font(juce::FontOptions(10.5f)));
        g.drawText(telemetry, overviewTrack.reduced(6, 0), juce::Justification::centred);

        g.setColour(colors.border);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), rad, 1.0f);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onContextMenu)
                onContextMenu(e.getScreenPosition());
            return;
        }
        if (badgeRect.contains(e.getPosition()))
        {
            if (onToggleTempoSync)
                onToggleTempoSync();
            return;
        }
        if (e.y < getHeight() - 20 && onAuditionAt)
        {
            const float off = offsetForX(e.x);
            lastAuditionNorm = off;
            repaint();
            onAuditionAt(off);
        }
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const float span = viewEnd - viewStart;
        const float factor = wheel.deltaY > 0.0f ? 0.78f : 1.28f;
        const float newSpan = std::clamp(span * factor, 0.02f, 1.0f);
        const float anchor = offsetForX(e.x);
        const float rel = (anchor - viewStart) / std::max(1.0e-4f, span);
        viewStart = std::clamp(anchor - rel * newSpan, 0.0f, 1.0f - newSpan);
        viewEnd = viewStart + newSpan;
        repaint();
    }

    std::function<void(float)> onAuditionAt;
    std::function<void()> onToggleTempoSync;
    std::function<void(juce::Point<int>)> onContextMenu;

private:
    void rebuildPeakMipmap()
    {
        peakMipmap.clear();
        cachedPeakDb = -96.0f;
        if (!displaySample || cachedFrames <= 0 || cachedChannels <= 0)
            return;

        cachedPeakDb = computeSamplePeakDb(*displaySample);

        constexpr int targetBins = 4096;
        const int bins = std::min(targetBins, cachedFrames);
        peakMipmap.resize(static_cast<std::size_t>(bins), { 0.0f, 0.0f });
        const float* ch0 = displaySample->audio.getReadPointer(0);
        const float* ch1 = cachedChannels > 1 ? displaySample->audio.getReadPointer(1) : nullptr;

        for (int b = 0; b < bins; ++b)
        {
            const int f0 = static_cast<int>((static_cast<double>(b) / bins) * cachedFrames);
            const int f1 = std::min(cachedFrames, std::max(f0 + 1, static_cast<int>((static_cast<double>(b + 1) / bins) * cachedFrames)));
            // Downsample stride inside very huge buffers so peak mipmap stays < 10 ms even on 48M samples
            const int stride = std::max(1, (f1 - f0) / 16);
            float mn = 1.0f, mx = -1.0f;
            for (int f = f0; f < f1; f += stride)
            {
                const float s = ch1 != nullptr ? 0.5f * (ch0[f] + ch1[f]) : ch0[f];
                mn = std::min(mn, s);
                mx = std::max(mx, s);
            }
            peakMipmap[static_cast<std::size_t>(b)] = { mn, mx };
        }
    }

    const workspace::PluginColours& colors;
    const float& cornerRadius;
    std::shared_ptr<const Sample> displaySample;
    const Sample* cachedPtr { nullptr };
    int cachedFrames { 0 };
    int cachedChannels { 0 };
    float cachedPeakDb { -96.0f };
    float lastAuditionNorm { -1.0f };
    std::vector<std::pair<float, float>> peakMipmap;
    SamplerSettings sampler;
    MixSettings mix;
    double bpm { 130.0 };
    float viewStart { 0.0f }, viewEnd { 1.0f };
    bool processing { false };
    juce::Rectangle<int> badgeRect;
};

// =============================================================================
// INS Tab Live DAHDSR Envelope Preview Plot
// =============================================================================
class ChannelSamplerEditor::EnvelopePlot final : public juce::Component
{
public:
    EnvelopePlot(const workspace::PluginColours& c, const float& radiusRef)
        : colors(c), cornerRadius(radiusRef)
    {
    }

    void setEnvelope(const DahdsrEnvelope& e) { env = e; repaint(); }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        const float rad = std::clamp(cornerRadius * 0.83f, 2.0f, 7.0f);
        g.setColour(colors.canvas);
        g.fillRoundedRectangle(box, rad);
        g.setColour(colors.border);
        g.drawRoundedRectangle(box.reduced(0.5f), rad, 1.0f);

        const float w = box.getWidth() - 18.0f;
        const float h = box.getHeight() - 16.0f;
        const float x0 = box.getX() + 9.0f;
        const float y0 = box.getBottom() - 8.0f;

        const double totalMs = std::max(100.0, static_cast<double>(env.delayMs + env.attackMs + env.holdMs + env.decayMs + env.releaseMs + 150.0));
        const auto xAt = [&](double ms) { return x0 + static_cast<float>(ms / totalMs) * w; };
        const auto yAt = [&](float lvl) { return y0 - std::clamp(lvl, 0.0f, 1.0f) * h; };

        double t = 0.0;
        juce::Path p;
        p.startNewSubPath(x0, y0);
        t += env.delayMs;
        const float xDel = xAt(t);
        p.lineTo(xDel, y0);
        t += env.attackMs;
        const float xAtt = xAt(t);
        p.lineTo(xAtt, yAt(1.0f));
        t += env.holdMs;
        const float xHold = xAt(t);
        p.lineTo(xHold, yAt(1.0f));
        t += env.decayMs;
        const float xDec = xAt(t);
        const float ySus = yAt(env.sustain);
        p.lineTo(xDec, ySus);
        t += 120.0;
        const float xSus = xAt(t);
        p.lineTo(xSus, ySus);
        t += env.releaseMs;
        const float xRel = xAt(t);
        p.lineTo(xRel, y0);

        juce::Path fill = p;
        fill.lineTo(x0, y0);
        fill.closeSubPath();
        const juce::Colour lineCol = env.enabled ? colors.signal : colors.textSec;
        g.setColour(lineCol.withAlpha(0.12f));
        g.fillPath(fill);

        g.setColour(lineCol);
        g.strokePath(p, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        for (const auto pt : std::initializer_list<juce::Point<float>> {
                 { xDel, y0 }, { xAtt, yAt(1.0f) }, { xHold, yAt(1.0f) }, { xDec, ySus }, { xSus, ySus }, { xRel, y0 } })
            g.fillEllipse(pt.x - 2.4f, pt.y - 2.4f, 4.8f, 4.8f);
    }

private:
    const workspace::PluginColours& colors;
    const float& cornerRadius;
    DahdsrEnvelope env;
};

// =============================================================================
// ChannelSamplerEditor
// =============================================================================
ChannelSamplerEditor::ChannelSamplerEditor(int chId, const juce::String& chName, const juce::File& file,
                                           std::shared_ptr<const Sample> raw, std::shared_ptr<const Sample> cached,
                                           const MixSettings& chMix, int dest, int busCount,
                                           double projectBpm, const SamplerSettings& settings)
    : channelId(chId), channelName(chName), sampleFile(file), rawSample(std::move(raw)),
      cachedSample(std::move(cached)), mix(chMix), destination(dest),
      totalBuses(std::max(1, busCount)), bpm(projectBpm), model(settings)
{
    samplerLook = std::make_unique<SamplerLookAndFeel>();
    setLookAndFeel(samplerLook.get());

    // Header Vector Icon Tabs
    const std::array<std::pair<IconButton::Icon, const char*>, 3> tabDefs {{
        { IconButton::Icon::tabSmp, "Sample Settings (SMP)" },
        { IconButton::Icon::tabIns, "Envelope & Instrument Articulation (INS)" },
        { IconButton::Icon::tabMisc, "Miscellaneous / Choke & Polyphony (MISC)" }
    }};
    for (int i = 0; i < 3; ++i)
    {
        auto btn = std::make_unique<IconButton>(tabDefs[static_cast<std::size_t>(i)].first, colors, cornerRadius,
                                                ColourRole::signal, true);
        btn->setTooltip(tabDefs[static_cast<std::size_t>(i)].second);
        btn->onClick = [this, i] { setTab(static_cast<Tab>(i)); };
        addAndMakeVisible(*btn);
        tabButtons[static_cast<std::size_t>(i)] = std::move(btn);
    }

    onLed = std::make_unique<LedToggle>("ON", colors, ColourRole::signal, true);
    onLed->setTooltip("Enable / Mute Channel");
    onLed->onClick = [this]
    {
        mix.muted = !onLed->getToggleState();
        showReadout("CHANNEL", mix.muted ? "MUTED" : "ON");
        emitEdit(true);
    };
    onLed->onRightClick = [this]
    {
        const AutomationTarget target { AutomationDomain::channel, channelId, -1, AutomationParam::chMute, -1,
                                        channelName + ": Mute" };
        showTargetAutomationMenu(*this, *onLed, target, onCreateAutomationClip,
                                 onLinkToAutomationClip, listAutomationClips);
    };
    addAndMakeVisible(*onLed);

    configureKnob(panKnob, -1.0, 1.0, 0.01, 0.0, "Channel Pan (middle/double-click to center)", [this]
    {
        mix.pan = static_cast<float>(panKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::signal, [](double v)
    {
        const int pct = static_cast<int>(std::llround(std::abs(v) * 100.0));
        if (pct == 0) return juce::String("CENTER");
        return juce::String(pct) + (v < 0.0 ? "% L" : "% R");
    });
    panKnob.getProperties().set(bipolarProp, true);

    configureKnob(volKnob, 0.0, 1.25, 0.01, 0.8, "Channel Volume (default 80%)", [this]
    {
        mix.gain = static_cast<float>(volKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });

    configureKnob(pitchKnob, -1.0, 1.0, 0.005, 0.0, "Channel Pitch Bend (+/- RANGE semitones, live)", [this]
    {
        model.pitchKnob = static_cast<float>(pitchKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::audio, [this](double v)
    {
        const double st = v * static_cast<double>(std::clamp(model.pitchRangeSemitones, 1, 48));
        return (st > 0.0 ? "+" : "") + juce::String(st, 2) + " st";
    });
    pitchKnob.getProperties().set(bipolarProp, true);

    rangeSpinner = std::make_unique<LcdSpinner>(1, 48, model.pitchRangeSemitones, colors, cornerRadius);
    rangeSpinner->defaultVal = 2;
    rangeSpinner->setTooltip("Pitch Bend Range (1 to 48 semitones)");
    rangeSpinner->onChange = [this](int val, bool commit)
    {
        model.pitchRangeSemitones = val;
        showReadout("PITCH RANGE", juce::String(val) + " st");
        emitEdit(commit);
    };
    addAndMakeVisible(*rangeSpinner);

    trackSpinner = std::make_unique<LcdSpinner>(0, std::max(0, totalBuses - 1), destination, colors, cornerRadius, "--");
    trackSpinner->defaultVal = 0;
    trackSpinner->setTooltip("Mixer Insert Destination (-- = Master)");
    trackSpinner->onChange = [this](int val, bool commit)
    {
        destination = val;
        showReadout("TRACK", val == 0 ? "Master" : "Insert " + juce::String(val));
        emitEdit(commit);
    };
    addAndMakeVisible(*trackSpinner);

    initLabel(panLbl, "PAN", false, juce::Justification::centred, 8.5f);
    initLabel(volLbl, "VOL", false, juce::Justification::centred, 8.5f);
    initLabel(pitchLbl, "PITCH", false, juce::Justification::centred, 8.5f);
    initLabel(rangeLbl, "RANGE", false, juce::Justification::centred, 7.5f);
    initLabel(trackLbl, "TRACK", false, juce::Justification::centred, 8.5f);
    for (auto* l : { &panLbl, &volLbl, &pitchLbl, &rangeLbl, &trackLbl })
        addAndMakeVisible(*l);

    // =========================================================================
    // SMP Page
    // =========================================================================
    addAndMakeVisible(smpPage);

    initLabel(fileTitle, "FILE", false, juce::Justification::centredLeft, 10.5f);
    initLabel(fileNameLbl, "", true, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(fileTitle);
    smpPage.addAndMakeVisible(fileNameLbl);

    browseBtn = std::make_unique<IconButton>(IconButton::Icon::folder, colors, cornerRadius, ColourRole::warn);
    locateBtn = std::make_unique<IconButton>(IconButton::Icon::search, colors, cornerRadius, ColourRole::signal);
    unloadBtn = std::make_unique<IconButton>(IconButton::Icon::closeX, colors, cornerRadius, ColourRole::crit);
    browseBtn->setTooltip("Load audio sample...");
    locateBtn->setTooltip("Locate sample in Browser");
    unloadBtn->setTooltip("Unload sample");
    smpPage.addAndMakeVisible(*browseBtn);
    smpPage.addAndMakeVisible(*locateBtn);
    smpPage.addAndMakeVisible(*unloadBtn);

    browseBtn->onClick = [this]
    {
        if (fileChooser != nullptr)
            return;
        fileChooser = std::make_unique<juce::FileChooser>("Choose sample",
            sampleFile.existsAsFile() ? sampleFile.getParentDirectory() : juce::File(), "*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff");
        fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)](const juce::FileChooser& dialog)
            {
                if (!safe)
                    return;
                const auto f = dialog.getResult();
                safe->fileChooser.reset();
                if (f.existsAsFile() && safe->onLoadFile)
                    safe->onLoadFile(f);
            });
    };
    locateBtn->onClick = [this] { if (onLocateInBrowser && sampleFile != juce::File()) onLocateInBrowser(sampleFile); };
    unloadBtn->onClick = [this] { if (onUnloadSample) onUnloadSample(); };

    // Content
    initLabel(contentTitle, "Content", true, juce::Justification::centredLeft, 11.5f);
    initLabel(declickLbl, "Declicking mode", true, juce::Justification::centredLeft, 11.0f);
    smpPage.addAndMakeVisible(contentTitle);
    smpPage.addAndMakeVisible(declickLbl);

    keepOnDiskLed = std::make_unique<LedToggle>("Keep on disk", colors, ColourRole::crit);
    loadRegionsLed = std::make_unique<LedToggle>("Load regions", colors, ColourRole::crit);
    resampleLed = std::make_unique<LedToggle>("Resample", colors, ColourRole::crit);
    loadSlicesLed = std::make_unique<LedToggle>("Load slice markers", colors, ColourRole::crit);
    keepOnDiskLed->onClick = [this]
    {
        model.keepOnDisk = keepOnDiskLed->getToggleState();
        showReadout("KEEP ON DISK", model.keepOnDisk ? "ON (FX bypassed)" : "OFF");
        refreshUiFromModel();
        emitEdit(true);
    };
    loadRegionsLed->onClick = [this] { model.loadRegions = loadRegionsLed->getToggleState(); emitEdit(true); };
    resampleLed->onClick = [this]
    {
        model.autoResample = resampleLed->getToggleState();
        showReadout("AUTO RESAMPLE", model.autoResample ? "ON" : "OFF");
        emitEdit(true);
    };
    loadSlicesLed->onClick = [this] { model.loadSliceMarkers = loadSlicesLed->getToggleState(); emitEdit(true); };
    for (auto* l : { keepOnDiskLed.get(), loadRegionsLed.get(), resampleLed.get(), loadSlicesLed.get() })
        smpPage.addAndMakeVisible(*l);

    declickBox.addItem("Out only (no bleeding)", 1);
    declickBox.addItem("Transient (no bleeding)", 2);
    declickBox.addItem("Transient (bleeding)", 3);
    declickBox.addItem("Generic (bleeding)", 4);
    declickBox.addItem("Smooth (bleeding)", 5);
    declickBox.addItem("Crossfade (bleeding)", 6);
    declickBox.onChange = [this]
    {
        if (syncing) return;
        model.declickMode = static_cast<DeclickMode>(std::max(0, declickBox.getSelectedId() - 1));
        showReadout("DECLICK", declickBox.getText());
        emitEdit(true);
    };
    smpPage.addAndMakeVisible(declickBox);

    // Playback
    initLabel(playbackTitle, "Playback", true, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(playbackTitle);
    configureKnob(startOffsetKnob, 0.0, 1.0, 0.005, 0.0, "Real-time Start Offset (automatable)", [this]
    {
        model.startOffset = static_cast<float>(startOffsetKnob.getValue());
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);
        emitEdit(!dragging);
    }, ColourRole::warn, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });

    configureKnob(loopStartKnob, 0.0, 1.0, 0.005, 0.0, "Loop Start Marker", [this]
    {
        model.loopStart = static_cast<float>(std::min(loopStartKnob.getValue(), static_cast<double>(model.loopEnd) - 0.01));
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);
        emitEdit(!dragging);
    }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });

    configureKnob(loopEndKnob, 0.0, 1.0, 0.005, 1.0, "Loop End Marker", [this]
    {
        model.loopEnd = static_cast<float>(std::max(loopEndKnob.getValue(), static_cast<double>(model.loopStart) + 0.01));
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);
        emitEdit(!dragging);
    }, ColourRole::crit, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });

    useLoopLed = std::make_unique<LedToggle>("Use loop points", colors, ColourRole::crit);
    pingPongLed = std::make_unique<LedToggle>("Ping pong loop", colors, ColourRole::crit);
    useLoopLed->onClick = [this]
    {
        model.useLoopPoints = useLoopLed->getToggleState();
        showReadout("LOOP", model.useLoopPoints ? "ON" : "OFF");
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);
        emitEdit(true);
    };
    pingPongLed->onClick = [this]
    {
        model.pingPongLoop = pingPongLed->getToggleState();
        showReadout("PING PONG", model.pingPongLoop ? "ON" : "OFF");
        emitEdit(true);
    };
    initLabel(startOffsetLbl, "START OFFSET", false, juce::Justification::centred, 8.0f);
    initLabel(loopStartLbl, "START", false, juce::Justification::centred, 8.0f);
    initLabel(loopEndLbl, "END", false, juce::Justification::centred, 8.0f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &startOffsetKnob, &loopStartKnob, &loopEndKnob, useLoopLed.get(), pingPongLed.get(),
             &startOffsetLbl, &loopStartLbl, &loopEndLbl })
        smpPage.addAndMakeVisible(*c);

    // Time Stretching
    initLabel(stretchTitle, "Time stretching", true, juce::Justification::centredLeft, 11.5f);
    initLabel(stretchModeLbl, "Mode", true, juce::Justification::centredLeft, 11.0f);
    smpPage.addAndMakeVisible(stretchTitle);
    smpPage.addAndMakeVisible(stretchModeLbl);

    configureKnob(tsPitchKnob, -1200.0, 1200.0, 10.0, 0.0, "Time-Stretch Pitch (cents)", [this]
    {
        model.stretchPitchCents = static_cast<float>(tsPitchKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::audio, [](double v) { return (v > 0.0 ? "+" : "") + juce::String(static_cast<int>(std::llround(v))) + " cents"; });
    tsPitchKnob.getProperties().set(bipolarProp, true);

    configureKnob(tsMulKnob, 0.25, 4.0, 0.01, 1.0, "Time Multiplier (25% - 400%)", [this]
    {
        model.stretchMul = static_cast<float>(tsMulKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });

    configureKnob(tsTimeKnob, 0.0, 32.0, 0.25, 0.0, "Tempo-locked Duration (beats). Right-click for presets.", [this]
    {
        model.stretchTimeBeats = tsTimeKnob.getValue();
        emitEdit(!dragging);
    }, ColourRole::warn, [](double v) { return v <= 0.0 ? juce::String("None") : juce::String(v, 2) + " beats"; });

    struct TimeRightClick final : juce::MouseListener
    {
        std::function<void()> onPopup;
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onPopup) onPopup(); }
    };
    auto* timeMenuListener = new TimeRightClick();
    timeMenuListener->onPopup = [this] { showTimeMenu(tsTimeKnob); };
    tsTimeKnob.addMouseListener(timeMenuListener, false);
    tsTimeKnob.getProperties().set("rightClickHook", juce::var(reinterpret_cast<juce::int64>(timeMenuListener)));

    configureKnob(formantKnob, -1.0, 1.0, 0.01, 0.0, "Formant Shift (Stretch Pro)", [this]
    {
        model.formantShift = static_cast<float>(formantKnob.getValue());
        emitEdit(!dragging);
    }, ColourRole::warn, [](double v) { return (v > 0.0 ? "+" : "") + juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });
    formantKnob.getProperties().set(bipolarProp, true);

    stretchModeBox.addItem("Resample", 1);
    stretchModeBox.addItem("Stretch", 2);
    stretchModeBox.addItem("Stretch Pro", 3);
    stretchModeBox.addItem("e3 generic", 4);
    stretchModeBox.addItem("e3 mono", 5);
    stretchModeBox.addItem("Slice stretch", 6);
    stretchModeBox.addItem("Slice map", 7);
    stretchModeBox.onChange = [this]
    {
        if (syncing) return;
        model.stretchMode = static_cast<StretchMode>(std::max(0, stretchModeBox.getSelectedId() - 1));
        showReadout("STRETCH MODE", stretchModeBox.getText());
        refreshUiFromModel();
        emitEdit(true);
    };
    initLabel(tsPitchLbl, "PITCH", false, juce::Justification::centred, 8.0f);
    initLabel(tsMulLbl, "MUL", false, juce::Justification::centred, 8.0f);
    initLabel(tsTimeLbl, "TIME", false, juce::Justification::centred, 8.0f);
    initLabel(formantLbl, "FORMANT", false, juce::Justification::centred, 7.5f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &tsPitchKnob, &tsMulKnob, &tsTimeKnob, &formantKnob, &stretchModeBox,
             &tsPitchLbl, &tsMulLbl, &tsTimeLbl, &formantLbl })
        smpPage.addAndMakeVisible(*c);

    // Precomputed Effects Vector Sub-Tabs
    initLabel(preTitle, "Precomputed effects", true, juce::Justification::centredLeft, 11.5f);
    smpPage.addAndMakeVisible(preTitle);
    wrenchTabBtn = std::make_unique<IconButton>(IconButton::Icon::wrench, colors, cornerRadius, ColourRole::warn);
    valveTabBtn = std::make_unique<IconButton>(IconButton::Icon::valve, colors, cornerRadius, ColourRole::warn);
    wrenchTabBtn->setTooltip("Precomputed Tools (Normalize, Reverse, Fades, Trim)");
    valveTabBtn->setTooltip("Legacy Valve Effects (Boost, EQ, RM, Filter, Reverb, Pogo)");
    wrenchTabBtn->onClick = [this] { setPrecomputedPage(PrecomputedPage::tools); };
    valveTabBtn->onClick = [this] { setPrecomputedPage(PrecomputedPage::valve); };
    smpPage.addAndMakeVisible(*wrenchTabBtn);
    smpPage.addAndMakeVisible(*valveTabBtn);

    smpPage.addAndMakeVisible(preToolsGroup);
    smpPage.addChildComponent(preValveGroup);

    dcOffsetLed = std::make_unique<LedToggle>("Remove DC offset", colors, ColourRole::signal);
    revPolarityLed = std::make_unique<LedToggle>("Reverse polarity", colors, ColourRole::signal);
    normalizeLed = std::make_unique<LedToggle>("Normalize", colors, ColourRole::signal);
    fadeStereoLed = std::make_unique<LedToggle>("Fade stereo", colors, ColourRole::signal);
    reverseLed = std::make_unique<LedToggle>("Reverse", colors, ColourRole::signal);
    swapStereoLed = std::make_unique<LedToggle>("Swap stereo", colors, ColourRole::signal);

    dcOffsetLed->onClick = [this] { model.tools.removeDcOffset = dcOffsetLed->getToggleState(); showReadout("DC OFFSET", model.tools.removeDcOffset ? "REMOVED" : "OFF"); emitEdit(true); };
    revPolarityLed->onClick = [this] { model.tools.reversePolarity = revPolarityLed->getToggleState(); showReadout("POLARITY", model.tools.reversePolarity ? "INVERTED" : "NORMAL"); emitEdit(true); };
    normalizeLed->onClick = [this] { model.tools.normalize = normalizeLed->getToggleState(); showReadout("NORMALIZE", model.tools.normalize ? "ON" : "OFF"); emitEdit(true); };
    fadeStereoLed->onClick = [this] { model.tools.fadeStereo = fadeStereoLed->getToggleState(); showReadout("FADE STEREO", model.tools.fadeStereo ? "ON" : "OFF"); emitEdit(true); };
    reverseLed->onClick = [this] { model.tools.reverse = reverseLed->getToggleState(); showReadout("REVERSE", model.tools.reverse ? "ON" : "OFF"); emitEdit(true); };
    swapStereoLed->onClick = [this] { model.tools.swapStereo = swapStereoLed->getToggleState(); showReadout("SWAP STEREO", model.tools.swapStereo ? "ON" : "OFF"); emitEdit(true); };
    for (auto* l : { dcOffsetLed.get(), revPolarityLed.get(), normalizeLed.get(), fadeStereoLed.get(), reverseLed.get(), swapStereoLed.get() })
        preToolsGroup.addAndMakeVisible(*l);

    configureKnob(smpStartKnob, 0.0, 0.95, 0.005, 0.0, "Precomputed Sample Start Trim", [this]
    {
        model.tools.smpStart = static_cast<float>(std::min(smpStartKnob.getValue(), static_cast<double>(model.tools.smpLength) - 0.01));
        emitEdit(!dragging);
    }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });
    configureKnob(smpLengthKnob, 0.05, 1.0, 0.005, 1.0, "Precomputed Sample Length Trim", [this]
    {
        model.tools.smpLength = static_cast<float>(std::max(smpLengthKnob.getValue(), static_cast<double>(model.tools.smpStart) + 0.01));
        emitEdit(!dragging);
    }, ColourRole::warn, [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; });
    configureKnob(fadeInKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Fade In", [this] { model.tools.fadeIn = static_cast<float>(fadeInKnob.getValue()); emitEdit(!dragging); });
    configureKnob(fadeOutKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Fade Out", [this] { model.tools.fadeOut = static_cast<float>(fadeOutKnob.getValue()); emitEdit(!dragging); });
    configureKnob(crossfadeKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Loop Crossfade", [this] { model.tools.crossfade = static_cast<float>(crossfadeKnob.getValue()); emitEdit(!dragging); });
    configureKnob(trimKnob, 0.0, 1.0, 0.01, 0.0, "Trailing Silence Gate Threshold", [this] { model.tools.trimThreshold = static_cast<float>(trimKnob.getValue()); emitEdit(!dragging); });

    initLabel(smpStartLbl, "SMP START", false, juce::Justification::centred, 7.5f);
    initLabel(smpLengthLbl, "LENGTH", false, juce::Justification::centred, 7.5f);
    initLabel(fadeInLbl, "IN", false, juce::Justification::centred, 7.5f);
    initLabel(fadeOutLbl, "OUT", false, juce::Justification::centred, 7.5f);
    initLabel(crossfadeLbl, "CROSSFADE", false, juce::Justification::centred, 7.5f);
    initLabel(trimLbl, "TRIM", false, juce::Justification::centred, 7.5f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &smpStartKnob, &smpLengthKnob, &fadeInKnob, &fadeOutKnob, &crossfadeKnob, &trimKnob,
             &smpStartLbl, &smpLengthLbl, &fadeInLbl, &fadeOutLbl, &crossfadeLbl, &trimLbl })
        preToolsGroup.addAndMakeVisible(*c);

    // Valve sub-page
    configureKnob(boostKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Boost", [this] { model.valve.boost = static_cast<float>(boostKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn);
    configureKnob(eqKnob, -1.0, 1.0, 0.01, 0.0, "Precomputed Tilt EQ", [this] { model.valve.eqTilt = static_cast<float>(eqKnob.getValue()); emitEdit(!dragging); }, ColourRole::audio);
    eqKnob.getProperties().set(bipolarProp, true);
    configureKnob(rmMixKnob, 0.0, 1.0, 0.01, 0.0, "Ring Modulator Mix", [this] { model.valve.rmMix = static_cast<float>(rmMixKnob.getValue()); emitEdit(!dragging); });
    configureKnob(rmFreqKnob, 0.0, 1.0, 0.01, 0.25, "Ring Modulator Frequency", [this] { model.valve.rmFreq = static_cast<float>(rmFreqKnob.getValue()); emitEdit(!dragging); });
    configureKnob(cutKnob, 0.0, 1.0, 0.01, 1.0, "Precomputed Low-Pass Cutoff", [this] { model.valve.cut = static_cast<float>(cutKnob.getValue()); emitEdit(!dragging); });
    configureKnob(resKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Filter Resonance", [this] { model.valve.res = static_cast<float>(resKnob.getValue()); emitEdit(!dragging); });
    configureKnob(reverbKnob, 0.0, 1.0, 0.01, 0.0, "Precomputed Reverb Mix", [this] { model.valve.reverbMix = static_cast<float>(reverbKnob.getValue()); emitEdit(!dragging); });
    configureKnob(delayKnob, -1.0, 1.0, 0.01, 0.0, "Haas Stereo Delay (+/-20ms)", [this] { model.valve.stereoDelay = static_cast<float>(delayKnob.getValue()); emitEdit(!dragging); }, ColourRole::audio);
    delayKnob.getProperties().set(bipolarProp, true);
    configureKnob(pogoKnob, -1.0, 1.0, 0.01, 0.0, "Pogo Pitch-Drop Envelope", [this] { model.valve.pogo = static_cast<float>(pogoKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn);
    pogoKnob.getProperties().set(bipolarProp, true);
    clipLed = std::make_unique<LedToggle>("CLIP", colors, ColourRole::warn);
    reverbHallLed = std::make_unique<LedToggle>("HALL", colors, ColourRole::warn);
    clipLed->onClick = [this] { model.valve.clip = clipLed->getToggleState(); emitEdit(true); };
    reverbHallLed->onClick = [this] { model.valve.reverbHall = reverbHallLed->getToggleState(); emitEdit(true); };
    initLabel(boostLbl, "BOOST", false, juce::Justification::centred, 7.5f);
    initLabel(eqLbl, "EQ", false, juce::Justification::centred, 7.5f);
    initLabel(rmMixLbl, "RM MIX", false, juce::Justification::centred, 7.5f);
    initLabel(rmFreqLbl, "RM FRQ", false, juce::Justification::centred, 7.5f);
    initLabel(cutLbl, "CUT", false, juce::Justification::centred, 7.5f);
    initLabel(resLbl, "RES", false, juce::Justification::centred, 7.5f);
    initLabel(reverbLbl, "REVERB", false, juce::Justification::centred, 7.5f);
    initLabel(delayLbl, "ST DEL", false, juce::Justification::centred, 7.5f);
    initLabel(pogoLbl, "POGO", false, juce::Justification::centred, 7.5f);
    for (auto* c : std::initializer_list<juce::Component*> {
             &boostKnob, &eqKnob, &rmMixKnob, &rmFreqKnob, &cutKnob, &resKnob, &reverbKnob, &delayKnob, &pogoKnob,
             clipLed.get(), reverbHallLed.get(),
             &boostLbl, &eqLbl, &rmMixLbl, &rmFreqLbl, &cutLbl, &resLbl, &reverbLbl, &delayLbl, &pogoLbl })
        preValveGroup.addAndMakeVisible(*c);

    // Waveform View + Stop Audition button
    waveformView = std::make_unique<WaveformView>(colors, cornerRadius);
    waveformView->onAuditionAt = [this](float offset)
    {
        showReadout("AUDITION", juce::String(static_cast<int>(std::llround(offset * 100.0f))) + "%");
        if (onAuditionAt) onAuditionAt(offset);
    };
    waveformView->onToggleTempoSync = [this] { model.tempoSyncLoop = !model.tempoSyncLoop; refreshUiFromModel(); emitEdit(true); };
    waveformView->onContextMenu = [this](juce::Point<int> screenPos)
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Reset precomputed effects");
        menu.addItem(2, "Detect step length from BPM");
        menu.addItem(3, "Locate in Browser", sampleFile != juce::File());
        if (onOpenInExternalEditor)
            menu.addItem(5, "Open in audio editor", sampleFile.existsAsFile());
        menu.addItem(4, "Stop audition");
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)](int choice)
            {
                if (!safe) return;
                if (choice == 1)
                {
                    safe->model.tools = {};
                    safe->model.valve = {};
                    safe->refreshUiFromModel();
                    safe->emitEdit(true);
                }
                else if (choice == 2 && safe->rawSample)
                {
                    safe->model.stepLength = detectStepLength(*safe->rawSample, safe->bpm);
                    safe->refreshUiFromModel();
                    safe->emitEdit(true);
                }
                else if (choice == 3 && safe->onLocateInBrowser && safe->sampleFile != juce::File())
                {
                    safe->onLocateInBrowser(safe->sampleFile);
                }
                else if (choice == 4 && safe->onStopAudition)
                {
                    safe->onStopAudition();
                }
                else if (choice == 5 && safe->onOpenInExternalEditor && safe->sampleFile.existsAsFile())
                {
                    safe->onOpenInExternalEditor(safe->sampleFile);
                }
            });
    };
    smpPage.addAndMakeVisible(*waveformView);

    stopAuditionBtn = std::make_unique<IconButton>(IconButton::Icon::stopSquare, colors, cornerRadius, ColourRole::crit);
    stopAuditionBtn->setTooltip("Stop Waveform Audition");
    stopAuditionBtn->onClick = [this]
    {
        if (onStopAudition) onStopAudition();
        showReadout("AUDITION", "STOPPED");
    };
    smpPage.addAndMakeVisible(*stopAuditionBtn);

    // =========================================================================
    // INS Page
    // =========================================================================
    addChildComponent(insPage);
    const std::array<const char*, 5> insNames { "Pan", "Vol", "Mod X", "Mod Y", "Pitch" };
    for (int i = 0; i < 5; ++i)
    {
        auto& btn = insTargetBtns[static_cast<std::size_t>(i)];
        btn.setButtonText(insNames[static_cast<std::size_t>(i)]);
        btn.setClickingTogglesState(false);
        btn.onClick = [this, i] { insTarget = i; refreshUiFromModel(); };
        insPage.addAndMakeVisible(btn);
    }
    envPlot = std::make_unique<EnvelopePlot>(colors, cornerRadius);
    insPage.addAndMakeVisible(*envPlot);

    const auto currentArt = [this]() -> SamplerArticulator&
    {
        switch (insTarget)
        {
            case 0: return model.instrument.pan;
            case 1: return model.instrument.volume;
            case 2: return model.instrument.modX;
            case 3: return model.instrument.modY;
            default: return model.instrument.pitch;
        }
    };

    envEnableLed = std::make_unique<LedToggle>("Envelope", colors, ColourRole::signal);
    envEnableLed->onClick = [this, currentArt] { currentArt().env.enabled = envEnableLed->getToggleState(); envPlot->setEnvelope(currentArt().env); emitEdit(true); };
    lfoEnableLed = std::make_unique<LedToggle>("LFO", colors, ColourRole::warn);
    lfoEnableLed->onClick = [this, currentArt] { currentArt().lfo.enabled = lfoEnableLed->getToggleState(); emitEdit(true); };
    lfoTempoLed = std::make_unique<LedToggle>("Tempo sync", colors, ColourRole::warn);
    lfoTempoLed->onClick = [this, currentArt] { currentArt().lfo.tempoSync = lfoTempoLed->getToggleState(); emitEdit(true); };
    filterEnableLed = std::make_unique<LedToggle>("Enable Filter", colors, ColourRole::signal);
    filterEnableLed->onClick = [this] { model.instrument.filterEnabled = filterEnableLed->getToggleState(); emitEdit(true); };
    for (auto* l : { envEnableLed.get(), lfoEnableLed.get(), lfoTempoLed.get(), filterEnableLed.get() })
        insPage.addAndMakeVisible(*l);

    configureKnob(envDelKnob, 0.0, 2000.0, 1.0, 0.0, "Delay (ms)", [this, currentArt] { currentArt().env.delayMs = static_cast<float>(envDelKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });
    configureKnob(envAttKnob, 0.0, 2000.0, 1.0, 0.0, "Attack (ms)", [this, currentArt] { currentArt().env.attackMs = static_cast<float>(envAttKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });
    configureKnob(envHoldKnob, 0.0, 2000.0, 1.0, 0.0, "Hold (ms)", [this, currentArt] { currentArt().env.holdMs = static_cast<float>(envHoldKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });
    configureKnob(envDecKnob, 0.0, 4000.0, 1.0, 200.0, "Decay (ms)", [this, currentArt] { currentArt().env.decayMs = static_cast<float>(envDecKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });
    configureKnob(envSusKnob, 0.0, 1.0, 0.01, 1.0, "Sustain Level", [this, currentArt] { currentArt().env.sustain = static_cast<float>(envSusKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); });
    configureKnob(envRelKnob, 0.0, 4000.0, 1.0, 20.0, "Release (ms)", [this, currentArt] { currentArt().env.releaseMs = static_cast<float>(envRelKnob.getValue()); envPlot->setEnvelope(currentArt().env); emitEdit(!dragging); }, ColourRole::signal, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });
    configureKnob(envAmtKnob, -1.0, 1.0, 0.01, 0.0, "Envelope Amount", [this, currentArt] { currentArt().env.amount = static_cast<float>(envAmtKnob.getValue()); emitEdit(!dragging); }, ColourRole::signal);
    envAmtKnob.getProperties().set(bipolarProp, true);

    configureKnob(lfoSpdKnob, 0.1, 30.0, 0.1, 4.0, "LFO Speed (Hz)", [this, currentArt] { currentArt().lfo.speedHz = static_cast<float>(lfoSpdKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn, [](double v) { return juce::String(v, 1) + " Hz"; });
    configureKnob(lfoAmtKnob, -1.0, 1.0, 0.01, 0.0, "LFO Amount", [this, currentArt] { currentArt().lfo.amount = static_cast<float>(lfoAmtKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn);
    lfoAmtKnob.getProperties().set(bipolarProp, true);
    configureKnob(lfoAttKnob, 0.0, 2000.0, 1.0, 0.0, "LFO Attack (ms)", [this, currentArt] { currentArt().lfo.attackMs = static_cast<float>(lfoAttKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });

    initLabel(envDelLbl, "DEL", false, juce::Justification::centred, 8.0f);
    initLabel(envAttLbl, "ATT", false, juce::Justification::centred, 8.0f);
    initLabel(envHoldLbl, "HOLD", false, juce::Justification::centred, 8.0f);
    initLabel(envDecLbl, "DEC", false, juce::Justification::centred, 8.0f);
    initLabel(envSusLbl, "SUS", false, juce::Justification::centred, 8.0f);
    initLabel(envRelLbl, "REL", false, juce::Justification::centred, 8.0f);
    initLabel(envAmtLbl, "AMT", false, juce::Justification::centred, 8.0f);
    initLabel(lfoSpdLbl, "SPD", false, juce::Justification::centred, 8.0f);
    initLabel(lfoAmtLbl, "AMT", false, juce::Justification::centred, 8.0f);
    initLabel(lfoAttLbl, "ATT", false, juce::Justification::centred, 8.0f);

    initLabel(filterTitle, "SVF Filter", true, juce::Justification::centredLeft, 11.5f);
    initLabel(filterCutLbl, "MOD X (CUT)", false, juce::Justification::centred, 8.0f);
    initLabel(filterResLbl, "MOD Y (RES)", false, juce::Justification::centred, 8.0f);
    filterTypeBox.addItem("Low Pass", 1);
    filterTypeBox.addItem("Band Pass", 2);
    filterTypeBox.addItem("High Pass", 3);
    filterTypeBox.onChange = [this]
    {
        if (syncing) return;
        model.instrument.filterType = static_cast<SamplerFilterType>(std::max(0, filterTypeBox.getSelectedId() - 1));
        showReadout("FILTER", filterTypeBox.getText());
        emitEdit(true);
    };
    configureKnob(filterCutKnob, 0.0, 1.0, 0.01, 1.0, "Filter Cutoff (Mod X)", [this] { model.instrument.filterCutoff = static_cast<float>(filterCutKnob.getValue()); emitEdit(!dragging); }, ColourRole::signal);
    configureKnob(filterResKnob, 0.0, 1.0, 0.01, 0.0, "Filter Resonance (Mod Y)", [this] { model.instrument.filterResonance = static_cast<float>(filterResKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn);

    for (auto* c : std::initializer_list<juce::Component*> {
             &envDelKnob, &envAttKnob, &envHoldKnob, &envDecKnob, &envSusKnob, &envRelKnob, &envAmtKnob,
             &envDelLbl, &envAttLbl, &envHoldLbl, &envDecLbl, &envSusLbl, &envRelLbl, &envAmtLbl,
             &lfoSpdKnob, &lfoAmtKnob, &lfoAttKnob, &lfoSpdLbl, &lfoAmtLbl, &lfoAttLbl,
             &filterTitle, &filterTypeBox, &filterCutKnob, &filterResKnob, &filterCutLbl, &filterResLbl })
        insPage.addAndMakeVisible(*c);

    // =========================================================================
    // MISC Page
    // =========================================================================
    addChildComponent(miscPage);
    initLabel(miscChokeTitle, "Group / Polyphony", true, juce::Justification::centredLeft, 12.0f);
    initLabel(cutLblMisc, "CUT", false, juce::Justification::centred, 9.0f);
    initLabel(cutByLblMisc, "CUT BY", false, juce::Justification::centred, 9.0f);
    initLabel(polyLblMisc, "MAX POLY", false, juce::Justification::centred, 9.0f);
    initLabel(rootTitle, "Root Note & Slide", true, juce::Justification::centredLeft, 12.0f);
    initLabel(slideLbl, "SLIDE (ms)", false, juce::Justification::centred, 9.0f);

    cutGroupSpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.cutGroup, colors, cornerRadius, "--");
    cutBySpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.cutByGroup, colors, cornerRadius, "--");
    maxPolySpinner = std::make_unique<LcdSpinner>(0, 64, model.misc.maxPolyphony, colors, cornerRadius, "--");
    rootNoteSpinner = std::make_unique<LcdSpinner>(0, 127, model.misc.rootNote, colors, cornerRadius);
    rootNoteSpinner->defaultVal = 72;
    rootNoteSpinner->setFormatter([](int v) { return midiNoteLabel(v); });

    cutGroupSpinner->onChange = [this](int val, bool commit) { model.misc.cutGroup = val; showReadout("CUT GROUP", val == 0 ? "--" : juce::String(val)); emitEdit(commit); };
    cutBySpinner->onChange = [this](int val, bool commit) { model.misc.cutByGroup = val; showReadout("CUT BY", val == 0 ? "--" : juce::String(val)); emitEdit(commit); };
    maxPolySpinner->onChange = [this](int val, bool commit) { model.misc.maxPolyphony = val; showReadout("MAX POLY", val == 0 ? "INF" : juce::String(val)); emitEdit(commit); };
    rootNoteSpinner->onChange = [this](int val, bool commit) { model.misc.rootNote = val; showReadout("ROOT NOTE", midiNoteLabel(val)); emitEdit(commit); };

    portamentoLed = std::make_unique<LedToggle>("Portamento / Mono", colors, ColourRole::warn);
    portamentoLed->onClick = [this] { model.misc.portamento = portamentoLed->getToggleState(); showReadout("PORTAMENTO", model.misc.portamento ? "ON" : "OFF"); emitEdit(true); };
    configureKnob(slideKnob, 0.0, 500.0, 1.0, 0.0, "Portamento Slide Time (ms)", [this] { model.misc.slideTimeMs = static_cast<float>(slideKnob.getValue()); emitEdit(!dragging); }, ColourRole::warn, [](double v) { return juce::String(static_cast<int>(v)) + " ms"; });

    for (auto* c : std::initializer_list<juce::Component*> {
             &miscChokeTitle, &cutLblMisc, &cutByLblMisc, &polyLblMisc, &rootTitle, &slideLbl,
             cutGroupSpinner.get(), cutBySpinner.get(), maxPolySpinner.get(), rootNoteSpinner.get(),
             portamentoLed.get(), &slideKnob })
        miscPage.addAndMakeVisible(*c);

    refreshUiFromModel();
    updateIdleReadout();
    setSize(680, 480);
}

ChannelSamplerEditor::~ChannelSamplerEditor()
{
    if (tsTimeKnob.getProperties().contains("rightClickHook"))
    {
        auto* listener = reinterpret_cast<juce::MouseListener*>(
            static_cast<juce::int64>(tsTimeKnob.getProperties()["rightClickHook"]));
        tsTimeKnob.removeMouseListener(listener);
        delete listener;
    }
    for (auto& [slider, hook] : sliderHooks)
        if (slider != nullptr)
            slider->removeMouseListener(hook.get());
    sliderHooks.clear();
    for (auto* s : { &panKnob, &volKnob, &pitchKnob, &startOffsetKnob, &loopStartKnob, &loopEndKnob,
                     &tsPitchKnob, &tsMulKnob, &tsTimeKnob, &formantKnob,
                     &smpStartKnob, &smpLengthKnob, &fadeInKnob, &fadeOutKnob, &crossfadeKnob, &trimKnob,
                     &boostKnob, &eqKnob, &rmMixKnob, &rmFreqKnob, &cutKnob, &resKnob, &reverbKnob, &delayKnob, &pogoKnob,
                     &envDelKnob, &envAttKnob, &envHoldKnob, &envDecKnob, &envSusKnob, &envRelKnob, &envAmtKnob,
                     &lfoSpdKnob, &lfoAmtKnob, &lfoAttKnob, &filterCutKnob, &filterResKnob, &slideKnob })
        s->setLookAndFeel(nullptr);
    for (auto* box : { &declickBox, &stretchModeBox, &filterTypeBox })
        box->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void ChannelSamplerEditor::initLabel(juce::Label& lbl, const juce::String& text, bool isInk,
                                     juce::Justification just, float size)
{
    lbl.setText(text, juce::dontSendNotification);
    lbl.setFont(juce::Font(juce::FontOptions(size, juce::Font::bold)));
    lbl.setColour(juce::Label::textColourId, isInk ? colors.ink : colors.textSec);
    lbl.setJustificationType(just);
    lbl.setInterceptsMouseClicks(false, false);
    if (isInk)
        inkLabels.push_back(&lbl);
    else
        secLabels.push_back(&lbl);
}

void ChannelSamplerEditor::applyTheme(const WorkspaceTheme& theme)
{
    colors = theme.pluginColours();
    cornerRadius = theme.cornerRadius();
    if (samplerLook)
        samplerLook->applyColours(colors, cornerRadius);

    for (auto& [slider, role] : knobRingRoles)
        if (slider != nullptr)
            slider->getProperties().set(ringColourProp, resolveColourRole(colors, static_cast<int>(role)).toString());

    for (auto* lbl : inkLabels)
        if (lbl != nullptr)
            lbl->setColour(juce::Label::textColourId, colors.ink);
    for (auto* lbl : secLabels)
        if (lbl != nullptr)
            lbl->setColour(juce::Label::textColourId, colors.textSec);

    sendLookAndFeelChange();
    repaint();
}

void ChannelSamplerEditor::configureKnob(juce::Slider& slider, double min, double max, double step, double resetVal,
                                         const juce::String& tooltip, std::function<void()> onChange,
                                         ColourRole ringRole, std::function<juce::String(double)> formatter)
{
    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setRange(min, max, step);
    slider.setDoubleClickReturnValue(true, resetVal);
    slider.setTooltip(tooltip);
    slider.setLookAndFeel(samplerLook.get());
    slider.getProperties().set(ringColourProp, resolveColourRole(colors, static_cast<int>(ringRole)).toString());
    knobRingRoles.emplace_back(&slider, ringRole);

    const juce::String shortName = tooltip.upToFirstOccurrenceOf("(", false, false).trim();
    const auto fmt = formatter ? std::move(formatter) : [](double v) { return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%"; };

    // Middle-click reset, Ctrl+Drag fine mode & live readout on hover/drag
    struct KnobHook final : juce::MouseListener
    {
        ChannelSamplerEditor& owner;
        juce::String label;
        double resetValue;
        std::function<juce::String(double)> formatFn;
        KnobHook(ChannelSamplerEditor& o, juce::String l, double r, std::function<juce::String(double)> fn)
            : owner(o), label(std::move(l)), resetValue(r), formatFn(std::move(fn)) {}
        void mouseEnter(const juce::MouseEvent& e) override
        {
            if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent))
                owner.showReadout(label, formatFn(s->getValue()));
        }
        void mouseExit(const juce::MouseEvent&) override
        {
            if (!owner.dragging)
                owner.updateIdleReadout();
        }
        void mouseDown(const juce::MouseEvent& e) override
        {
            if (auto* s = dynamic_cast<juce::Slider*>(e.eventComponent))
            {
                if (e.mods.isPopupMenu())
                {
                    if (const auto target = owner.targetForSlider(s))
                        showTargetAutomationMenu(owner, *s, *target, owner.onCreateAutomationClip,
                                                 owner.onLinkToAutomationClip, owner.listAutomationClips);
                    return;
                }
                if (e.mods.isMiddleButtonDown())
                {
                    s->setValue(resetValue, juce::sendNotificationSync);
                    return;
                }
                s->setMouseDragSensitivity(e.mods.isCtrlDown() ? 900 : 140);
                owner.showReadout(label, formatFn(s->getValue()));
            }
        }
    };
    auto hook = std::make_unique<KnobHook>(*this, shortName, resetVal, fmt);
    slider.addMouseListener(hook.get(), false);
    sliderHooks.emplace_back(&slider, std::move(hook));

    slider.onDragStart = [this] { dragging = true; };
    slider.onDragEnd = [this]
    {
        dragging = false;
        emitEdit(true);
        updateIdleReadout();
    };
    slider.onValueChange = [this, &slider, shortName, fmt, onChange = std::move(onChange)]
    {
        if (syncing)
            return;
        showReadout(shortName, fmt(slider.getValue()));
        onChange();
    };
}

void ChannelSamplerEditor::showReadout(const juce::String& title, const juce::String& value)
{
    readoutText = title.toUpperCase() + " :  " + value;
    if (!readoutBounds.isEmpty())
        repaint(readoutBounds);
}

void ChannelSamplerEditor::updateIdleReadout()
{
    if (processingState)
    {
        readoutText = "PROCESSING  AUDIO...";
    }
    else if (rawSample && rawSample->sampleRate > 0.0 && rawSample->audio.getNumSamples() > 0)
    {
        const double sec = static_cast<double>(rawSample->audio.getNumSamples()) / rawSample->sampleRate;
        const juce::String ch = rawSample->audio.getNumChannels() > 1 ? "Stereo" : "Mono";
        readoutText = formatDuration(sec) + "  •  " + ch + (model.tools.reverse ? "  •  REV" : "");
    }
    else
    {
        readoutText = channelName.toUpperCase();
    }
    if (!readoutBounds.isEmpty())
        repaint(readoutBounds);
}

void ChannelSamplerEditor::setProcessing(bool isProcessing)
{
    processingState = isProcessing;
    if (waveformView)
        waveformView->setProcessing(isProcessing);
    updateIdleReadout();
}

void ChannelSamplerEditor::emitEdit(bool commit)
{
    if (onEdit)
        onEdit(mix, destination, model, commit);
}

void ChannelSamplerEditor::finishGesture()
{
    if (dragging)
    {
        dragging = false;
        emitEdit(true);
        updateIdleReadout();
    }
}

void ChannelSamplerEditor::setTab(Tab tab)
{
    activeTab = tab;
    smpPage.setVisible(activeTab == Tab::smp);
    insPage.setVisible(activeTab == Tab::ins);
    miscPage.setVisible(activeTab == Tab::misc);
    for (int i = 0; i < 3; ++i)
        if (tabButtons[static_cast<std::size_t>(i)])
            tabButtons[static_cast<std::size_t>(i)]->setActive(i == static_cast<int>(activeTab));
    repaint();
}

void ChannelSamplerEditor::setPrecomputedPage(PrecomputedPage page)
{
    activePrePage = page;
    preToolsGroup.setVisible(activePrePage == PrecomputedPage::tools);
    preValveGroup.setVisible(activePrePage == PrecomputedPage::valve);
    if (wrenchTabBtn)
        wrenchTabBtn->setActive(activePrePage == PrecomputedPage::tools);
    if (valveTabBtn)
        valveTabBtn->setActive(activePrePage == PrecomputedPage::valve);
    repaint();
}

float ChannelSamplerEditor::waveformOffsetForX(int x) const noexcept
{
    return waveformView ? waveformView->offsetForX(x) : 0.0f;
}

void ChannelSamplerEditor::syncFromChannel(const juce::String& name, const juce::File& file,
                                           std::shared_ptr<const Sample> raw, std::shared_ptr<const Sample> cached,
                                           const MixSettings& chMix, int dest, int busCount,
                                           double projectBpm, const SamplerSettings& settings)
{
    channelName = name;
    sampleFile = file;
    rawSample = std::move(raw);
    cachedSample = std::move(cached);
    mix = chMix;
    destination = dest;
    totalBuses = std::max(1, busCount);
    bpm = projectBpm;
    model = settings;
    refreshUiFromModel();
    if (!dragging)
        updateIdleReadout();
}

void ChannelSamplerEditor::updateBusCount(int busCount)
{
    totalBuses = std::max(1, busCount);
    if (trackSpinner)
        trackSpinner->setRange(0, std::max(0, totalBuses - 1));
}

void ChannelSamplerEditor::refreshUiFromModel()
{
    syncing = true;

    onLed->setToggleState(!mix.muted);
    panKnob.setValue(mix.pan, juce::dontSendNotification);
    volKnob.setValue(mix.gain, juce::dontSendNotification);
    pitchKnob.setValue(model.pitchKnob, juce::dontSendNotification);
    rangeSpinner->setValue(model.pitchRangeSemitones, juce::dontSendNotification);
    trackSpinner->setRange(0, std::max(0, totalBuses - 1));
    trackSpinner->setValue(destination, juce::dontSendNotification);

    fileNameLbl.setText(sampleFile != juce::File() ? sampleFile.getFileName() : "No sample loaded", juce::dontSendNotification);
    locateBtn->setEnabled(sampleFile != juce::File());
    unloadBtn->setEnabled(rawSample != nullptr);
    stopAuditionBtn->setEnabled(rawSample != nullptr);

    keepOnDiskLed->setToggleState(model.keepOnDisk);
    loadRegionsLed->setToggleState(model.loadRegions);
    resampleLed->setToggleState(model.autoResample);
    loadSlicesLed->setToggleState(model.loadSliceMarkers);
    declickBox.setSelectedId(static_cast<int>(model.declickMode) + 1, juce::dontSendNotification);

    startOffsetKnob.setValue(model.startOffset, juce::dontSendNotification);
    loopStartKnob.setValue(model.loopStart, juce::dontSendNotification);
    loopEndKnob.setValue(model.loopEnd, juce::dontSendNotification);
    useLoopLed->setToggleState(model.useLoopPoints);
    pingPongLed->setToggleState(model.pingPongLoop);

    tsPitchKnob.setValue(model.stretchPitchCents, juce::dontSendNotification);
    tsMulKnob.setValue(model.stretchMul, juce::dontSendNotification);
    tsTimeKnob.setValue(model.stretchTimeBeats, juce::dontSendNotification);
    formantKnob.setValue(model.formantShift, juce::dontSendNotification);
    const bool showFormant = model.stretchMode == StretchMode::stretchPro;
    formantKnob.setVisible(showFormant);
    formantLbl.setVisible(showFormant);
    stretchModeBox.setSelectedId(static_cast<int>(model.stretchMode) + 1, juce::dontSendNotification);

    const bool preEnabled = !model.keepOnDisk;
    preToolsGroup.setEnabled(preEnabled);
    preValveGroup.setEnabled(preEnabled);
    preToolsGroup.setAlpha(preEnabled ? 1.0f : 0.42f);
    preValveGroup.setAlpha(preEnabled ? 1.0f : 0.42f);

    dcOffsetLed->setToggleState(model.tools.removeDcOffset);
    revPolarityLed->setToggleState(model.tools.reversePolarity);
    normalizeLed->setToggleState(model.tools.normalize);
    fadeStereoLed->setToggleState(model.tools.fadeStereo);
    reverseLed->setToggleState(model.tools.reverse);
    swapStereoLed->setToggleState(model.tools.swapStereo);

    smpStartKnob.setValue(model.tools.smpStart, juce::dontSendNotification);
    smpLengthKnob.setValue(model.tools.smpLength, juce::dontSendNotification);
    fadeInKnob.setValue(model.tools.fadeIn, juce::dontSendNotification);
    fadeOutKnob.setValue(model.tools.fadeOut, juce::dontSendNotification);
    crossfadeKnob.setValue(model.tools.crossfade, juce::dontSendNotification);
    trimKnob.setValue(model.tools.trimThreshold, juce::dontSendNotification);

    boostKnob.setValue(model.valve.boost, juce::dontSendNotification);
    clipLed->setToggleState(model.valve.clip);
    eqKnob.setValue(model.valve.eqTilt, juce::dontSendNotification);
    rmMixKnob.setValue(model.valve.rmMix, juce::dontSendNotification);
    rmFreqKnob.setValue(model.valve.rmFreq, juce::dontSendNotification);
    cutKnob.setValue(model.valve.cut, juce::dontSendNotification);
    resKnob.setValue(model.valve.res, juce::dontSendNotification);
    reverbKnob.setValue(model.valve.reverbMix, juce::dontSendNotification);
    reverbHallLed->setToggleState(model.valve.reverbHall);
    delayKnob.setValue(model.valve.stereoDelay, juce::dontSendNotification);
    pogoKnob.setValue(model.valve.pogo, juce::dontSendNotification);

    if (waveformView)
        waveformView->setSampleData((model.keepOnDisk || !cachedSample) ? rawSample : cachedSample, model, mix, bpm);

    // INS tab
    for (int i = 0; i < 5; ++i)
        insTargetBtns[static_cast<std::size_t>(i)].setToggleState(i == insTarget, juce::dontSendNotification);
    const SamplerArticulator& art = (insTarget == 0 ? model.instrument.pan
                                     : insTarget == 1 ? model.instrument.volume
                                     : insTarget == 2 ? model.instrument.modX
                                     : insTarget == 3 ? model.instrument.modY
                                     : model.instrument.pitch);
    envEnableLed->setToggleState(art.env.enabled);
    envDelKnob.setValue(art.env.delayMs, juce::dontSendNotification);
    envAttKnob.setValue(art.env.attackMs, juce::dontSendNotification);
    envHoldKnob.setValue(art.env.holdMs, juce::dontSendNotification);
    envDecKnob.setValue(art.env.decayMs, juce::dontSendNotification);
    envSusKnob.setValue(art.env.sustain, juce::dontSendNotification);
    envRelKnob.setValue(art.env.releaseMs, juce::dontSendNotification);
    envAmtKnob.setValue(art.env.amount, juce::dontSendNotification);
    envPlot->setEnvelope(art.env);

    lfoEnableLed->setToggleState(art.lfo.enabled);
    lfoTempoLed->setToggleState(art.lfo.tempoSync);
    lfoSpdKnob.setValue(art.lfo.speedHz, juce::dontSendNotification);
    lfoAmtKnob.setValue(art.lfo.amount, juce::dontSendNotification);
    lfoAttKnob.setValue(art.lfo.attackMs, juce::dontSendNotification);

    filterEnableLed->setToggleState(model.instrument.filterEnabled);
    filterTypeBox.setSelectedId(static_cast<int>(model.instrument.filterType) + 1, juce::dontSendNotification);
    filterCutKnob.setValue(model.instrument.filterCutoff, juce::dontSendNotification);
    filterResKnob.setValue(model.instrument.filterResonance, juce::dontSendNotification);

    // MISC tab
    cutGroupSpinner->setValue(model.misc.cutGroup, juce::dontSendNotification);
    cutBySpinner->setValue(model.misc.cutByGroup, juce::dontSendNotification);
    maxPolySpinner->setValue(model.misc.maxPolyphony, juce::dontSendNotification);
    portamentoLed->setToggleState(model.misc.portamento);
    slideKnob.setValue(model.misc.slideTimeMs, juce::dontSendNotification);
    rootNoteSpinner->setValue(model.misc.rootNote, juce::dontSendNotification);

    setTab(activeTab);
    setPrecomputedPage(activePrePage);
    syncing = false;
}

std::optional<AutomationTarget> ChannelSamplerEditor::targetForSlider(const juce::Slider* s) const
{
    if (s == &volKnob)
        return AutomationTarget { AutomationDomain::channel, channelId, -1, AutomationParam::chGain, -1, channelName + ": Volume" };
    if (s == &panKnob)
        return AutomationTarget { AutomationDomain::channel, channelId, -1, AutomationParam::chPan, -1, channelName + ": Pan" };
    if (s == &pitchKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpPitch, -1, channelName + ": Pitch" };
    if (s == &startOffsetKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpStartOffset, -1, channelName + ": Sample start" };
    if (s == &filterCutKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpFilterCutoff, -1, channelName + ": Filter cutoff" };
    if (s == &filterResKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpFilterResonance, -1, channelName + ": Filter resonance" };
    if (s == &tsMulKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpStretchMul, -1, channelName + ": Stretch multiplier" };
    if (s == &tsPitchKnob)
        return AutomationTarget { AutomationDomain::sampler, channelId, -1, AutomationParam::smpStretchPitchCents, -1, channelName + ": Stretch pitch" };
    return std::nullopt;
}

void ChannelSamplerEditor::animateTarget(const AutomationTarget& target)
{
    if ((target.domain != AutomationDomain::channel && target.domain != AutomationDomain::sampler)
        || target.objectId != channelId)
        return;
    flashState.trigger(target);
    repaint();
    juce::Timer::callAfterDelay(780, [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this)]
    {
        if (safe)
            safe->repaint();
    });
}

void ChannelSamplerEditor::repaintAutomationIndicators()
{
    if (queryAutomatedValue || flashState.target.has_value())
        repaint();
}

void ChannelSamplerEditor::showTimeMenu(juce::Component& anchor)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Reset (None)");
    menu.addItem(2, "Autodetect", rawSample != nullptr);
    menu.addSeparator();
    menu.addItem(3, "1 beat");
    menu.addItem(4, "2 beats");
    menu.addItem(5, "1 bar (4 beats)");
    menu.addItem(6, "2 bars (8 beats)");
    menu.addItem(7, "4 bars (16 beats)");

    const auto clips = listAutomationClips ? listAutomationClips() : std::vector<std::pair<int, juce::String>> {};
    const AutomationTarget stretchTarget { AutomationDomain::sampler, channelId, -1,
                                           AutomationParam::smpStretchMul, -1, channelName + ": Stretch multiplier" };
    if (onCreateAutomationClip || onLinkToAutomationClip)
    {
        menu.addSeparator();
        addAutomationMenuItems(menu, clips, 9001, 9100);
    }

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
        [safe = juce::Component::SafePointer<ChannelSamplerEditor>(this), clips, stretchTarget](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (handleAutomationMenuChoice(choice, stretchTarget, clips,
                                           safe->onCreateAutomationClip, safe->onLinkToAutomationClip, 9001, 9100))
                return;
            switch (choice)
            {
                case 1: safe->model.stretchTimeBeats = 0.0; break;
                case 2:
                    if (safe->rawSample && safe->rawSample->sampleRate > 0.0)
                    {
                        const double sec = static_cast<double>(safe->rawSample->audio.getNumSamples()) / safe->rawSample->sampleRate;
                        const double beats = std::round(sec * safe->bpm / 60.0);
                        safe->model.stretchTimeBeats = std::max(0.25, beats);
                    }
                    break;
                case 3: safe->model.stretchTimeBeats = 1.0; break;
                case 4: safe->model.stretchTimeBeats = 2.0; break;
                case 5: safe->model.stretchTimeBeats = 4.0; break;
                case 6: safe->model.stretchTimeBeats = 8.0; break;
                case 7: safe->model.stretchTimeBeats = 16.0; break;
                default: break;
            }
            safe->refreshUiFromModel();
            safe->emitEdit(true);
        });
}

void ChannelSamplerEditor::paint(juce::Graphics& g)
{
    g.fillAll(colors.bg);

    // Header bar
    const auto header = getLocalBounds().removeFromTop(58);
    g.setColour(colors.surface);
    g.fillRect(header);
    g.setColour(colors.elevated.withAlpha(colors.isLight ? 0.55f : 0.35f));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.setColour(colors.border);
    g.drawHorizontalLine(header.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    // Parameter readout pill
    if (!readoutBounds.isEmpty())
    {
        const auto pill = readoutBounds.toFloat();
        const float pillRad = std::clamp(cornerRadius * 0.67f, 2.0f, 6.0f);
        g.setColour(colors.canvas);
        g.fillRoundedRectangle(pill, pillRad);
        g.setColour(processingState ? colors.warn.withAlpha(0.75f) : colors.border);
        g.drawRoundedRectangle(pill.reduced(0.5f), pillRad, 1.0f);
        g.setColour(processingState ? colors.warn : colors.ink);
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawFittedText(readoutText, readoutBounds.reduced(8, 2), juce::Justification::centred, 1);
    }

    const float cardRad = std::clamp(cornerRadius * 0.83f, 2.0f, 7.0f);
    const auto drawBox = [&](juce::Rectangle<int> r, int headerUnderlineY = -1)
    {
        const auto rf = r.toFloat();
        g.setColour(colors.surface);
        g.fillRoundedRectangle(rf, cardRad);
        g.setColour(colors.border);
        g.drawRoundedRectangle(rf.reduced(0.5f), cardRad, 1.0f);
        g.setColour(colors.elevated.withAlpha(colors.isLight ? 0.55f : 0.35f));
        g.drawHorizontalLine(r.getY() + 1, static_cast<float>(r.getX() + 4), static_cast<float>(r.getRight() - 4));
        if (headerUnderlineY > r.getY())
        {
            g.setColour(colors.border);
            g.drawHorizontalLine(headerUnderlineY, static_cast<float>(r.getX() + 8), static_cast<float>(r.getRight() - 8));
        }
    };

    const auto body = getLocalBounds().withTrimmedTop(58).reduced(6);

    if (activeTab == Tab::smp)
    {
        const auto work = body.withTrimmedBottom(154);
        const int halfW = (work.getWidth() - 6) / 2;
        const auto leftCol = work.withWidth(halfW);
        const auto rightCol = work.withTrimmedLeft(halfW + 6);

        auto l = leftCol;
        drawBox(l.removeFromTop(36));
        l.removeFromTop(6);
        auto contentBox = l.removeFromTop(108);
        drawBox(contentBox, contentBox.getY() + 26);
        l.removeFromTop(6);
        drawBox(l, l.getY() + 26);

        auto r = rightCol;
        auto tsBox = r.removeFromTop(90);
        drawBox(tsBox, tsBox.getY() + 26);
        r.removeFromTop(6);
        drawBox(r, r.getY() + 28);
    }
    else if (activeTab == Tab::ins)
    {
        auto ins = body.reduced(2);
        drawBox(ins.removeFromTop(32));
        ins.removeFromTop(6);
        auto envCard = ins.removeFromTop(196);
        drawBox(envCard, envCard.getY() + 114);
        ins.removeFromTop(6);
        const int halfW = (ins.getWidth() - 6) / 2;
        auto lfoCard = ins.withWidth(halfW);
        auto fltCard = ins.withTrimmedLeft(halfW + 6);
        drawBox(lfoCard, lfoCard.getY() + 30);
        drawBox(fltCard, fltCard.getY() + 30);
    }
    else if (activeTab == Tab::misc)
    {
        auto misc = body.reduced(2);
        auto chokeCard = misc.removeFromTop(120);
        drawBox(chokeCard, chokeCard.getY() + 32);
        misc.removeFromTop(6);
        auto rootCard = misc.removeFromTop(120);
        drawBox(rootCard, rootCard.getY() + 32);
    }
}

void ChannelSamplerEditor::paintOverChildren(juce::Graphics& g)
{
    if (!queryAutomatedValue && !flashState.target.has_value())
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();

    if (onLed && onLed->isShowing())
    {
        const AutomationTarget tMute { AutomationDomain::channel, channelId, -1, AutomationParam::chMute, -1 };
        const auto v = queryAutomatedValue ? queryAutomatedValue(tMute) : std::nullopt;
        paintToggleAutomationIndicator(g, onLed->getBounds().toFloat(), v, flashState.isActiveFor(tMute, nowMs));
    }

    for (juce::Slider* s : { &volKnob, &panKnob, &pitchKnob, &startOffsetKnob,
                             &filterCutKnob, &filterResKnob, &tsMulKnob, &tsPitchKnob })
    {
        if (s == nullptr || !s->isShowing())
            continue;
        const auto target = targetForSlider(s);
        if (!target)
            continue;
        const auto v = queryAutomatedValue ? queryAutomatedValue(*target) : std::nullopt;
        const auto angles = s->getRotaryParameters();
        const auto area = getLocalArea(s->getParentComponent(), s->getBounds()).toFloat();
        paintKnobAutomationIndicator(g, area, v, flashState.isActiveFor(*target, nowMs),
                                     angles.startAngleRadians, angles.endAngleRadians);
    }
}

void ChannelSamplerEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(58);

    // 3 icon mode tabs on left
    auto tabStrip = header.removeFromLeft(144).reduced(6, 6);
    for (int i = 0; i < 3; ++i)
    {
        if (tabButtons[static_cast<std::size_t>(i)])
            tabButtons[static_cast<std::size_t>(i)]->setBounds(tabStrip.removeFromLeft(44));
        tabStrip.removeFromLeft(2);
    }

    // Master rack strip on right
    auto master = header.removeFromRight(292).reduced(4, 4);
    onLed->setBounds(master.removeFromLeft(30));
    const auto placeHeaderKnob = [&](juce::Slider& k, juce::Label& l, int w)
    {
        auto slot = master.removeFromLeft(w);
        l.setBounds(slot.removeFromBottom(12));
        k.setBounds(slot);
    };
    placeHeaderKnob(panKnob, panLbl, 42);
    placeHeaderKnob(volKnob, volLbl, 42);
    placeHeaderKnob(pitchKnob, pitchLbl, 42);

    auto rangeCol = master.removeFromLeft(44);
    rangeLbl.setBounds(rangeCol.removeFromBottom(12));
    rangeSpinner->setBounds(rangeCol.reduced(2, 4));
    master.removeFromLeft(6);
    auto trackCol = master.removeFromLeft(48);
    trackLbl.setBounds(trackCol.removeFromBottom(12));
    trackSpinner->setBounds(trackCol.reduced(2, 4));

    // Readout pill fills center header slot
    readoutBounds = header.reduced(6, 12);

    const auto pageBounds = area.reduced(6);
    smpPage.setBounds(pageBounds);
    insPage.setBounds(pageBounds);
    miscPage.setBounds(pageBounds);

    // =========================================================================
    // SMP Page Layout
    // =========================================================================
    auto smp = smpPage.getLocalBounds();
    auto waveBounds = smp.removeFromBottom(148);
    waveformView->setBounds(waveBounds);
    stopAuditionBtn->setBounds(waveBounds.getX() + 6, waveBounds.getY() + 6, 22, 22);
    smp.removeFromBottom(6);

    const int halfW = (smp.getWidth() - 6) / 2;
    auto leftCol = smp.removeFromLeft(halfW);
    smp.removeFromLeft(6);
    auto rightCol = smp;

    // File box (36px)
    auto fileBox = leftCol.removeFromTop(36).reduced(8, 6);
    unloadBtn->setBounds(fileBox.removeFromRight(24));
    fileBox.removeFromRight(3);
    locateBtn->setBounds(fileBox.removeFromRight(26));
    fileBox.removeFromRight(3);
    browseBtn->setBounds(fileBox.removeFromRight(26));
    fileBox.removeFromRight(6);
    fileTitle.setBounds(fileBox.removeFromLeft(34));
    fileNameLbl.setBounds(fileBox);
    leftCol.removeFromTop(6);

    // Content box (108px)
    auto contentBox = leftCol.removeFromTop(108).reduced(8, 6);
    contentTitle.setBounds(contentBox.removeFromTop(18));
    contentBox.removeFromTop(6);
    auto cRow1 = contentBox.removeFromTop(20);
    keepOnDiskLed->setBounds(cRow1.removeFromLeft(cRow1.getWidth() / 2));
    loadRegionsLed->setBounds(cRow1);
    auto cRow2 = contentBox.removeFromTop(20);
    resampleLed->setBounds(cRow2.removeFromLeft(cRow2.getWidth() / 2));
    loadSlicesLed->setBounds(cRow2);
    contentBox.removeFromTop(6);
    auto cRow3 = contentBox.removeFromTop(22);
    declickLbl.setBounds(cRow3.removeFromLeft(102));
    declickBox.setBounds(cRow3);
    leftCol.removeFromTop(6);

    // Playback box
    auto playBox = leftCol.reduced(8, 6);
    playbackTitle.setBounds(playBox.removeFromTop(18));
    playBox.removeFromTop(6);
    auto playSwitches = playBox.removeFromRight(120);
    useLoopLed->setBounds(playSwitches.removeFromTop(24));
    pingPongLed->setBounds(playSwitches.removeFromTop(24));
    const auto placeKnob = [](juce::Rectangle<int> slot, juce::Slider& k, juce::Label& l)
    {
        l.setBounds(slot.removeFromBottom(12));
        k.setBounds(slot.reduced(2));
    };
    const int pkW = std::min(60, playBox.getWidth() / 3);
    placeKnob(playBox.removeFromLeft(pkW), startOffsetKnob, startOffsetLbl);
    placeKnob(playBox.removeFromLeft(pkW), loopStartKnob, loopStartLbl);
    placeKnob(playBox.removeFromLeft(pkW), loopEndKnob, loopEndLbl);

    // Time Stretching box (90px)
    auto tsBox = rightCol.removeFromTop(90).reduced(8, 6);
    stretchTitle.setBounds(tsBox.removeFromTop(18));
    tsBox.removeFromTop(6);
    auto tsModeArea = tsBox.removeFromRight(132);
    auto tsModeRow = tsModeArea.removeFromTop(24);
    stretchModeLbl.setBounds(tsModeRow.removeFromLeft(36));
    stretchModeBox.setBounds(tsModeRow);
    const int tkW = std::min(46, tsBox.getWidth() / 4);
    placeKnob(tsBox.removeFromLeft(tkW), tsPitchKnob, tsPitchLbl);
    placeKnob(tsBox.removeFromLeft(tkW), tsMulKnob, tsMulLbl);
    placeKnob(tsBox.removeFromLeft(tkW), tsTimeKnob, tsTimeLbl);
    placeKnob(tsBox.removeFromLeft(tkW), formantKnob, formantLbl);
    rightCol.removeFromTop(6);

    // Precomputed Effects box
    auto preBox = rightCol.reduced(8, 6);
    auto preHeader = preBox.removeFromTop(22);
    wrenchTabBtn->setBounds(preHeader.removeFromLeft(28));
    preHeader.removeFromLeft(4);
    valveTabBtn->setBounds(preHeader.removeFromLeft(28));
    preHeader.removeFromLeft(8);
    preTitle.setBounds(preHeader);
    preBox.removeFromTop(6);
    preToolsGroup.setBounds(preBox);
    preValveGroup.setBounds(preBox);

    auto pt = preToolsGroup.getLocalBounds();
    auto ptR1 = pt.removeFromTop(19);
    dcOffsetLed->setBounds(ptR1.removeFromLeft(ptR1.getWidth() / 2));
    revPolarityLed->setBounds(ptR1);
    auto ptR2 = pt.removeFromTop(19);
    normalizeLed->setBounds(ptR2.removeFromLeft(ptR2.getWidth() / 2));
    fadeStereoLed->setBounds(ptR2);
    auto ptR3 = pt.removeFromTop(19);
    reverseLed->setBounds(ptR3.removeFromLeft(ptR3.getWidth() / 2));
    swapStereoLed->setBounds(ptR3);
    pt.removeFromTop(6);
    const int fkW = std::max(38, pt.getWidth() / 6);
    placeKnob(pt.removeFromLeft(fkW), smpStartKnob, smpStartLbl);
    placeKnob(pt.removeFromLeft(fkW), smpLengthKnob, smpLengthLbl);
    placeKnob(pt.removeFromLeft(fkW), fadeInKnob, fadeInLbl);
    placeKnob(pt.removeFromLeft(fkW), fadeOutKnob, fadeOutLbl);
    placeKnob(pt.removeFromLeft(fkW), crossfadeKnob, crossfadeLbl);
    placeKnob(pt.removeFromLeft(fkW), trimKnob, trimLbl);

    auto pv = preValveGroup.getLocalBounds();
    auto pvTop = pv.removeFromTop(54);
    const int vkW = std::max(46, pvTop.getWidth() / 6);
    placeKnob(pvTop.removeFromLeft(vkW), boostKnob, boostLbl);
    placeKnob(pvTop.removeFromLeft(vkW), eqKnob, eqLbl);
    placeKnob(pvTop.removeFromLeft(vkW), rmMixKnob, rmMixLbl);
    placeKnob(pvTop.removeFromLeft(vkW), rmFreqKnob, rmFreqLbl);
    placeKnob(pvTop.removeFromLeft(vkW), cutKnob, cutLbl);
    placeKnob(pvTop.removeFromLeft(vkW), resKnob, resLbl);
    pv.removeFromTop(6);
    auto pvBot = pv.removeFromTop(54);
    placeKnob(pvBot.removeFromLeft(vkW), reverbKnob, reverbLbl);
    placeKnob(pvBot.removeFromLeft(vkW), delayKnob, delayLbl);
    placeKnob(pvBot.removeFromLeft(vkW), pogoKnob, pogoLbl);
    clipLed->setBounds(pvBot.removeFromLeft(70).withHeight(22));
    reverbHallLed->setBounds(pvBot.removeFromLeft(70).withHeight(22));

    // =========================================================================
    // INS Page Layout
    // =========================================================================
    auto ins = insPage.getLocalBounds().reduced(6);
    auto targetRow = ins.removeFromTop(26);
    for (int i = 0; i < 5; ++i)
    {
        insTargetBtns[static_cast<std::size_t>(i)].setBounds(targetRow.removeFromLeft(74));
        targetRow.removeFromLeft(4);
    }
    ins.removeFromTop(8);
    auto envCard = ins.removeFromTop(190).reduced(6, 4);
    envPlot->setBounds(envCard.removeFromTop(100));
    envCard.removeFromTop(10);
    auto envHeader = envCard.removeFromTop(20);
    envEnableLed->setBounds(envHeader.removeFromLeft(110));
    auto envRow = envCard;
    const int ekW = std::min(68, envRow.getWidth() / 7);
    placeKnob(envRow.removeFromLeft(ekW), envDelKnob, envDelLbl);
    placeKnob(envRow.removeFromLeft(ekW), envAttKnob, envAttLbl);
    placeKnob(envRow.removeFromLeft(ekW), envHoldKnob, envHoldLbl);
    placeKnob(envRow.removeFromLeft(ekW), envDecKnob, envDecLbl);
    placeKnob(envRow.removeFromLeft(ekW), envSusKnob, envSusLbl);
    placeKnob(envRow.removeFromLeft(ekW), envRelKnob, envRelLbl);
    placeKnob(envRow.removeFromLeft(ekW), envAmtKnob, envAmtLbl);
    ins.removeFromTop(10);

    auto bottomIns = ins;
    auto lfoArea = bottomIns.removeFromLeft(bottomIns.getWidth() / 2).reduced(8, 6);
    auto lfoHdr = lfoArea.removeFromTop(22);
    lfoEnableLed->setBounds(lfoHdr.removeFromLeft(70));
    lfoTempoLed->setBounds(lfoHdr.removeFromLeft(110));
    lfoArea.removeFromTop(8);
    auto lfoKnobs = lfoArea.removeFromTop(58);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoSpdKnob, lfoSpdLbl);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoAmtKnob, lfoAmtLbl);
    placeKnob(lfoKnobs.removeFromLeft(66), lfoAttKnob, lfoAttLbl);

    auto fltArea = bottomIns.reduced(8, 6);
    auto fltHdr = fltArea.removeFromTop(22);
    filterEnableLed->setBounds(fltHdr.removeFromLeft(115));
    filterTypeBox.setBounds(fltHdr.removeFromLeft(110));
    fltArea.removeFromTop(8);
    auto fltKnobs = fltArea.removeFromTop(58);
    placeKnob(fltKnobs.removeFromLeft(84), filterCutKnob, filterCutLbl);
    placeKnob(fltKnobs.removeFromLeft(84), filterResKnob, filterResLbl);

    // =========================================================================
    // MISC Page Layout
    // =========================================================================
    auto misc = miscPage.getLocalBounds().reduced(10);
    auto chokeArea = misc.removeFromTop(114).reduced(8, 6);
    miscChokeTitle.setBounds(chokeArea.removeFromTop(22));
    chokeArea.removeFromTop(10);
    auto spinRow = chokeArea.removeFromTop(54);
    const auto placeSpinner = [&](juce::Rectangle<int> slot, LcdSpinner& sp, juce::Label& lbl)
    {
        lbl.setBounds(slot.removeFromBottom(14));
        sp.setBounds(slot.reduced(8, 6));
    };
    placeSpinner(spinRow.removeFromLeft(88), *cutGroupSpinner, cutLblMisc);
    spinRow.removeFromLeft(14);
    placeSpinner(spinRow.removeFromLeft(88), *cutBySpinner, cutByLblMisc);
    spinRow.removeFromLeft(14);
    placeSpinner(spinRow.removeFromLeft(88), *maxPolySpinner, polyLblMisc);
    misc.removeFromTop(12);
    auto rootArea = misc.removeFromTop(114).reduced(8, 6);
    rootTitle.setBounds(rootArea.removeFromTop(22));
    rootArea.removeFromTop(10);
    auto rootRow = rootArea.removeFromTop(58);
    auto rnBox = rootRow.removeFromLeft(88);
    rootNoteSpinner->setBounds(rnBox.reduced(8, 12));
    rootRow.removeFromLeft(18);
    portamentoLed->setBounds(rootRow.removeFromLeft(140).withHeight(24));
    placeKnob(rootRow.removeFromLeft(72), slideKnob, slideLbl);
}

bool ChannelSamplerEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const juce::File file(f);
        if (file.hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))
            return true;
    }
    return false;
}

void ChannelSamplerEditor::filesDropped(const juce::StringArray& files, int, int)
{
    for (const auto& f : files)
    {
        const juce::File file(f);
        if (file.existsAsFile() && file.hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))
        {
            if (onLoadFile)
                onLoadFile(file);
            return;
        }
    }
}

// =============================================================================
// ChannelSamplerWindow
// =============================================================================
ChannelSamplerWindow::ChannelSamplerWindow(const juce::String& title,
                                           std::unique_ptr<ChannelSamplerEditor> content,
                                           PluginWindowHost* host,
                                           const WorkspaceTheme* theme)
    : PluginWindowFrame(title, host, theme,
                        juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setResizable(true, false);
    setResizeLimits(640, 455, 1120, 840);
    setContentOwned(content.release(), true);
    if (theme != nullptr)
        editor().applyTheme(*theme);
    placeAttachedInitial(getWidth(), getHeight());
}

ChannelSamplerWindow::~ChannelSamplerWindow()
{
    clearContentComponent();
}

void ChannelSamplerWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (auto* ed = dynamic_cast<ChannelSamplerEditor*>(getContentComponent()))
        ed->applyTheme(theme);
}

ChannelSamplerEditor& ChannelSamplerWindow::editor()
{
    return *static_cast<ChannelSamplerEditor*>(getContentComponent());
}

void ChannelSamplerWindow::updateTitle(const juce::String& name, int destination, const juce::String& busDisplayName)
{
    const juce::String busLabel = busDisplayName.isNotEmpty() ? busDisplayName
        : (destination <= 0 ? juce::String("Master") : "Insert " + juce::String(destination));
    setName(name + " (" + busLabel + ")");
}

void ChannelSamplerWindow::closeButtonPressed()
{
    editor().finishGesture();
    if (editor().onStopAudition)
        editor().onStopAudition();
    setVisible(false);
}

bool ChannelSamplerWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    const auto shortcut = onShortcut;
    const auto safe = SafePointer(this);
    if (shortcut && shortcut(key))
        return true;
    return safe && DocumentWindow::keyPressed(key);
}
} // namespace musika::ui
