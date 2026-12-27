// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "AutomationClipEditor.h"
#include "../storage/ProjectSerializer.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

namespace musika::ui
{
using namespace engine;

namespace
{
const juce::Identifier ringColourProp { "autoClipRingColour" };
const juce::Identifier bipolarProp    { "autoClipKnobBipolar" };

struct SwatchColourEntry
{
    const char* name;
    std::uint32_t argb;
};

constexpr std::array<SwatchColourEntry, 11> flClipPalette {{
    { "Amber (Default)", 0xffff9c2au },
    { "Emerald Green",   0xff57e369u },
    { "Sky Cyan",        0xff38bdf8u },
    { "Violet Purple",   0xffa78bfau },
    { "Coral Red",       0xffff6b5bu },
    { "Solar Gold",      0xfffacc15u },
    { "Mint Teal",       0xff2dd4bfu },
    { "Rose Pink",       0xfff472b6u },
    { "Cobalt Blue",     0xff60a5fau },
    { "Acid Lime",       0xffa3e635u },
    { "Cool Slate",      0xff94a3b8u }
}};

void initSmallLabel(juce::Label& lbl, const juce::String& text, juce::Colour col,
                    juce::Justification just = juce::Justification::centred, float size = 10.0f)
{
    lbl.setText(text, juce::dontSendNotification);
    lbl.setFont(juce::Font(juce::FontOptions(size, juce::Font::bold)));
    lbl.setColour(juce::Label::textColourId, col);
    lbl.setJustificationType(just);
    lbl.setInterceptsMouseClicks(false, false);
}

juce::String midiNoteLabel(int note)
{
    static constexpr const char* names[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int clamped = std::clamp(note, 0, 127);
    return juce::String(names[clamped % 12]) + juce::String(clamped / 12);
}

juce::String formatPct(double v)
{
    return juce::String(static_cast<int>(std::llround(v * 100.0))) + "%";
}

juce::String formatSignedPct(double v)
{
    const int pct = static_cast<int>(std::llround(v * 100.0));
    return (pct > 0 ? "+" : "") + juce::String(pct) + "%";
}

juce::String resolveTargetDisplayName(const Project& project, const AutomationTarget& target)
{
    if (target.displayName.isNotEmpty())
        return target.displayName;
    if (const auto desc = describeAutomationTarget(project, target))
        return desc->target.displayName;
    return "Target #" + juce::String(target.objectId);
}
} // namespace

// =============================================================================
// Theme-Synced LookAndFeel (Beveled Value-Arc Rotary Knobs, Recessed Combos/Buttons)
// =============================================================================
class AutomationClipEditor::ClipLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ClipLookAndFeel()
    {
        applyColours(workspace::resolvePluginColours(workspace::palettes.front()),
                     workspace::ThemeOverrides::defaultCornerRadius);
    }

    void applyColours(const workspace::PluginColours& c, float radius)
    {
        colors = c;
        cornerRadius = juce::jlimit(workspace::ThemeOverrides::minCornerRadius,
                                    workspace::ThemeOverrides::maxCornerRadius,
                                    radius);

        auto scheme = c.isLight ? getLightColourScheme() : getDarkColourScheme();
        scheme.setUIColour(ColourScheme::windowBackground, c.bg);
        scheme.setUIColour(ColourScheme::widgetBackground, c.elevated);
        scheme.setUIColour(ColourScheme::menuBackground, c.surface);
        scheme.setUIColour(ColourScheme::defaultText, c.ink);
        scheme.setUIColour(ColourScheme::highlightedFill, c.accent);
        scheme.setUIColour(ColourScheme::highlightedText, c.onAccent);
        setColourScheme(scheme);

        setColour(juce::Label::textColourId, c.ink);
        setColour(juce::ComboBox::backgroundColourId, c.canvas);
        setColour(juce::ComboBox::textColourId, c.ink);
        setColour(juce::ComboBox::outlineColourId, c.borderStrong);
        setColour(juce::PopupMenu::backgroundColourId, c.surface);
        setColour(juce::PopupMenu::textColourId, c.ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, c.isLight ? c.accentSoft : c.elevated);
        setColour(juce::PopupMenu::highlightedTextColourId, c.ink);
        setColour(juce::ListBox::backgroundColourId, c.canvas);
        setColour(juce::ListBox::outlineColourId, c.border);
        setColour(juce::TextEditor::backgroundColourId, c.canvas);
        setColour(juce::TextEditor::textColourId, c.ink);
        setColour(juce::TextEditor::outlineColourId, c.borderStrong);
        setColour(juce::TextEditor::focusedOutlineColourId, c.audio);
        setColour(juce::TextEditor::highlightColourId, c.accentSoft);
        setColour(juce::TextEditor::highlightedTextColourId, c.ink);
        setColour(juce::Slider::backgroundColourId, c.canvas);
        setColour(juce::Slider::thumbColourId, c.warn);
        setColour(juce::Slider::trackColourId, c.audio);
        setColour(juce::Slider::textBoxTextColourId, c.ink);
        setColour(juce::Slider::textBoxBackgroundColourId, c.canvas);
        setColour(juce::Slider::textBoxOutlineColourId, c.borderStrong);
        setColour(juce::ScrollBar::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::ScrollBar::thumbColourId, c.textSec.withAlpha(c.isLight ? 0.45f : 0.42f));
        setColour(juce::ScrollBar::trackColourId, c.canvas);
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
            : colors.warn;
        const bool bipolar = static_cast<bool>(slider.getProperties().getWithDefault(bipolarProp, false));

        // Background track arc
        const float trackRadius = radius + 0.5f;
        juce::Path trackPath;
        trackPath.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour((colors.isLight ? colors.border.withAlpha(0.85f) : colors.canvas).withMultipliedAlpha(alpha));
        g.strokePath(trackPath, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active value arc
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const float anchorAngle = bipolar ? (rotaryStartAngle + rotaryEndAngle) * 0.5f : rotaryStartAngle;
        if (std::abs(angle - anchorAngle) > 0.02f)
        {
            juce::Path valArc;
            valArc.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                 0.0f, std::min(anchorAngle, angle), std::max(anchorAngle, angle), true);
            const auto hotAccent = colors.isLight ? accent.darker(0.12f) : accent.brighter(0.2f);
            g.setColour((hovered ? hotAccent : accent).withMultipliedAlpha(alpha));
            g.strokePath(valArc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Subtle drop shadow + beveled cap
        const auto cap = juce::Rectangle<float>(radius * 1.66f, radius * 1.66f).withCentre(centre);
        g.setColour((colors.isLight ? juce::Colour(0x28000000) : juce::Colour(0x66000000)).withMultipliedAlpha(alpha));
        g.fillEllipse(cap.translated(0.0f, 1.4f));

        const auto capTop = colors.isLight
            ? (hovered ? colors.elevated : colors.surface.brighter(0.04f))
            : (hovered ? colors.elevatedHover.brighter(0.10f) : colors.elevated.brighter(0.05f));
        const auto capBot = colors.isLight
            ? colors.canvas.darker(0.08f)
            : colors.bg.darker(0.12f);

        juce::ColourGradient grad(capTop,
                                  centre.x - radius * 0.35f, centre.y - radius * 0.4f,
                                  capBot,
                                  centre.x + radius * 0.5f, centre.y + radius * 0.55f, true);
        g.setGradientFill(grad);
        g.fillEllipse(cap);

        g.setColour(colors.borderStrong.withMultipliedAlpha(alpha));
        g.drawEllipse(cap, 1.2f);
        g.setColour((colors.isLight ? juce::Colours::white.withAlpha(0.65f) : colors.ink.withAlpha(0.16f)).withMultipliedAlpha(alpha));
        g.drawEllipse(cap.reduced(1.0f), 0.7f);

        // Pointer tick
        const float capR = cap.getWidth() * 0.5f;
        const auto inner = centre.getPointOnCircumference(capR * 0.28f, angle);
        const auto outer = centre.getPointOnCircumference(capR * 0.84f, angle);
        const auto ptrAccent = colors.isLight ? accent.darker(0.15f) : accent.brighter(0.25f);
        g.setColour((hovered ? ptrAccent : accent).withMultipliedAlpha(alpha));
        g.drawLine({ inner, outer }, 2.1f);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
        const float alpha = box.isEnabled() ? 1.0f : 0.45f;
        const bool hot = box.isMouseOver() || isButtonDown;
        const float r = std::clamp(cornerRadius * 0.67f, 2.0f, 8.0f);

        g.setColour(colors.canvas.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(area, r);
        g.setColour((hot ? colors.accentBorder : colors.borderStrong).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(area, r, 1.0f);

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
        g.setColour(colors.borderStrong);
        g.drawRect(0, 0, width, height, 1);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                           bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String&,
                           const juce::Drawable*, const juce::Colour* textColour) override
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
            g.setColour(colors.isLight ? colors.accentSoft : colors.elevated);
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
        }
        const juce::Colour baseCol = textColour != nullptr ? *textColour : colors.ink;
        const auto activeCol = isHighlighted ? (colors.isLight ? baseCol : baseCol.brighter(0.15f))
                                             : baseCol.withAlpha(0.92f);
        g.setColour(isActive ? activeCol : colors.textSec.withAlpha(0.45f));
        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        g.drawFittedText(text, r.reduced(16, 0), juce::Justification::centredLeft, 1);
        if (isTicked)
        {
            g.setColour(colors.warn);
            g.fillEllipse(static_cast<float>(r.getX() + 5), static_cast<float>(r.getCentreY() - 3), 6.0f, 6.0f);
        }
        if (hasSubMenu)
        {
            const float ax = static_cast<float>(r.getRight() - 8);
            const float ay = static_cast<float>(r.getCentreY());
            juce::Path p;
            p.startNewSubPath(ax - 2.0f, ay - 3.5f);
            p.lineTo(ax + 2.0f, ay);
            p.lineTo(ax - 2.0f, ay + 3.5f);
            g.strokePath(p, juce::PathStrokeType(1.4f));
        }
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool toggled = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.40f;
        const auto role = button.getComponentID();
        const float r = std::clamp(cornerRadius * 0.67f, 2.0f, 8.0f);

        juce::Colour accent = colors.warn;
        if (role == "purple") accent = colors.accent;
        else if (role == "cyan") accent = colors.audio;
        else if (role == "green") accent = colors.signal;
        else if (role == "red") accent = colors.crit;

        juce::Colour bg = toggled
            ? (colors.isLight ? accent.withAlpha(0.14f) : colors.canvas.interpolatedWith(colors.surface, 0.40f))
            : colors.elevated;
        if (shouldDrawButtonAsDown)
            bg = bg.darker(colors.isLight ? 0.12f : 0.18f);
        else if (shouldDrawButtonAsHighlighted)
            bg = colors.isLight ? (toggled ? accent.withAlpha(0.22f) : colors.elevatedHover) : bg.brighter(0.12f);

        g.setColour(bg.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(bounds, r);
        g.setColour((toggled ? accent.withAlpha(0.65f) : colors.borderStrong).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(bounds, r, 1.0f);

        if (toggled)
        {
            g.setColour(accent.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bounds.getX() + 6.0f, bounds.getBottom() - 2.4f,
                                   std::max(4.0f, bounds.getWidth() - 12.0f), 2.0f, 1.0f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool shouldDrawButtonAsHighlighted, bool) override
    {
        const bool toggled = button.getToggleState();
        const float alpha = button.isEnabled() ? 1.0f : 0.40f;
        const auto role = button.getComponentID();

        juce::Colour accent = colors.warn;
        if (role == "purple") accent = colors.accent;
        else if (role == "cyan") accent = colors.audio;
        else if (role == "green") accent = colors.signal;
        else if (role == "red") accent = colors.crit;

        const juce::Colour fg = toggled ? accent : (shouldDrawButtonAsHighlighted ? colors.ink : colors.ink.withAlpha(0.86f));
        g.setColour(fg.withMultipliedAlpha(alpha));
        const float fontSize = button.getHeight() <= 22 ? 10.2f : 11.0f;
        g.setFont(juce::Font(juce::FontOptions(fontSize, toggled || role == "pill" ? juce::Font::bold : juce::Font::plain)));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 1), juce::Justification::centred, 1);
    }

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override
    {
        if (thumbSize <= 0)
            return;
        juce::Rectangle<int> thumbBounds;
        if (isScrollbarVertical)
            thumbBounds = { x + 2, thumbStartPosition + 1, std::max(1, width - 4), std::max(1, thumbSize - 2) };
        else
            thumbBounds = { thumbStartPosition + 1, y + 2, std::max(1, thumbSize - 2), std::max(1, height - 4) };

        const float alpha = isMouseDown ? 0.85f : (isMouseOver ? 0.68f : 0.42f);
        g.setColour(colors.textSec.withAlpha(alpha));
        g.fillRoundedRectangle(thumbBounds.toFloat(), 3.0f);
    }

    void drawLabel(juce::Graphics& g, juce::Label& label) override
    {
        g.fillAll(label.findColour(juce::Label::backgroundColourId));
        if (!label.isBeingEdited())
        {
            const float alpha = label.isEnabled() ? 1.0f : 0.45f;
            const juce::Font font(getLabelFont(label));
            g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
            g.setFont(font);
            const auto textArea = getLabelBorderSize(label).subtractedFrom(label.getLocalBounds());
            g.drawFittedText(label.getText(), textArea, label.getJustificationType(),
                             std::max(1, static_cast<int>(static_cast<float>(textArea.getHeight()) / font.getHeight())),
                             label.getMinimumHorizontalScale());
        }
    }

private:
    workspace::PluginColours colors;
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
};

// =============================================================================
// Theme-Synced LED Toggle Switch
// =============================================================================
class AutomationClipEditor::LedToggle final : public juce::Component,
                                              public juce::SettableTooltipClient
{
public:
    LedToggle(const juce::String& labelText, juce::Colour activeColour,
              const workspace::PluginColours& initColours, bool isHeaderPill = false)
        : text(labelText), litColour(activeColour), colors(initColours), headerPill(isHeaderPill)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void applyColours(const workspace::PluginColours& c, juce::Colour activeColour)
    {
        colors = c;
        litColour = activeColour;
        repaint();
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

        if (headerPill)
        {
            const auto dotBox = juce::Rectangle<float>(16.0f, 16.0f).withCentre({ getWidth() * 0.5f, 12.0f });
            if (on)
            {
                g.setColour(litColour.withAlpha(0.24f * alpha));
                g.fillEllipse(dotBox.expanded(2.5f));
            }
            const auto offWell = colors.canvas;
            const auto onWell = colors.isLight ? litColour.darker(0.10f) : litColour.darker(0.45f);
            g.setColour((on ? onWell : offWell).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox);
            g.setColour(colors.borderStrong.withMultipliedAlpha(alpha));
            g.drawEllipse(dotBox, 1.4f);
            const auto offCore = hot ? colors.textSec : colors.borderStrong;
            const auto onCore = colors.isLight ? litColour.brighter(0.35f) : litColour.brighter(0.55f);
            g.setColour((on ? onCore : offCore).withMultipliedAlpha(alpha));
            g.fillEllipse(dotBox.reduced(4.0f));

            g.setColour((hot ? colors.ink : colors.textSec).withMultipliedAlpha(alpha));
            g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
            g.drawText(text, 0, 22, getWidth(), 12, juce::Justification::centred);
            return;
        }

        const auto dot = juce::Rectangle<float>(13.0f, 13.0f).withCentre({ 8.5f, getHeight() * 0.5f });
        if (on)
        {
            g.setColour(litColour.withAlpha(0.22f * alpha));
            g.fillEllipse(dot.expanded(2.0f));
        }
        const auto onHousing = colors.isLight ? litColour.darker(0.15f) : litColour.darker(0.55f);
        g.setColour((on ? onHousing : colors.canvas).withMultipliedAlpha(alpha));
        g.fillEllipse(dot);
        g.setColour((on ? litColour.withAlpha(0.85f) : (hot ? colors.textSec : colors.borderStrong)).withMultipliedAlpha(alpha));
        g.drawEllipse(dot, 1.3f);

        g.setColour((on ? litColour : colors.borderStrong).withMultipliedAlpha(alpha));
        g.fillEllipse(dot.reduced(4.0f));

        g.setColour((hot ? colors.ink : (on ? colors.ink : colors.textSec)).withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawFittedText(text, 20, 0, std::max(1, getWidth() - 21), getHeight(), juce::Justification::centredLeft, 1);
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!isEnabled() || !getLocalBounds().contains(e.getPosition()))
            return;
        on = !on;
        repaint();
        if (onClick)
            onClick();
    }

    std::function<void()> onClick;

private:
    juce::String text;
    juce::Colour litColour;
    workspace::PluginColours colors;
    bool headerPill { false };
    bool on { false };
    bool hovered { false };
};

// =============================================================================
// Theme-Synced Digital LCD Spinner (Root Note C5)
// =============================================================================
class AutomationClipEditor::LcdSpinner final : public juce::Component,
                                               public juce::SettableTooltipClient
{
public:
    LcdSpinner(int minVal, int maxVal, int initialVal,
               const workspace::PluginColours& initColours, float initRadius)
        : minV(minVal), maxV(maxVal), val(initialVal), colors(initColours), cornerRadius(initRadius)
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }

    void applyColours(const workspace::PluginColours& c, float radius)
    {
        colors = c;
        cornerRadius = radius;
        repaint();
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

    void setFormatter(std::function<juce::String(int)> fmt) { formatter = std::move(fmt); repaint(); }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        const float alpha = isEnabled() ? 1.0f : 0.45f;
        const float r = std::clamp(cornerRadius * 0.58f, 2.0f, 6.0f);
        const auto bg = hovered
            ? (colors.isLight ? colors.lcdBg.darker(0.06f) : colors.lcdBg.brighter(0.10f))
            : colors.lcdBg;
        g.setColour(bg.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(box, r);
        g.setColour(colors.borderStrong.withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(box.reduced(0.5f), r, 1.0f);

        g.setColour(colors.lcdText.withMultipliedAlpha(alpha));
        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        const juce::String text = formatter ? formatter(val) : juce::String(val);
        g.drawText(text, getLocalBounds(), juce::Justification::centred);
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!isEnabled())
            return;
        if (e.mods.isMiddleButtonDown())
        {
            setValue(defaultVal);
            return;
        }
        dragStartY = e.y;
        dragStartVal = val;
        dragChanged = false;
        if (onDragState)
            onDragState(true);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!isEnabled())
            return;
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
        if (onDragState)
            onDragState(false);
        if (dragChanged && onChange)
            onChange(val, true);
        dragChanged = false;
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        if (isEnabled())
            setValue(defaultVal);
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (!isEnabled())
            return;
        const int dir = wheel.deltaY > 0.0f ? 1 : (wheel.deltaY < 0.0f ? -1 : 0);
        if (dir != 0)
            setValue(val + dir);
    }

    int defaultVal { 60 };
    std::function<void(int, bool commit)> onChange;
    std::function<void(bool active)> onDragState;

private:
    int minV {}, maxV {}, val {};
    workspace::PluginColours colors;
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
    std::function<juce::String(int)> formatter;
    int dragStartY {}, dragStartVal {};
    bool dragChanged { false };
    bool hovered { false };
};

// =============================================================================
// Colour Swatch Button
// =============================================================================
class AutomationClipEditor::ColourSwatchButton final : public juce::Component,
                                                       public juce::SettableTooltipClient
{
public:
    ColourSwatchButton(const workspace::PluginColours& initColours, float initRadius)
        : colors(initColours), cornerRadius(initRadius), swatchColour(initColours.warn)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void applyColours(const workspace::PluginColours& c, float radius)
    {
        colors = c;
        cornerRadius = radius;
        repaint();
    }

    void setColour(juce::Colour c)
    {
        if (swatchColour != c)
        {
            swatchColour = c;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced(1.5f);
        const float alpha = isEnabled() ? 1.0f : 0.45f;
        const float rad = std::clamp(cornerRadius * 0.67f, 2.0f, 8.0f);
        g.setColour(colors.canvas.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(r, rad);
        g.setColour(swatchColour.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(r.reduced(3.0f), std::max(1.0f, rad - 1.5f));
        g.setColour((hovered ? colors.ink : colors.borderStrong).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(r, rad, 1.0f);
    }

    void mouseEnter(const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered = false; repaint(); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (isEnabled() && getLocalBounds().contains(e.getPosition()) && onClick)
            onClick();
    }

    std::function<void()> onClick;

private:
    workspace::PluginColours colors;
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
    juce::Colour swatchColour;
    bool hovered { false };
};

// =============================================================================
// Synchronized Mini-Spline Canvas
// =============================================================================
class AutomationClipEditor::SplineCanvas final : public juce::Component,
                                                 public juce::SettableTooltipClient
{
public:
    explicit SplineCanvas(AutomationClipEditor& ownerEditor)
        : owner(ownerEditor)
    {
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        setTooltip("Drag breakpoints, drag midpoint handles for tension, double-click tension to reset, right-click for curve type / insert, double-click node to delete.");
    }

    void setPlayhead(double localTick, bool playing, const AutomationTelemetry& telemetry)
    {
        playheadTick = localTick;
        isPlaying = playing;
        lastTelemetry = telemetry;
        repaint();
    }

    void cancelDrag()
    {
        dragMode = DragMode::none;
        dragNodeIdx = -1;
        dragSegEndIdx = -1;
    }

    void paint(juce::Graphics& g) override
    {
        const auto& c = owner.colors;
        const float rad = std::clamp(owner.cornerRadius * 0.83f, 2.0f, 10.0f);
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(c.canvas);
        g.fillRoundedRectangle(bounds, rad);

        const auto plot = plotRect();
        if (plot.getWidth() <= 4.0f || plot.getHeight() <= 4.0f)
            return;

        const auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
        {
            g.setColour(c.textSec);
            g.setFont(juce::Font(juce::FontOptions(11.5f)));
            g.drawText("Automation channel unavailable", plot, juce::Justification::centred);
            g.setColour(c.border);
            g.drawRoundedRectangle(bounds.reduced(0.5f), rad, 1.0f);
            return;
        }

        const auto& clip = *ch->automation;
        const double spanTicks = static_cast<double>(computeSpanTicks(clip));
        const juce::Colour clipCol(clip.colourArgb);

        // Min..Max range band indicator
        const float minY = yForValue(std::clamp(clip.minRange, 0.0, 1.0), plot);
        const float maxY = yForValue(std::clamp(clip.maxRange, 0.0, 1.0), plot);
        const float bandTop = std::min(minY, maxY);
        const float bandH = std::abs(minY - maxY);
        if (bandH > 1.0f)
        {
            g.setColour(clipCol.withAlpha(c.isLight ? 0.08f : 0.05f));
            g.fillRect(plot.getX(), bandTop, plot.getWidth(), bandH);
        }

        // Horizontal grid (25%, 50%, 75%)
        g.setColour(c.border.withAlpha(c.isLight ? 0.45f : 0.35f));
        for (double v : { 0.25, 0.5, 0.75 })
        {
            const float gy = yForValue(v, plot);
            g.drawHorizontalLine(static_cast<int>(gy), plot.getX(), plot.getRight());
        }

        // Vertical beat/bar grid
        const int totalBeats = std::max(1, static_cast<int>(std::ceil(spanTicks / static_cast<double>(ticksPerBeat))));
        const int beatStep = totalBeats > 32 ? 4 : (totalBeats > 16 ? 2 : 1);
        for (int b = 0; b <= totalBeats; b += beatStep)
        {
            const double t = static_cast<double>(b) * static_cast<double>(ticksPerBeat);
            if (t > spanTicks)
                break;
            const float gx = xForTick(t, spanTicks, plot);
            const bool isBar = (b % 4 == 0);
            g.setColour(isBar ? c.border.withAlpha(c.isLight ? 0.78f : 0.65f)
                              : c.border.withAlpha(c.isLight ? 0.38f : 0.28f));
            g.drawVerticalLine(static_cast<int>(gx), plot.getY(), plot.getBottom());
        }

        // Spline path + shaded area
        const int samples = std::clamp(static_cast<int>(plot.getWidth()), 64, 1024);
        if (!clip.nodes.empty())
        {
            juce::Path splinePath;
            juce::Path fillPath;
            for (int i = 0; i <= samples; ++i)
            {
                const double frac = static_cast<double>(i) / static_cast<double>(samples);
                const double tick = frac * spanTicks;
                const double raw = evaluateRawSpline(clip.nodes, tick);
                const float px = plot.getX() + static_cast<float>(frac) * plot.getWidth();
                const float py = yForValue(raw, plot);
                if (i == 0)
                {
                    splinePath.startNewSubPath(px, py);
                    fillPath.startNewSubPath(px, plot.getBottom());
                    fillPath.lineTo(px, py);
                }
                else
                {
                    splinePath.lineTo(px, py);
                    fillPath.lineTo(px, py);
                }
            }
            fillPath.lineTo(plot.getRight(), plot.getBottom());
            fillPath.closeSubPath();

            juce::ColourGradient areaGrad(clipCol.withAlpha(0.24f), 0.0f, plot.getY(),
                                          clipCol.withAlpha(0.03f), 0.0f, plot.getBottom(), false);
            g.setGradientFill(areaGrad);
            g.fillPath(fillPath);

            g.setColour(clipCol);
            g.strokePath(splinePath, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Dashed accent LFO overlay when LFO enabled
            if (clip.lfo.enabled)
            {
                juce::Path lfoPath;
                const int lfoSamples = std::min(samples * 2, 720);
                for (int i = 0; i <= lfoSamples; ++i)
                {
                    const double frac = static_cast<double>(i) / static_cast<double>(lfoSamples);
                    const double tick = frac * spanTicks;
                    const double raw = evaluateRawSpline(clip.nodes, tick);
                    const double localBeats = tick / static_cast<double>(ticksPerBeat);
                    const double lfoVal = evaluateClipLfo(clip.lfo, localBeats);
                    const double level = std::clamp(clip.lfo.level, -1.0, 1.0);
                    double combined = raw;
                    if (clip.lfo.mode == LfoCombinerMode::multiply)
                        combined = raw * (1.0 + lfoVal * level);
                    else
                        combined = raw + lfoVal * level * 0.5;
                    combined = std::clamp(combined, 0.0, 1.0);

                    const float px = plot.getX() + static_cast<float>(frac) * plot.getWidth();
                    const float py = yForValue(combined, plot);
                    if (i == 0)
                        lfoPath.startNewSubPath(px, py);
                    else
                        lfoPath.lineTo(px, py);
                }

                juce::Path dashed;
                const float dashLengths[2] { 5.0f, 3.5f };
                juce::PathStrokeType(1.6f).createDashedStroke(dashed, lfoPath, dashLengths, 2);
                g.setColour(c.accent.withAlpha(0.92f));
                g.fillPath(dashed);
            }
        }

        // Midpoint tension handles
        for (std::size_t i = 1; i < clip.nodes.size(); ++i)
        {
            const auto& n0 = clip.nodes[i - 1];
            const auto& n1 = clip.nodes[i];
            if (n1.curve == CurveType::hold || n1.tick <= n0.tick)
                continue;
            const auto pt = tensionHandlePos(clip, i, spanTicks, plot);
            const bool hot = (dragMode == DragMode::tension && dragSegEndIdx == static_cast<int>(i))
                || (hoverTensionIdx == static_cast<int>(i));
            const float r = hot ? 4.4f : 3.3f;
            g.setColour(c.canvas);
            g.fillEllipse(pt.x - r, pt.y - r, r * 2.0f, r * 2.0f);
            g.setColour(hot ? c.audio : clipCol.withAlpha(0.85f));
            g.drawEllipse(pt.x - r, pt.y - r, r * 2.0f, r * 2.0f, hot ? 1.8f : 1.3f);
        }

        // Breakpoint node circles
        for (std::size_t i = 0; i < clip.nodes.size(); ++i)
        {
            const auto& n = clip.nodes[i];
            const float nx = xForTick(static_cast<double>(n.tick), spanTicks, plot);
            const float ny = yForValue(n.value, plot);
            const bool hot = (dragMode == DragMode::node && dragNodeIdx == static_cast<int>(i))
                || (hoverNodeIdx == static_cast<int>(i));
            const float r = hot ? 5.6f : 4.3f;

            if (hot)
            {
                g.setColour(clipCol.withAlpha(0.28f));
                g.fillEllipse(nx - r - 3.0f, ny - r - 3.0f, (r + 3.0f) * 2.0f, (r + 3.0f) * 2.0f);
            }
            g.setColour(c.canvas);
            g.fillEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f);
            g.setColour(hot ? (c.isLight ? c.ink : juce::Colours::white) : clipCol);
            g.drawEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f, 1.8f);
        }

        // Live playhead cursor
        if (playheadTick >= 0.0)
        {
            const double wrappedTick = std::fmod(playheadTick, std::max(1.0, spanTicks));
            const float cx = xForTick(wrappedTick, spanTicks, plot);
            g.setColour(c.audio.withAlpha(isPlaying ? 0.90f : 0.45f));
            g.drawVerticalLine(static_cast<int>(cx), plot.getY(), plot.getBottom());

            const double activeVal = (isPlaying && lastTelemetry.active)
                ? lastTelemetry.combined
                : evaluateAutomationClip(clip, wrappedTick).combined;
            const float cy = yForValue(activeVal, plot);
            g.setColour(c.audio);
            g.fillEllipse(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f);
            g.setColour(c.canvas);
            g.drawEllipse(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f, 1.2f);
        }

        // Range & length caption overlay
        g.setColour(c.textSec.withAlpha(0.80f));
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        const double bars = spanTicks / static_cast<double>(ticksPerBar);
        const juce::String info = juce::String(bars, bars == std::floor(bars) ? 0 : 1) + " BARS  •  "
            + juce::String(static_cast<int>(clip.nodes.size())) + " PTS";
        g.drawText(info, plot.reduced(4.0f, 2.0f), juce::Justification::topRight);

        g.setColour(c.border);
        g.drawRoundedRectangle(bounds.reduced(0.5f), rad, 1.0f);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        updateHover(e.position);
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hoverNodeIdx = -1;
        hoverTensionIdx = -1;
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
            return;
        auto& clip = *ch->automation;
        const auto plot = plotRect();
        const double spanTicks = static_cast<double>(computeSpanTicks(clip));

        const int nodeHit = hitNode(clip, e.position, spanTicks, plot);
        const int tensionHit = (nodeHit < 0) ? hitTensionHandle(clip, e.position, spanTicks, plot) : -1;

        if (e.mods.isPopupMenu())
        {
            if (nodeHit >= 0)
            {
                showNodeContextMenu(nodeHit, e.getScreenPosition());
                return;
            }
            const int segEnd = segmentAtX(clip, e.position.x, spanTicks, plot);
            showCanvasContextMenu(e.position, segEnd, spanTicks, plot, e.getScreenPosition());
            return;
        }

        if (nodeHit >= 0)
        {
            dragMode = DragMode::node;
            dragNodeIdx = nodeHit;
            dragStartPos = e.position;
            dragStartNode = clip.nodes[static_cast<std::size_t>(nodeHit)];
            owner.dragging = true;
            owner.showReadout("NODE " + juce::String(nodeHit + 1), formatPct(dragStartNode.value));
            repaint();
            return;
        }

        if (tensionHit >= 1)
        {
            dragMode = DragMode::tension;
            dragSegEndIdx = tensionHit;
            dragStartPos = e.position;
            dragStartTension = clip.nodes[static_cast<std::size_t>(tensionHit)].tension;
            owner.dragging = true;
            owner.showReadout("TENSION", juce::String(static_cast<int>(std::llround(dragStartTension * 100.0))) + "%");
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation || dragMode == DragMode::none)
            return;
        auto& clip = *ch->automation;
        const auto plot = plotRect();
        const double spanTicks = static_cast<double>(computeSpanTicks(clip));

        if (dragMode == DragMode::node && juce::isPositiveAndBelow(dragNodeIdx, static_cast<int>(clip.nodes.size())))
        {
            auto& node = clip.nodes[static_cast<std::size_t>(dragNodeIdx)];
            const Tick minTick = dragNodeIdx == 0
                ? 0
                : std::min(clip.nodes[static_cast<std::size_t>(dragNodeIdx - 1)].tick + 1,
                           dragNodeIdx + 1 < static_cast<int>(clip.nodes.size())
                               ? clip.nodes[static_cast<std::size_t>(dragNodeIdx + 1)].tick
                               : timelineLimit);
            const Tick maxTick = (dragNodeIdx + 1 < static_cast<int>(clip.nodes.size()))
                ? std::max(minTick, clip.nodes[static_cast<std::size_t>(dragNodeIdx + 1)].tick - 1)
                : std::max<Tick>(minTick, static_cast<Tick>(std::llround(spanTicks)));

            double rawTick = tickForX(e.position.x, spanTicks, plot);
            if (e.mods.isShiftDown())
                rawTick = std::round(rawTick / static_cast<double>(ticksPerStep)) * static_cast<double>(ticksPerStep);
            const Tick clampedTick = std::clamp<Tick>(static_cast<Tick>(std::llround(rawTick)), minTick, maxTick);

            double newVal = 0.0;
            if (e.mods.isCtrlDown())
            {
                const double dy = static_cast<double>(dragStartPos.y - e.position.y) / std::max(1.0, static_cast<double>(plot.getHeight()) * 4.0);
                newVal = std::clamp(dragStartNode.value + dy, 0.0, 1.0);
            }
            else
            {
                newVal = valueForY(e.position.y, plot);
            }

            node.tick = clampedTick;
            node.value = newVal;
            owner.showReadout("NODE " + juce::String(dragNodeIdx + 1),
                              formatPct(node.value) + " @ " + juce::String(toBeats(node.tick), 2) + " bt");
            owner.emitEdit(false);
            repaint();
        }
        else if (dragMode == DragMode::tension && dragSegEndIdx >= 1
                 && juce::isPositiveAndBelow(dragSegEndIdx, static_cast<int>(clip.nodes.size())))
        {
            const auto& n0 = clip.nodes[static_cast<std::size_t>(dragSegEndIdx - 1)];
            auto& n1 = clip.nodes[static_cast<std::size_t>(dragSegEndIdx)];
            const double sign = (n1.value >= n0.value) ? 1.0 : -1.0;
            const double sens = e.mods.isCtrlDown() ? 260.0 : 90.0;
            const double delta = sign * static_cast<double>(e.position.y - dragStartPos.y) / sens;
            n1.tension = std::clamp(dragStartTension + delta, -1.0, 1.0);
            owner.showReadout("TENSION", juce::String(static_cast<int>(std::llround(n1.tension * 100.0))) + "%");
            owner.emitEdit(false);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragMode != DragMode::none)
        {
            cancelDrag();
            owner.dragging = false;
            owner.emitEdit(true);
            owner.updateIdleReadout();
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
            return;
        auto& clip = *ch->automation;
        const auto plot = plotRect();
        const double spanTicks = static_cast<double>(computeSpanTicks(clip));

        const int nodeHit = hitNode(clip, e.position, spanTicks, plot);
        if (nodeHit >= 0)
        {
            if (clip.nodes.size() > 1)
            {
                clip.nodes.erase(clip.nodes.begin() + nodeHit);
                cancelDrag();
                owner.dragging = false;
                owner.showReadout("NODE", "DELETED");
                owner.emitEdit(true);
                repaint();
            }
            return;
        }

        const int tensionHit = hitTensionHandle(clip, e.position, spanTicks, plot);
        if (tensionHit >= 1)
        {
            clip.nodes[static_cast<std::size_t>(tensionHit)].tension = 0.0;
            cancelDrag();
            owner.dragging = false;
            owner.showReadout("TENSION", "RESET 0%");
            owner.emitEdit(true);
            repaint();
            return;
        }

        insertNodeAt(e.position, spanTicks, plot);
    }

private:
    enum class DragMode { none, node, tension };

    juce::Rectangle<float> plotRect() const noexcept
    {
        return getLocalBounds().toFloat().reduced(10.0f, 9.0f);
    }

    static Tick computeSpanTicks(const AutomationClipData& clip) noexcept
    {
        Tick maxTick = clip.lengthTicks > 0 ? clip.lengthTicks : 4 * ticksPerBar;
        for (const auto& n : clip.nodes)
            maxTick = std::max(maxTick, n.tick);
        return std::max<Tick>(1, maxTick);
    }

    static float xForTick(double tick, double spanTicks, const juce::Rectangle<float>& plot) noexcept
    {
        const double norm = std::clamp(tick / std::max(1.0, spanTicks), 0.0, 1.0);
        return plot.getX() + static_cast<float>(norm) * plot.getWidth();
    }

    static float yForValue(double value, const juce::Rectangle<float>& plot) noexcept
    {
        const double v = std::clamp(value, 0.0, 1.0);
        return plot.getBottom() - static_cast<float>(v) * plot.getHeight();
    }

    static double tickForX(float x, double spanTicks, const juce::Rectangle<float>& plot) noexcept
    {
        const double norm = std::clamp((static_cast<double>(x) - plot.getX()) / std::max(1.0, static_cast<double>(plot.getWidth())), 0.0, 1.0);
        return norm * spanTicks;
    }

    static double valueForY(float y, const juce::Rectangle<float>& plot) noexcept
    {
        const double norm = (static_cast<double>(plot.getBottom()) - y) / std::max(1.0, static_cast<double>(plot.getHeight()));
        return std::clamp(norm, 0.0, 1.0);
    }

    static juce::Point<float> tensionHandlePos(const AutomationClipData& clip, std::size_t segEndIdx,
                                               double spanTicks, const juce::Rectangle<float>& plot) noexcept
    {
        const auto& n0 = clip.nodes[segEndIdx - 1];
        const auto& n1 = clip.nodes[segEndIdx];
        const double midTick = 0.5 * (static_cast<double>(n0.tick) + static_cast<double>(n1.tick));
        const double midVal = evaluateRawSpline(clip.nodes, midTick);
        return { xForTick(midTick, spanTicks, plot), yForValue(midVal, plot) };
    }

    static int hitNode(const AutomationClipData& clip, juce::Point<float> pos,
                       double spanTicks, const juce::Rectangle<float>& plot) noexcept
    {
        int best = -1;
        float bestDist = 9.0f;
        for (std::size_t i = 0; i < clip.nodes.size(); ++i)
        {
            const juce::Point<float> np(xForTick(static_cast<double>(clip.nodes[i].tick), spanTicks, plot),
                                        yForValue(clip.nodes[i].value, plot));
            const float d = np.getDistanceFrom(pos);
            if (d <= bestDist)
            {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    static int hitTensionHandle(const AutomationClipData& clip, juce::Point<float> pos,
                                double spanTicks, const juce::Rectangle<float>& plot) noexcept
    {
        int best = -1;
        float bestDist = 9.0f;
        for (std::size_t i = 1; i < clip.nodes.size(); ++i)
        {
            const auto& n0 = clip.nodes[i - 1];
            const auto& n1 = clip.nodes[i];
            if (n1.curve == CurveType::hold || n1.tick <= n0.tick)
                continue;
            const auto tp = tensionHandlePos(clip, i, spanTicks, plot);
            const float d = tp.getDistanceFrom(pos);
            if (d <= bestDist)
            {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    static int segmentAtX(const AutomationClipData& clip, float x, double spanTicks,
                          const juce::Rectangle<float>& plot) noexcept
    {
        if (clip.nodes.size() < 2)
            return -1;
        const double tick = tickForX(x, spanTicks, plot);
        for (std::size_t i = 1; i < clip.nodes.size(); ++i)
            if (tick <= static_cast<double>(clip.nodes[i].tick))
                return static_cast<int>(i);
        return static_cast<int>(clip.nodes.size() - 1);
    }

    void updateHover(juce::Point<float> pos)
    {
        const auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
            return;
        const auto& clip = *ch->automation;
        const auto plot = plotRect();
        const double spanTicks = static_cast<double>(computeSpanTicks(clip));

        const int nextNode = hitNode(clip, pos, spanTicks, plot);
        const int nextTens = (nextNode < 0) ? hitTensionHandle(clip, pos, spanTicks, plot) : -1;
        if (nextNode != hoverNodeIdx || nextTens != hoverTensionIdx)
        {
            hoverNodeIdx = nextNode;
            hoverTensionIdx = nextTens;
            if (hoverNodeIdx >= 0)
            {
                setMouseCursor(juce::MouseCursor::PointingHandCursor);
                owner.showReadout("NODE " + juce::String(hoverNodeIdx + 1),
                                  formatPct(clip.nodes[static_cast<std::size_t>(hoverNodeIdx)].value));
            }
            else if (hoverTensionIdx >= 1)
            {
                setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
                owner.showReadout("CURVE", curveTypeName(clip.nodes[static_cast<std::size_t>(hoverTensionIdx)].curve));
            }
            else
            {
                setMouseCursor(juce::MouseCursor::CrosshairCursor);
                if (!owner.dragging)
                    owner.updateIdleReadout();
            }
            repaint();
        }
    }

    void insertNodeAt(juce::Point<float> pos, double spanTicks, const juce::Rectangle<float>& plot)
    {
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
            return;
        auto& nodes = ch->automation->nodes;
        if (nodes.size() >= static_cast<std::size_t>(maxAutomationNodes))
            return;

        const Tick tick = std::clamp<Tick>(static_cast<Tick>(std::llround(tickForX(pos.x, spanTicks, plot))), 0, timelineLimit);
        const double val = valueForY(pos.y, plot);
        const auto it = std::upper_bound(nodes.begin(), nodes.end(), tick,
                                         [](Tick t, const AutomationNode& n) { return t < n.tick; });
        const CurveType inheritedCurve = (it != nodes.end()) ? it->curve : CurveType::singleCurve;
        nodes.insert(it, AutomationNode { tick, val, 0.0, inheritedCurve });

        owner.showReadout("NODE", "INSERTED @ " + formatPct(val));
        owner.emitEdit(true);
        repaint();
    }

    void showNodeContextMenu(int nodeIdx, juce::Point<int> screenPos)
    {
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation || !juce::isPositiveAndBelow(nodeIdx, static_cast<int>(ch->automation->nodes.size())))
            return;
        juce::PopupMenu menu;
        menu.addItem(1, "Delete point", ch->automation->nodes.size() > 1);
        menu.addSeparator();
        menu.addItem(2, "Set value to 100%");
        menu.addItem(3, "Set value to 50%");
        menu.addItem(4, "Set value to 0%");

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<AutomationClipEditor>(&owner), nodeIdx](int choice)
            {
                if (!safe || choice == 0)
                    return;
                auto* chPtr = safe->findClipChannel();
                if (chPtr == nullptr || !chPtr->automation)
                    return;
                auto& nodes = chPtr->automation->nodes;
                if (!juce::isPositiveAndBelow(nodeIdx, static_cast<int>(nodes.size())))
                    return;
                if (choice == 1 && nodes.size() > 1)
                    nodes.erase(nodes.begin() + nodeIdx);
                else if (choice == 2)
                    nodes[static_cast<std::size_t>(nodeIdx)].value = 1.0;
                else if (choice == 3)
                    nodes[static_cast<std::size_t>(nodeIdx)].value = 0.5;
                else if (choice == 4)
                    nodes[static_cast<std::size_t>(nodeIdx)].value = 0.0;
                safe->emitEdit(true);
                safe->repaint();
            });
    }

    void showCanvasContextMenu(juce::Point<float> localPos, int segEndIdx, double spanTicks,
                               const juce::Rectangle<float>& plot, juce::Point<int> screenPos)
    {
        auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation)
            return;
        const auto& nodes = ch->automation->nodes;

        juce::PopupMenu menu;
        menu.addItem(100, "Insert point here", nodes.size() < static_cast<std::size_t>(maxAutomationNodes));
        if (segEndIdx >= 1 && juce::isPositiveAndBelow(segEndIdx, static_cast<int>(nodes.size())))
        {
            menu.addSeparator();
            const auto currentCurve = nodes[static_cast<std::size_t>(segEndIdx)].curve;
            for (int c = 0; c <= static_cast<int>(CurveType::smooth); ++c)
            {
                const auto ct = static_cast<CurveType>(c);
                menu.addItem(200 + c, curveTypeName(ct), true, ct == currentCurve);
            }
            menu.addSeparator();
            menu.addItem(101, "Reset segment tension");
        }

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<AutomationClipEditor>(&owner), localPos, segEndIdx, spanTicks, plot](int choice)
            {
                if (!safe || choice == 0 || !safe->splineCanvas)
                    return;
                auto* chPtr = safe->findClipChannel();
                if (chPtr == nullptr || !chPtr->automation)
                    return;
                if (choice == 100)
                {
                    safe->splineCanvas->insertNodeAt(localPos, spanTicks, plot);
                    return;
                }
                auto& clipNodes = chPtr->automation->nodes;
                if (!juce::isPositiveAndBelow(segEndIdx, static_cast<int>(clipNodes.size())) || segEndIdx < 1)
                    return;
                if (choice == 101)
                {
                    clipNodes[static_cast<std::size_t>(segEndIdx)].tension = 0.0;
                    safe->showReadout("TENSION", "RESET 0%");
                    safe->emitEdit(true);
                    safe->splineCanvas->repaint();
                }
                else if (choice >= 200 && choice <= 200 + static_cast<int>(CurveType::smooth))
                {
                    const auto ct = static_cast<CurveType>(choice - 200);
                    clipNodes[static_cast<std::size_t>(segEndIdx)].curve = ct;
                    safe->showReadout("CURVE", curveTypeName(ct));
                    safe->emitEdit(true);
                    safe->splineCanvas->repaint();
                }
            });
    }

    AutomationClipEditor& owner;
    double playheadTick { -1.0 };
    bool isPlaying { false };
    AutomationTelemetry lastTelemetry {};

    DragMode dragMode { DragMode::none };
    int dragNodeIdx { -1 };
    int dragSegEndIdx { -1 };
    int hoverNodeIdx { -1 };
    int hoverTensionIdx { -1 };
    juce::Point<float> dragStartPos;
    AutomationNode dragStartNode {};
    double dragStartTension { 0.0 };
};

// =============================================================================
// Target Links ListBoxModel (1-to-N Fan-Out Rows with Live Green Meters)
// =============================================================================
class AutomationClipEditor::TargetLinksModel final : public juce::ListBoxModel
{
public:
    explicit TargetLinksModel(AutomationClipEditor& ownerEditor)
        : owner(ownerEditor)
    {}

    int getNumRows() override
    {
        const auto* ch = owner.findClipChannel();
        return (ch != nullptr && ch->automation) ? static_cast<int>(ch->automation->targets.size()) : 0;
    }

    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override
    {
        const auto* ch = owner.findClipChannel();
        if (ch == nullptr || !ch->automation || !juce::isPositiveAndBelow(rowNumber, static_cast<int>(ch->automation->targets.size())))
            return;

        const auto& c = owner.colors;
        const float rad = std::clamp(owner.cornerRadius * 0.67f, 2.0f, 8.0f);
        const auto& link = ch->automation->targets[static_cast<std::size_t>(rowNumber)];
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(2.0f, 1.5f);

        const auto rowBg = rowIsSelected
            ? (c.isLight ? c.warnSoft : c.elevated)
            : c.surface.interpolatedWith(c.canvas, 0.50f);
        g.setColour(rowBg);
        g.fillRoundedRectangle(bounds, rad);
        g.setColour(rowIsSelected ? c.warn.withAlpha(0.70f) : c.border);
        g.drawRoundedRectangle(bounds, rad, 1.0f);

        if (rowIsSelected)
        {
            g.setColour(c.warn);
            g.fillRoundedRectangle(bounds.getX() + 1.0f, bounds.getY() + 4.0f, 3.0f, bounds.getHeight() - 8.0f, 1.5f);
        }

        // Right-side live meter + % readout
        const float meterSectionW = std::min(155.0f, bounds.getWidth() * 0.36f);
        auto rightArea = bounds.withLeft(bounds.getRight() - meterSectionW).reduced(6.0f, 5.0f);
        auto pctArea = rightArea.removeFromRight(46.0f);
        auto barArea = rightArea.withHeight(8.0f).withCentre(rightArea.getCentre());

        double outVal = 0.0;
        if (juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.liveTargetOutputs.size())))
            outVal = owner.liveTargetOutputs[static_cast<std::size_t>(rowNumber)];
        outVal = std::clamp(std::isfinite(outVal) ? outVal : 0.0, 0.0, 1.0);

        g.setColour(c.canvas);
        g.fillRoundedRectangle(barArea, 3.0f);
        g.setColour(c.borderStrong.withAlpha(0.55f));
        g.drawRoundedRectangle(barArea, 3.0f, 0.8f);

        const float fillW = std::max(0.0f, (barArea.getWidth() - 2.0f) * static_cast<float>(outVal));
        if (fillW > 0.5f)
        {
            g.setColour(owner.livePlaying && owner.liveTelemetry.active ? c.signal : c.signal.withAlpha(0.50f));
            g.fillRoundedRectangle(barArea.getX() + 1.0f, barArea.getY() + 1.0f, fillW, barArea.getHeight() - 2.0f, 2.0f);
        }

        g.setColour(owner.livePlaying && owner.liveTelemetry.active ? c.signal : c.ink.withAlpha(0.82f));
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawFittedText(juce::String(outVal * 100.0, 1) + "%", pctArea.toNearestInt(), juce::Justification::centredRight, 1);

        // Left-side target name & formula
        auto textArea = bounds.withRight(rightArea.getX() - 6.0f).reduced(10.0f, 3.0f).toNearestInt();
        auto topLine = textArea.removeFromTop(17);
        const juce::String name = resolveTargetDisplayName(owner.project, link.target);
        g.setColour(c.ink);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        g.drawFittedText(name, topLine, juce::Justification::centredLeft, 1);

        g.setColour(c.textSec);
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        const juce::String sub = "Formula: " + link.formula + "   •   Smooth: " + juce::String(link.smoothingMs, 0) + " ms";
        g.drawFittedText(sub, textArea, juce::Justification::centredLeft, 1);
    }

    void selectedRowsChanged(int lastRowSelected) override
    {
        owner.selectedTargetIndex = lastRowSelected;
        owner.updateToolbarState();
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        owner.openMappingFormulaDialog(row);
    }

private:
    AutomationClipEditor& owner;
};

// =============================================================================
// MappingFormulaDialog (Modal-Free Owned DocumentWindow with Live Transfer Plot)
// =============================================================================
class AutomationClipEditor::MappingFormulaWindow final : public juce::DocumentWindow
{
public:
    class Content final : public juce::Component
    {
    public:
        Content(AutomationClipEditor& ownerEditor, int linkIdx, const juce::String& targetName,
                const juce::String& initialFormula, float initialSmoothingMs,
                const workspace::PluginColours& initColours, float initRadius)
            : safeOwner(&ownerEditor), linkIndex(linkIdx), colors(initColours), cornerRadius(initRadius)
        {
            look = std::make_unique<ClipLookAndFeel>();
            look->applyColours(colors, cornerRadius);
            setLookAndFeel(look.get());

            initSmallLabel(targetLbl, targetName, colors.ink, juce::Justification::centredLeft, 12.0f);
            initSmallLabel(presetLbl, "Preset", colors.textSec, juce::Justification::centredLeft, 10.5f);
            initSmallLabel(formulaLbl, "Mapping Formula", colors.textSec, juce::Justification::centredLeft, 10.5f);
            initSmallLabel(smoothLbl, "De-zipper Smoothing (ms)", colors.textSec, juce::Justification::centredLeft, 10.5f);
            initSmallLabel(statusBadge, "VALID", colors.signal, juce::Justification::centredRight, 10.5f);
            for (auto* l : { &targetLbl, &presetLbl, &formulaLbl, &smoothLbl, &statusBadge })
                addAndMakeVisible(*l);

            presetCombo.addItem("Input", 1);
            presetCombo.addItem("1 - Input", 2);
            presetCombo.addItem("Input * 0.5", 3);
            presetCombo.addItem("Tension(Input, 0.5)", 4);
            presetCombo.addItem("Int(Input * 6) / 5", 5);
            presetCombo.addItem("Sin(Input * Pi)", 6);
            presetCombo.setTextWhenNothingSelected("Choose formula preset...");
            presetCombo.onChange = [this]
            {
                const int id = presetCombo.getSelectedId();
                if (id > 0)
                    formulaEditor.setText(presetCombo.getText(), true);
            };
            addAndMakeVisible(presetCombo);

            formulaEditor.setMultiLine(false);
            formulaEditor.setReturnKeyStartsNewLine(false);
            formulaEditor.setFont(juce::Font(juce::FontOptions(12.5f)));
            formulaEditor.setText(initialFormula.isNotEmpty() ? initialFormula : "Input", false);
            formulaEditor.onTextChange = [this] { compileAndValidate(); };
            formulaEditor.onReturnKey = [this] { applyAndClose(); };
            addAndMakeVisible(formulaEditor);

            smoothSlider.setSliderStyle(juce::Slider::LinearHorizontal);
            smoothSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
            smoothSlider.setRange(0.0, 250.0, 0.5);
            smoothSlider.setValue(std::clamp(static_cast<double>(initialSmoothingMs), 0.0, 250.0), juce::dontSendNotification);
            smoothSlider.setTextValueSuffix(" ms");
            addAndMakeVisible(smoothSlider);

            applyBtn.setComponentID("green");
            applyBtn.onClick = [this] { applyAndClose(); };
            cancelBtn.onClick = [this]
            {
                const auto ownerPtr = safeOwner;
                if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
                    w->setVisible(false);
                juce::MessageManager::callAsync([ownerPtr]
                {
                    if (ownerPtr)
                        ownerPtr->closeMappingFormulaDialog();
                });
            };
            addAndMakeVisible(applyBtn);
            addAndMakeVisible(cancelBtn);

            applyColours(initColours, initRadius);
            compileAndValidate();
            setSize(450, 410);
        }

        ~Content() override
        {
            presetCombo.setLookAndFeel(nullptr);
            applyBtn.setLookAndFeel(nullptr);
            cancelBtn.setLookAndFeel(nullptr);
            setLookAndFeel(nullptr);
        }

        void applyColours(const workspace::PluginColours& c, float radius)
        {
            colors = c;
            cornerRadius = radius;
            look->applyColours(c, radius);

            targetLbl.setColour(juce::Label::textColourId, c.ink);
            presetLbl.setColour(juce::Label::textColourId, c.textSec);
            formulaLbl.setColour(juce::Label::textColourId, c.textSec);
            smoothLbl.setColour(juce::Label::textColourId, c.textSec);
            statusBadge.setColour(juce::Label::textColourId, compiledOk ? c.signal : c.crit);

            formulaEditor.setColour(juce::TextEditor::backgroundColourId, c.canvas);
            formulaEditor.setColour(juce::TextEditor::textColourId, c.ink);
            formulaEditor.setColour(juce::TextEditor::outlineColourId, c.borderStrong);
            formulaEditor.setColour(juce::TextEditor::focusedOutlineColourId, c.audio);
            formulaEditor.applyColourToAllText(c.ink);

            smoothSlider.setColour(juce::Slider::trackColourId, c.audio);
            smoothSlider.setColour(juce::Slider::thumbColourId, c.warn);
            smoothSlider.setColour(juce::Slider::backgroundColourId, c.canvas);
            smoothSlider.setColour(juce::Slider::textBoxTextColourId, c.ink);
            smoothSlider.setColour(juce::Slider::textBoxBackgroundColourId, c.canvas);
            smoothSlider.setColour(juce::Slider::textBoxOutlineColourId, c.borderStrong);

            sendLookAndFeelChange();
            repaint();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(colors.bg);
            if (!plotBounds.isEmpty())
            {
                const float rad = std::clamp(cornerRadius * 0.83f, 2.0f, 10.0f);
                const auto pf = plotBounds.toFloat();
                g.setColour(colors.canvas);
                g.fillRoundedRectangle(pf, rad);

                const auto inner = pf.reduced(10.0f);
                g.setColour(colors.border.withAlpha(colors.isLight ? 0.48f : 0.35f));
                for (int i = 1; i < 4; ++i)
                {
                    const float f = static_cast<float>(i) * 0.25f;
                    g.drawHorizontalLine(static_cast<int>(inner.getBottom() - f * inner.getHeight()), inner.getX(), inner.getRight());
                    g.drawVerticalLine(static_cast<int>(inner.getX() + f * inner.getWidth()), inner.getY(), inner.getBottom());
                }

                // Identity diagonal reference
                juce::Path diag;
                diag.startNewSubPath(inner.getBottomLeft());
                diag.lineTo(inner.getTopRight());
                juce::Path dashed;
                const float dashes[2] { 4.0f, 4.0f };
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, diag, dashes, 2);
                g.setColour(colors.textSec.withAlpha(0.35f));
                g.fillPath(dashed);

                // Transfer curve
                if (compiledOk && bytecode.valid)
                {
                    juce::Path curve;
                    const int steps = std::max(64, static_cast<int>(inner.getWidth()));
                    for (int i = 0; i <= steps; ++i)
                    {
                        const double x = static_cast<double>(i) / static_cast<double>(steps);
                        const double y = std::clamp(bytecode.evaluate(x), 0.0, 1.0);
                        const float px = inner.getX() + static_cast<float>(x) * inner.getWidth();
                        const float py = inner.getBottom() - static_cast<float>(y) * inner.getHeight();
                        if (i == 0)
                            curve.startNewSubPath(px, py);
                        else
                            curve.lineTo(px, py);
                    }
                    g.setColour(colors.audio);
                    g.strokePath(curve, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }

                g.setColour(colors.textSec.withAlpha(0.75f));
                g.setFont(juce::Font(juce::FontOptions(9.5f)));
                g.drawText("0", inner.toNearestInt(), juce::Justification::bottomLeft);
                g.drawText("1", inner.toNearestInt(), juce::Justification::topRight);

                g.setColour(colors.borderStrong);
                g.drawRoundedRectangle(pf.reduced(0.5f), rad, 1.0f);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(12);
            targetLbl.setBounds(r.removeFromTop(20));
            r.removeFromTop(8);

            auto presetRow = r.removeFromTop(24);
            presetLbl.setBounds(presetRow.removeFromLeft(56));
            presetCombo.setBounds(presetRow);
            r.removeFromTop(8);

            auto formulaHdr = r.removeFromTop(16);
            formulaLbl.setBounds(formulaHdr.removeFromLeft(130));
            statusBadge.setBounds(formulaHdr);
            r.removeFromTop(3);
            formulaEditor.setBounds(r.removeFromTop(26));
            r.removeFromTop(10);

            auto btnRow = r.removeFromBottom(28);
            cancelBtn.setBounds(btnRow.removeFromRight(84));
            btnRow.removeFromRight(8);
            applyBtn.setBounds(btnRow.removeFromRight(92));
            r.removeFromBottom(10);

            auto smoothRow = r.removeFromBottom(26);
            smoothLbl.setBounds(smoothRow.removeFromLeft(152));
            smoothSlider.setBounds(smoothRow);
            r.removeFromBottom(10);

            plotBounds = r;
        }

    private:
        void compileAndValidate()
        {
            juce::String err;
            compiledOk = compileAutomationFormula(formulaEditor.getText(), bytecode, err);
            if (compiledOk)
            {
                statusBadge.setText("VALID", juce::dontSendNotification);
                statusBadge.setColour(juce::Label::textColourId, colors.signal);
            }
            else
            {
                statusBadge.setText(err.isNotEmpty() ? err : "Invalid formula", juce::dontSendNotification);
                statusBadge.setColour(juce::Label::textColourId, colors.crit);
            }
            applyBtn.setEnabled(compiledOk);
            repaint();
        }

        void applyAndClose()
        {
            if (!compiledOk)
                return;
            const auto ownerPtr = safeOwner;
            const int idx = linkIndex;
            const juce::String formulaText = formulaEditor.getText().trim();
            const float smoothMs = static_cast<float>(smoothSlider.getValue());
            if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
                w->setVisible(false);
            if (ownerPtr)
                ownerPtr->setTargetFormula(idx, formulaText, smoothMs);
            juce::MessageManager::callAsync([ownerPtr]
            {
                if (ownerPtr)
                    ownerPtr->closeMappingFormulaDialog();
            });
        }

        juce::Component::SafePointer<AutomationClipEditor> safeOwner;
        int linkIndex {};
        workspace::PluginColours colors;
        float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
        std::unique_ptr<ClipLookAndFeel> look;

        juce::Label targetLbl, presetLbl, formulaLbl, smoothLbl, statusBadge;
        juce::ComboBox presetCombo;
        juce::TextEditor formulaEditor;
        juce::Slider smoothSlider;
        juce::TextButton applyBtn { "Apply" };
        juce::TextButton cancelBtn { "Cancel" };
        juce::Rectangle<int> plotBounds;

        AutomationFormulaBytecode bytecode;
        bool compiledOk { false };
    };

    MappingFormulaWindow(AutomationClipEditor& ownerEditor, int linkIdx, const juce::String& targetName,
                         const juce::String& formula, float smoothingMs,
                         const WorkspaceTheme* theme,
                         const workspace::PluginColours& initColours, float initRadius)
        : DocumentWindow("Mapping Formula", initColours.bg, DocumentWindow::closeButton),
          safeOwner(&ownerEditor),
          colors(initColours)
    {
        setUsingNativeTitleBar(false);
        setTitleBarHeight(WorkspaceTheme::pluginTitleBarHeight);
        setDropShadowEnabled(true);
        setResizable(false, false);
        if (theme != nullptr)
            setLookAndFeel(const_cast<WorkspaceTheme*>(theme));
        setContentOwned(new Content(ownerEditor, linkIdx, targetName, formula, smoothingMs, initColours, initRadius), true);
        centreAroundComponent(&ownerEditor, getWidth(), getHeight());
        setVisible(true);
    }

    ~MappingFormulaWindow() override
    {
        clearContentComponent();
        setLookAndFeel(nullptr);
    }

    void applyTheme(const WorkspaceTheme& theme, const workspace::PluginColours& c, float radius)
    {
        colors = c;
        setLookAndFeel(const_cast<WorkspaceTheme*>(&theme));
        setBackgroundColour(c.bg);
        if (auto* content = dynamic_cast<Content*>(getContentComponent()))
            content->applyColours(c, radius);
        sendLookAndFeelChange();
        repaint();
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        const auto borderCol = isActiveWindow() ? colors.accent.withAlpha(0.55f) : colors.border;
        g.setColour(borderCol);
        g.drawRect(getLocalBounds(), 1);
    }

    void closeButtonPressed() override
    {
        setVisible(false);
        const auto safe = safeOwner;
        juce::MessageManager::callAsync([safe]
        {
            if (safe)
                safe->closeMappingFormulaDialog();
        });
    }

private:
    juce::Component::SafePointer<AutomationClipEditor> safeOwner;
    workspace::PluginColours colors;
};

// =============================================================================
// OptionPromptWindow (Non-Modal Theme-Synced Dialogs for Scale, Decimate, Create Sequence)
// =============================================================================
class AutomationClipEditor::OptionPromptWindow final : public juce::DocumentWindow
{
public:
    enum class Mode { scaleLevels, decimatePoints, createSequence };

    class Content final : public juce::Component
    {
    public:
        Content(AutomationClipEditor& ownerEditor, Mode promptMode,
                const workspace::PluginColours& initColours, float initRadius)
            : safeOwner(&ownerEditor), mode(promptMode), colors(initColours), cornerRadius(initRadius)
        {
            look = std::make_unique<ClipLookAndFeel>();
            look->applyColours(colors, cornerRadius);
            setLookAndFeel(look.get());

            const auto cfgSlider = [this](juce::Slider& s, double min, double max, double step, double val, const juce::String& suffix = {})
            {
                s.setSliderStyle(juce::Slider::LinearHorizontal);
                s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 22);
                s.setRange(min, max, step);
                s.setValue(val, juce::dontSendNotification);
                if (suffix.isNotEmpty())
                    s.setTextValueSuffix(suffix);
                addAndMakeVisible(s);
            };

            if (mode == Mode::scaleLevels)
            {
                initSmallLabel(lbl1, "Multiply", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(lbl2, "Offset", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(lbl3, "Center", colors.textSec, juce::Justification::centredLeft, 11.0f);
                cfgSlider(sl1, 0.0, 4.0, 0.05, 1.0, "x");
                cfgSlider(sl2, -1.0, 1.0, 0.01, 0.0);
                cfgSlider(sl3, 0.0, 1.0, 0.01, 0.5);
                for (auto* c : std::initializer_list<juce::Component*> { &lbl1, &lbl2, &lbl3 })
                    addAndMakeVisible(*c);
                setSize(360, 175);
            }
            else if (mode == Mode::decimatePoints)
            {
                initSmallLabel(lbl1, "Epsilon (RDP)", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(previewLbl, "", colors.audio, juce::Justification::centredLeft, 11.0f);
                cfgSlider(sl1, 0.001, 0.25, 0.001, 0.02);
                sl1.onValueChange = [this] { updateDecimatePreview(); };
                addAndMakeVisible(lbl1);
                addAndMakeVisible(previewLbl);
                updateDecimatePreview();
                setSize(360, 140);
            }
            else
            {
                initSmallLabel(lbl1, "Steps", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(lbl2, "Gate Fraction", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(lbl3, "High / Low", colors.textSec, juce::Justification::centredLeft, 11.0f);
                initSmallLabel(presetLbl, "Pattern Preset", colors.textSec, juce::Justification::centredLeft, 11.0f);
                cfgSlider(sl1, 1.0, 64.0, 1.0, 16.0);
                cfgSlider(sl2, 0.05, 0.99, 0.01, 0.5);
                cfgSlider(sl3, 0.0, 1.0, 0.01, 1.0);
                cfgSlider(sl4, 0.0, 1.0, 0.01, 0.0);
                presetBox.addItem("Pulse", 1);
                presetBox.addItem("Saw Down", 2);
                presetBox.addItem("Saw Up", 3);
                presetBox.addItem("Triangle", 4);
                presetBox.addItem("Gate", 5);
                presetBox.setSelectedId(1, juce::dontSendNotification);
                for (auto* c : std::initializer_list<juce::Component*> { &lbl1, &lbl2, &lbl3, &presetLbl, &presetBox })
                    addAndMakeVisible(*c);
                setSize(390, 225);
            }

            applyBtn.setComponentID("green");
            applyBtn.onClick = [this] { apply(); };
            cancelBtn.onClick = [this] { closeParent(); };
            addAndMakeVisible(applyBtn);
            addAndMakeVisible(cancelBtn);

            applyColours(initColours, initRadius);
        }

        ~Content() override
        {
            presetBox.setLookAndFeel(nullptr);
            applyBtn.setLookAndFeel(nullptr);
            cancelBtn.setLookAndFeel(nullptr);
            setLookAndFeel(nullptr);
        }

        void applyColours(const workspace::PluginColours& c, float radius)
        {
            colors = c;
            cornerRadius = radius;
            look->applyColours(c, radius);

            for (auto* l : { &lbl1, &lbl2, &lbl3, &presetLbl })
                l->setColour(juce::Label::textColourId, c.textSec);
            previewLbl.setColour(juce::Label::textColourId, c.audio);

            for (auto* s : { &sl1, &sl2, &sl3, &sl4 })
            {
                s->setColour(juce::Slider::trackColourId, c.warn);
                s->setColour(juce::Slider::thumbColourId, c.warn);
                s->setColour(juce::Slider::backgroundColourId, c.canvas);
                s->setColour(juce::Slider::textBoxTextColourId, c.ink);
                s->setColour(juce::Slider::textBoxBackgroundColourId, c.canvas);
                s->setColour(juce::Slider::textBoxOutlineColourId, c.borderStrong);
            }

            sendLookAndFeelChange();
            repaint();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(colors.bg);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(12);
            auto btns = r.removeFromBottom(28);
            cancelBtn.setBounds(btns.removeFromRight(80));
            btns.removeFromRight(8);
            applyBtn.setBounds(btns.removeFromRight(88));
            r.removeFromBottom(10);

            if (mode == Mode::scaleLevels)
            {
                auto r1 = r.removeFromTop(26); lbl1.setBounds(r1.removeFromLeft(88)); sl1.setBounds(r1);
                r.removeFromTop(6);
                auto r2 = r.removeFromTop(26); lbl2.setBounds(r2.removeFromLeft(88)); sl2.setBounds(r2);
                r.removeFromTop(6);
                auto r3 = r.removeFromTop(26); lbl3.setBounds(r3.removeFromLeft(88)); sl3.setBounds(r3);
            }
            else if (mode == Mode::decimatePoints)
            {
                auto r1 = r.removeFromTop(26); lbl1.setBounds(r1.removeFromLeft(96)); sl1.setBounds(r1);
                r.removeFromTop(8);
                previewLbl.setBounds(r.removeFromTop(22));
            }
            else
            {
                auto rp = r.removeFromTop(26); presetLbl.setBounds(rp.removeFromLeft(100)); presetBox.setBounds(rp);
                r.removeFromTop(6);
                auto r1 = r.removeFromTop(26); lbl1.setBounds(r1.removeFromLeft(100)); sl1.setBounds(r1);
                r.removeFromTop(6);
                auto r2 = r.removeFromTop(26); lbl2.setBounds(r2.removeFromLeft(100)); sl2.setBounds(r2);
                r.removeFromTop(6);
                auto r3 = r.removeFromTop(26);
                lbl3.setBounds(r3.removeFromLeft(100));
                sl3.setBounds(r3.removeFromLeft((r3.getWidth() - 6) / 2));
                r3.removeFromLeft(6);
                sl4.setBounds(r3);
            }
        }

    private:
        void updateDecimatePreview()
        {
            if (!safeOwner)
                return;
            if (const auto* ch = safeOwner->findClipChannel(); ch != nullptr && ch->automation)
            {
                AutomationClipData copy = *ch->automation;
                const int before = static_cast<int>(copy.nodes.size());
                engine::decimatePoints(copy, sl1.getValue());
                const int after = static_cast<int>(copy.nodes.size());
                previewLbl.setText("Points: " + juce::String(before) + " -> " + juce::String(after), juce::dontSendNotification);
            }
        }

        void apply()
        {
            const auto safe = safeOwner;
            if (safe)
            {
                if (mode == Mode::scaleLevels)
                    safe->scaleLevels(sl1.getValue(), sl2.getValue(), sl3.getValue());
                else if (mode == Mode::decimatePoints)
                    safe->decimatePoints(sl1.getValue());
                else
                {
                    const auto preset = static_cast<SequencePreset>(std::max(0, presetBox.getSelectedId() - 1));
                    safe->createSequence(static_cast<int>(std::llround(sl1.getValue())),
                                         sl3.getValue(), sl4.getValue(), sl2.getValue(), preset);
                }
            }
            closeParent();
        }

        void closeParent()
        {
            if (safeOwner)
            {
                const auto safe = safeOwner;
                juce::MessageManager::callAsync([safe]
                {
                    if (safe)
                        safe->promptWindow.reset();
                });
            }
        }

        juce::Component::SafePointer<AutomationClipEditor> safeOwner;
        Mode mode;
        workspace::PluginColours colors;
        float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
        std::unique_ptr<ClipLookAndFeel> look;
        juce::Label lbl1, lbl2, lbl3, presetLbl, previewLbl;
        juce::Slider sl1, sl2, sl3, sl4;
        juce::ComboBox presetBox;
        juce::TextButton applyBtn { "Apply" };
        juce::TextButton cancelBtn { "Cancel" };
    };

    OptionPromptWindow(AutomationClipEditor& ownerEditor, const juce::String& title, Mode mode,
                       const WorkspaceTheme* theme,
                       const workspace::PluginColours& initColours, float initRadius)
        : DocumentWindow(title, initColours.bg, DocumentWindow::closeButton),
          safeOwner(&ownerEditor),
          colors(initColours)
    {
        setUsingNativeTitleBar(false);
        setTitleBarHeight(WorkspaceTheme::pluginTitleBarHeight);
        setDropShadowEnabled(true);
        setResizable(false, false);
        if (theme != nullptr)
            setLookAndFeel(const_cast<WorkspaceTheme*>(theme));
        setContentOwned(new Content(ownerEditor, mode, initColours, initRadius), true);
        centreAroundComponent(&ownerEditor, getWidth(), getHeight());
        setVisible(true);
    }

    ~OptionPromptWindow() override
    {
        clearContentComponent();
        setLookAndFeel(nullptr);
    }

    void applyTheme(const WorkspaceTheme& theme, const workspace::PluginColours& c, float radius)
    {
        colors = c;
        setLookAndFeel(const_cast<WorkspaceTheme*>(&theme));
        setBackgroundColour(c.bg);
        if (auto* content = dynamic_cast<Content*>(getContentComponent()))
            content->applyColours(c, radius);
        sendLookAndFeelChange();
        repaint();
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        const auto borderCol = isActiveWindow() ? colors.accent.withAlpha(0.55f) : colors.border;
        g.setColour(borderCol);
        g.drawRect(getLocalBounds(), 1);
    }

    void closeButtonPressed() override
    {
        setVisible(false);
        const auto safe = safeOwner;
        juce::MessageManager::callAsync([safe]
        {
            if (safe)
                safe->promptWindow.reset();
        });
    }

private:
    juce::Component::SafePointer<AutomationClipEditor> safeOwner;
    workspace::PluginColours colors;
};

// =============================================================================
// AutomationClipEditor
// =============================================================================
AutomationClipEditor::AutomationClipEditor(int chId, Project& proj)
    : channelId(chId), project(proj)
{
    clipLook = std::make_unique<ClipLookAndFeel>();
    clipLook->applyColours(colors, cornerRadius);
    setLookAndFeel(clipLook.get());

    // Header Bar
    onLed = std::make_unique<LedToggle>("ON", colors.signal, colors, true);
    onLed->setTooltip("Enable / Mute Automation Clip");
    onLed->onClick = [this]
    {
        if (auto* ch = findClipChannel())
        {
            ch->mix.muted = !onLed->getToggleState();
            showReadout("CLIP", ch->mix.muted ? "MUTED" : "ON");
            emitEdit(true);
        }
    };
    addAndMakeVisible(*onLed);

    colourSwatchBtn = std::make_unique<ColourSwatchButton>(colors, cornerRadius);
    colourSwatchBtn->setTooltip("Change Automation Clip Colour");
    colourSwatchBtn->onClick = [this] { showColourMenu(); };
    addAndMakeVisible(*colourSwatchBtn);

    clipNameLabel.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    clipNameLabel.setJustificationType(juce::Justification::centredLeft);
    clipNameLabel.setEditable(true, true, false);
    clipNameLabel.setTooltip("Click to rename Automation Clip");
    clipNameLabel.onTextChange = [this]
    {
        if (syncing)
            return;
        if (auto* ch = findClipChannel())
        {
            juce::String next = clipNameLabel.getText().trim().substring(0, 64);
            if (next.isEmpty())
                next = "Automation";
            if (ch->name != next)
            {
                ch->name = next;
                ch->instrument.name = next;
                for (std::size_t idx = 0; idx < project.channels.size(); ++idx)
                {
                    if (project.channels[idx].id == channelId)
                    {
                        for (auto& pat : project.patterns)
                            if (idx < pat.data.getChannels().size())
                                pat.data.getChannels()[idx].name = next;
                        break;
                    }
                }
                clipNameLabel.setText(next, juce::dontSendNotification);
                updateIdleReadout();
                emitEdit(true);
            }
        }
    };
    addAndMakeVisible(clipNameLabel);

    rootNoteSpinner = std::make_unique<LcdSpinner>(0, 127, 60, colors, cornerRadius);
    rootNoteSpinner->defaultVal = 60;
    rootNoteSpinner->setFormatter([](int v) { return midiNoteLabel(v); });
    rootNoteSpinner->setTooltip("Root Note (C5 = 60, drag/wheel to adjust, middle/double-click reset)");
    rootNoteSpinner->onDragState = [this](bool active) { dragging = active; };
    rootNoteSpinner->onChange = [this](int val, bool commit)
    {
        if (syncing)
            return;
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->rootNote = val;
            showReadout("ROOT NOTE", midiNoteLabel(val) + " (" + juce::String(val) + ")");
            emitEdit(commit);
        }
    };
    addAndMakeVisible(*rootNoteSpinner);
    initSmallLabel(rootNoteLbl, "ROOT NOTE", colors.textSec, juce::Justification::centred, 8.0f);
    addAndMakeVisible(rootNoteLbl);

    // Synchronized Mini-Spline Canvas
    splineCanvas = std::make_unique<SplineCanvas>(*this);
    addAndMakeVisible(*splineCanvas);

    // Module 1: Output Range & Time
    initSmallLabel(mod1TitleLbl, "OUTPUT RANGE & TIME", colors.ink, juce::Justification::centredLeft, 10.5f);
    addAndMakeVisible(mod1TitleLbl);

    configureKnob(minKnob, 0.0, 1.0, 0.005, 0.0, "Minimum Output Level (0..100%)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->minRange = minKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.signal, formatPct);

    configureKnob(maxKnob, 0.0, 1.0, 0.005, 1.0, "Maximum Output Level (0..100%)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->maxRange = maxKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.warn, formatPct);

    configureKnob(timeKnob, 0.25, 4.0, 0.01, 1.0, "Time Multiplier (0.25x..4.00x, double-click resets 1.00x)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->timeMult = timeKnob.getValue();
            emitEdit(!dragging);
        }
    }, colors.audio, [](double v) { return juce::String(v, 2) + "x"; });
    timeKnob.setSkewFactorFromMidPoint(1.0);

    initSmallLabel(minLbl, "MIN", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(maxLbl, "MAX", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(timeLbl, "TIME", colors.textSec, juce::Justification::centred, 8.5f);
    for (auto* l : { &minLbl, &maxLbl, &timeLbl })
        addAndMakeVisible(*l);

    // Module 2: Built-In LFO & Options DSP
    initSmallLabel(mod2TitleLbl, "BUILT-IN LFO & OPTIONS DSP", colors.ink, juce::Justification::centredLeft, 10.5f);
    addAndMakeVisible(mod2TitleLbl);

    lfoEnableLed = std::make_unique<LedToggle>("LFO", colors.accent, colors);
    lfoEnableLed->setTooltip("Enable / Disable Built-In LFO Modulation");
    lfoEnableLed->onClick = [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.enabled = lfoEnableLed->getToggleState();
            showReadout("LFO", ch->automation->lfo.enabled ? "ON" : "OFF");
            splineCanvas->repaint();
            emitEdit(true);
        }
    };
    addAndMakeVisible(*lfoEnableLed);

    lfoModeBtn.setComponentID("purple");
    lfoModeBtn.setTooltip("Toggle LFO Combiner Mode (Multiply / Add)");
    lfoModeBtn.onClick = [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.mode = (ch->automation->lfo.mode == LfoCombinerMode::multiply)
                ? LfoCombinerMode::add
                : LfoCombinerMode::multiply;
            lfoModeBtn.setButtonText(ch->automation->lfo.mode == LfoCombinerMode::multiply ? "Multiply" : "Add");
            lfoModeBtn.setToggleState(ch->automation->lfo.mode == LfoCombinerMode::add, juce::dontSendNotification);
            showReadout("LFO MODE", lfoModeBtn.getButtonText());
            splineCanvas->repaint();
            emitEdit(true);
        }
    };
    addAndMakeVisible(lfoModeBtn);

    configureKnob(lfoSpdKnob, 0.25, 16.0, 0.01, 1.0, "LFO Speed (0.25..16.0 cycles/beat)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.speedBeats = lfoSpdKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.accent, [](double v) { return juce::String(v, 2) + " cyc/bt"; });
    lfoSpdKnob.setSkewFactorFromMidPoint(2.0);

    configureKnob(lfoTensKnob, -1.0, 1.0, 0.01, 0.0, "LFO Shape Tension (-1..+1)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.tension = lfoTensKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.accent, [](double v) { return (v > 0.0 ? "+" : "") + juce::String(v, 2); });
    lfoTensKnob.getProperties().set(bipolarProp, true);

    configureKnob(lfoSkewKnob, -1.0, 1.0, 0.01, 0.0, "LFO Phase Skew (-100%..+100%)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.skew = lfoSkewKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.accent, formatSignedPct);
    lfoSkewKnob.getProperties().set(bipolarProp, true);

    configureKnob(lfoPwKnob, 0.08, 0.92, 0.01, 0.5, "LFO Pulse Width (8%..92%)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.pulseWidth = lfoPwKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.accent, formatPct);

    configureKnob(lfoLvlKnob, -1.0, 1.0, 0.01, 0.4, "LFO Modulation Level (-100%..+100%)", [this]
    {
        if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
        {
            ch->automation->lfo.level = lfoLvlKnob.getValue();
            splineCanvas->repaint();
            emitEdit(!dragging);
        }
    }, colors.accent, formatSignedPct);
    lfoLvlKnob.getProperties().set(bipolarProp, true);

    initSmallLabel(lfoSpdLbl, "SPD", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoTensLbl, "TENS", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoSkewLbl, "AK", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoPwLbl, "NW", colors.textSec, juce::Justification::centred, 8.5f);
    initSmallLabel(lfoLvlLbl, "LVL", colors.textSec, juce::Justification::centred, 8.5f);
    for (auto* l : { &lfoSpdLbl, &lfoTensLbl, &lfoSkewLbl, &lfoPwLbl, &lfoLvlLbl })
        addAndMakeVisible(*l);

    optionsBtn.setComponentID("pill");
    optionsBtn.setTooltip("Automation Clip Options & DSP Tools");
    optionsBtn.onClick = [this] { showOptionsMenu(); };
    addAndMakeVisible(optionsBtn);

    const auto cfgPill = [this](juce::TextButton& btn, const juce::String& tip, std::function<void()> fn)
    {
        btn.setComponentID("pill");
        btn.setTooltip(tip);
        btn.onClick = std::move(fn);
        addAndMakeVisible(btn);
    };
    cfgPill(copyPillBtn, "Copy clip state JSON to clipboard", [this] { copyStateToClipboard(); });
    cfgPill(pastePillBtn, "Paste clip state JSON from clipboard", [this] { pasteStateFromClipboard(); });
    cfgPill(flipPillBtn, "Flip all envelope points vertically", [this] { flipVertically(); });
    cfgPill(normPillBtn, "Normalize envelope points to [0..100%]", [this] { normalizeLevels(); });
    cfgPill(smoothPillBtn, "Smooth envelope points", [this] { smoothUp(); });
    cfgPill(seqPillBtn, "Create rhythmic automation sequence...", [this] { openCreateSequencePrompt(); });
    cfgPill(analyzePillBtn, "Analyze audio file (.wav) to envelope...", [this] { openAnalyzeAudioChooser(); });

    // Module 3: Target Links (1-to-N Fan-Out)
    initSmallLabel(mod3TitleLbl, "TARGET LINKS (1-TO-N FAN-OUT)", colors.ink, juce::Justification::centredLeft, 10.5f);
    addAndMakeVisible(mod3TitleLbl);

    addTargetBtn.setComponentID("green");
    addTargetBtn.setTooltip("Add Automatable Target Link (+)");
    addTargetBtn.onClick = [this] { showAddTargetMenu(); };

    removeTargetBtn.setComponentID("red");
    removeTargetBtn.setTooltip("Remove Selected Target Link (x)");
    removeTargetBtn.onClick = [this] { removeTargetLink(selectedTargetIndex); };

    editFormulaBtn.setComponentID("cyan");
    editFormulaBtn.setTooltip("Edit Mapping Formula & De-zipper Smoothing (Wrench)");
    editFormulaBtn.onClick = [this] { openMappingFormulaDialog(selectedTargetIndex); };

    locateBtn.setTooltip("Locate Selected Target in UI");
    locateBtn.onClick = [this]
    {
        if (const auto* ch = findClipChannel(); ch != nullptr && ch->automation
            && juce::isPositiveAndBelow(selectedTargetIndex, static_cast<int>(ch->automation->targets.size())))
        {
            if (onLocateTarget)
                onLocateTarget(ch->automation->targets[static_cast<std::size_t>(selectedTargetIndex)].target);
        }
    };

    animateBtn.setTooltip("Animate / Highlight Selected Target");
    animateBtn.onClick = [this]
    {
        if (const auto* ch = findClipChannel(); ch != nullptr && ch->automation
            && juce::isPositiveAndBelow(selectedTargetIndex, static_cast<int>(ch->automation->targets.size())))
        {
            if (onAnimateTarget)
                onAnimateTarget(ch->automation->targets[static_cast<std::size_t>(selectedTargetIndex)].target);
        }
    };

    convertEventsBtn.setTooltip("Convert Automation Clip to Pattern Events");
    convertEventsBtn.onClick = [this] { if (onConvertToEvents) onConvertToEvents(channelId); };

    selectPlaylistBtn.setTooltip("Select Clip Instances in Playlist");
    selectPlaylistBtn.onClick = [this] { if (onSelectInPlaylist) onSelectInPlaylist(channelId); };

    for (auto* b : { &addTargetBtn, &removeTargetBtn, &editFormulaBtn, &locateBtn, &animateBtn, &convertEventsBtn, &selectPlaylistBtn })
        addAndMakeVisible(*b);

    targetListModel = std::make_unique<TargetLinksModel>(*this);
    targetListBox.setModel(targetListModel.get());
    targetListBox.setRowHeight(38);
    targetListBox.setOutlineThickness(1);
    addAndMakeVisible(targetListBox);

    applyColoursToWidgets();
    syncFromProject();
    setSize(740, 620);
}

AutomationClipEditor::~AutomationClipEditor()
{
    fileChooser.reset();
    formulaWindow.reset();
    promptWindow.reset();

    for (auto& [slider, hook] : sliderHooks)
        if (slider != nullptr)
            slider->removeMouseListener(hook.get());
    sliderHooks.clear();

    for (auto* s : { &minKnob, &maxKnob, &timeKnob, &lfoSpdKnob, &lfoTensKnob, &lfoSkewKnob, &lfoPwKnob, &lfoLvlKnob })
        s->setLookAndFeel(nullptr);

    for (auto* b : { &lfoModeBtn, &optionsBtn, &copyPillBtn, &pastePillBtn, &flipPillBtn, &normPillBtn,
                     &smoothPillBtn, &seqPillBtn, &analyzePillBtn, &addTargetBtn, &removeTargetBtn,
                     &editFormulaBtn, &locateBtn, &animateBtn, &convertEventsBtn, &selectPlaylistBtn })
        b->setLookAndFeel(nullptr);

    clipNameLabel.setLookAndFeel(nullptr);
    targetListBox.setModel(nullptr);
    targetListBox.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

SamplerChannel* AutomationClipEditor::findClipChannel() noexcept
{
    return project.findAutomationChannel(channelId);
}

const SamplerChannel* AutomationClipEditor::findClipChannel() const noexcept
{
    return project.findAutomationChannel(channelId);
}

void AutomationClipEditor::configureKnob(juce::Slider& slider, double min, double max, double step, double resetVal,
                                         const juce::String& tooltip, std::function<void()> onChange,
                                         juce::Colour ringColour, std::function<juce::String(double)> formatter)
{
    slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setRange(min, max, step);
    slider.setDoubleClickReturnValue(true, resetVal);
    slider.setTooltip(tooltip);
    slider.setLookAndFeel(clipLook.get());
    slider.getProperties().set(ringColourProp, ringColour.toString());

    const juce::String shortName = tooltip.upToFirstOccurrenceOf("(", false, false).trim();
    const auto fmt = formatter ? std::move(formatter) : [](double v) { return formatPct(v); };

    struct KnobHook final : juce::MouseListener
    {
        AutomationClipEditor& owner;
        juce::String label;
        double resetValue;
        std::function<juce::String(double)> formatFn;
        KnobHook(AutomationClipEditor& o, juce::String l, double r, std::function<juce::String(double)> fn)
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
    addAndMakeVisible(slider);
}

void AutomationClipEditor::showReadout(const juce::String& title, const juce::String& value)
{
    readoutText = title.toUpperCase() + " :  " + value;
    if (!readoutBounds.isEmpty())
        repaint(readoutBounds);
}

void AutomationClipEditor::updateIdleReadout()
{
    const auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
    {
        readoutText = "CLIP REMOVED";
    }
    else
    {
        const auto& clip = *ch->automation;
        const double bars = static_cast<double>(std::max<Tick>(1, clip.lengthTicks)) / static_cast<double>(ticksPerBar);
        readoutText = juce::String(bars, bars == std::floor(bars) ? 0 : 1) + " BARS  •  "
            + juce::String(static_cast<int>(clip.nodes.size())) + " NODES  •  "
            + juce::String(static_cast<int>(clip.targets.size())) + " LINKS"
            + (livePlaying && liveTelemetry.active ? "  •  ACTIVE" : "");
    }
    if (!readoutBounds.isEmpty())
        repaint(readoutBounds);
}

void AutomationClipEditor::emitEdit(bool commit)
{
    if (onEdit)
        onEdit(commit);
}

void AutomationClipEditor::setStatus(const juce::String& message)
{
    showReadout("STATUS", message);
    if (onStatus)
        onStatus(message);
}

void AutomationClipEditor::applyColoursToWidgets()
{
    if (clipLook != nullptr)
        clipLook->applyColours(colors, cornerRadius);

    minKnob.getProperties().set(ringColourProp, colors.signal.toString());
    maxKnob.getProperties().set(ringColourProp, colors.warn.toString());
    timeKnob.getProperties().set(ringColourProp, colors.audio.toString());
    for (auto* k : { &lfoSpdKnob, &lfoTensKnob, &lfoSkewKnob, &lfoPwKnob, &lfoLvlKnob })
        k->getProperties().set(ringColourProp, colors.accent.toString());

    if (onLed != nullptr)
        onLed->applyColours(colors, colors.signal);
    if (lfoEnableLed != nullptr)
        lfoEnableLed->applyColours(colors, colors.accent);
    if (colourSwatchBtn != nullptr)
        colourSwatchBtn->applyColours(colors, cornerRadius);
    if (rootNoteSpinner != nullptr)
        rootNoteSpinner->applyColours(colors, cornerRadius);

    clipNameLabel.setColour(juce::Label::textColourId, colors.ink);
    clipNameLabel.setColour(juce::Label::backgroundColourId, colors.canvas);
    clipNameLabel.setColour(juce::Label::outlineColourId, colors.border);
    clipNameLabel.setColour(juce::Label::backgroundWhenEditingColourId, colors.canvas);
    clipNameLabel.setColour(juce::Label::textWhenEditingColourId, colors.ink);
    clipNameLabel.setColour(juce::Label::outlineWhenEditingColourId, colors.warn);

    for (auto* l : { &mod1TitleLbl, &mod2TitleLbl, &mod3TitleLbl })
        l->setColour(juce::Label::textColourId, colors.ink);
    for (auto* l : { &rootNoteLbl, &minLbl, &maxLbl, &timeLbl,
                     &lfoSpdLbl, &lfoTensLbl, &lfoSkewLbl, &lfoPwLbl, &lfoLvlLbl })
        l->setColour(juce::Label::textColourId, colors.textSec);

    targetListBox.setColour(juce::ListBox::backgroundColourId, colors.canvas);
    targetListBox.setColour(juce::ListBox::outlineColourId, colors.border);
}

void AutomationClipEditor::applyTheme(const WorkspaceTheme& theme)
{
    activeTheme = &theme;
    colors = theme.pluginColours();
    cornerRadius = theme.cornerRadius();

    applyColoursToWidgets();

    if (formulaWindow != nullptr)
        formulaWindow->applyTheme(theme, colors, cornerRadius);
    if (promptWindow != nullptr)
        promptWindow->applyTheme(theme, colors, cornerRadius);

    sendLookAndFeelChange();
    repaint();
}

void AutomationClipEditor::finishGesture()
{
    if (splineCanvas)
        splineCanvas->cancelDrag();
    if (dragging)
    {
        dragging = false;
        emitEdit(true);
        updateIdleReadout();
    }
}

void AutomationClipEditor::syncFromProject()
{
    if (syncing)
        return;
    syncing = true;
    const auto* ch = findClipChannel();
    const bool valid = (ch != nullptr && ch->automation.has_value());

    for (auto* c : std::initializer_list<juce::Component*> {
             onLed.get(), colourSwatchBtn.get(), &clipNameLabel, rootNoteSpinner.get(), splineCanvas.get(),
             &minKnob, &maxKnob, &timeKnob, lfoEnableLed.get(), &lfoModeBtn,
             &lfoSpdKnob, &lfoTensKnob, &lfoSkewKnob, &lfoPwKnob, &lfoLvlKnob,
             &optionsBtn, &copyPillBtn, &pastePillBtn, &flipPillBtn, &normPillBtn,
             &smoothPillBtn, &seqPillBtn, &analyzePillBtn, &addTargetBtn,
             &convertEventsBtn, &selectPlaylistBtn, &targetListBox })
    {
        if (c != nullptr)
            c->setEnabled(valid);
    }

    if (valid)
    {
        const auto& clip = *ch->automation;
        onLed->setToggleState(!ch->mix.muted);
        colourSwatchBtn->setColour(juce::Colour(clip.colourArgb));
        if (!clipNameLabel.isBeingEdited())
            clipNameLabel.setText(ch->name, juce::dontSendNotification);
        rootNoteSpinner->setValue(clip.rootNote, juce::dontSendNotification);

        minKnob.setValue(clip.minRange, juce::dontSendNotification);
        maxKnob.setValue(clip.maxRange, juce::dontSendNotification);
        timeKnob.setValue(clip.timeMult, juce::dontSendNotification);

        lfoEnableLed->setToggleState(clip.lfo.enabled);
        lfoModeBtn.setButtonText(clip.lfo.mode == LfoCombinerMode::multiply ? "Multiply" : "Add");
        lfoModeBtn.setToggleState(clip.lfo.mode == LfoCombinerMode::add, juce::dontSendNotification);
        lfoSpdKnob.setValue(clip.lfo.speedBeats, juce::dontSendNotification);
        lfoTensKnob.setValue(clip.lfo.tension, juce::dontSendNotification);
        lfoSkewKnob.setValue(clip.lfo.skew, juce::dontSendNotification);
        lfoPwKnob.setValue(clip.lfo.pulseWidth, juce::dontSendNotification);
        lfoLvlKnob.setValue(clip.lfo.level, juce::dontSendNotification);

        splineCanvas->repaint();

        const int count = static_cast<int>(clip.targets.size());
        cachedTargetFormulas.resize(clip.targets.size());
        if (selectedTargetIndex >= count)
            selectedTargetIndex = count - 1;
        targetListBox.updateContent();
        if (selectedTargetIndex >= 0)
            targetListBox.selectRow(selectedTargetIndex, false, true);
        else
            targetListBox.deselectAllRows();
    }
    else
    {
        selectedTargetIndex = -1;
        cachedTargetFormulas.clear();
        splineCanvas->repaint();
        targetListBox.updateContent();
    }

    updateToolbarState();
    if (!dragging)
        updateIdleReadout();
    syncing = false;
    repaint();
}

void AutomationClipEditor::updateLiveTelemetry(const AutomationTelemetry& telemetry,
                                               double playheadLocalTick,
                                               bool playing,
                                               const std::vector<double>& targetOutputs)
{
    liveTelemetry = telemetry;
    livePlayheadTick = playheadLocalTick;
    livePlaying = playing;
    liveTargetOutputs = targetOutputs;

    if (splineCanvas)
        splineCanvas->setPlayhead(playheadLocalTick, playing, telemetry);
    refreshTargetOutputsAndList();

    if (!dragging)
        updateIdleReadout();

    for (const auto& cell : telemetryCells)
        if (!cell.isEmpty())
            repaint(cell);
}

void AutomationClipEditor::refreshTargetOutputsAndList()
{
    const auto* ch = findClipChannel();
    if (ch != nullptr && ch->automation)
    {
        const auto& targets = ch->automation->targets;
        const std::size_t n = targets.size();
        if (cachedTargetFormulas.size() != n)
            cachedTargetFormulas.resize(n);
        if (liveTargetOutputs.size() < n)
        {
            const double inputVal = (livePlaying && liveTelemetry.active)
                ? liveTelemetry.scaled
                : evaluateAutomationClip(*ch->automation, std::max(0.0, livePlayheadTick)).scaled;
            const std::size_t oldSize = liveTargetOutputs.size();
            liveTargetOutputs.resize(n, 0.0);
            for (std::size_t i = oldSize; i < n; ++i)
            {
                const auto& expr = targets[i].formula;
                const auto trimmed = expr.trim();
                if (trimmed.isEmpty() || trimmed.equalsIgnoreCase("Input"))
                {
                    liveTargetOutputs[i] = std::clamp(inputVal, 0.0, 1.0);
                    continue;
                }
                auto& cache = cachedTargetFormulas[i];
                if (cache.formula != expr)
                {
                    juce::String err;
                    cache.formula = expr;
                    cache.valid = compileAutomationFormula(expr, cache.bytecode, err);
                }
                liveTargetOutputs[i] = cache.valid
                    ? std::clamp(cache.bytecode.evaluate(inputVal), 0.0, 1.0)
                    : std::clamp(inputVal, 0.0, 1.0);
            }
        }
    }
    targetListBox.repaint();
}

void AutomationClipEditor::updateToolbarState()
{
    const auto* ch = findClipChannel();
    const bool validClip = (ch != nullptr && ch->automation.has_value());
    const bool hasSelection = validClip && juce::isPositiveAndBelow(selectedTargetIndex, static_cast<int>(ch->automation->targets.size()));
    const bool canAdd = validClip && static_cast<int>(ch->automation->targets.size()) < maxAutomationTargets;

    addTargetBtn.setEnabled(canAdd);
    removeTargetBtn.setEnabled(hasSelection);
    editFormulaBtn.setEnabled(hasSelection);
    locateBtn.setEnabled(hasSelection);
    animateBtn.setEnabled(hasSelection);
    convertEventsBtn.setEnabled(validClip);
    selectPlaylistBtn.setEnabled(validClip);
}

// =============================================================================
// Programmatic & DSP Helpers
// =============================================================================
void AutomationClipEditor::triggerOptionPreset(const juce::String& presetName)
{
    const auto key = presetName.trim().toLowerCase();
    if (key == "copy" || key == "copy state")
        copyStateToClipboard();
    else if (key == "paste" || key == "paste state")
        pasteStateFromClipboard();
    else if (key == "flip" || key == "flip vertically")
        flipVertically();
    else if (key == "normalize" || key == "normalize levels")
        normalizeLevels();
    else if (key == "smooth" || key == "smooth up")
        smoothUp();
    else if (key == "decimate" || key == "decimate points")
        decimatePoints();
    else if (key == "sequence" || key == "create sequence")
        createSequence(16);
}

void AutomationClipEditor::flipVertically()
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        engine::flipVertically(*ch->automation);
        syncFromProject();
        setStatus("Flipped automation points vertically");
        emitEdit(true);
    }
}

void AutomationClipEditor::scaleLevels(double multiply, double offset, double center)
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        engine::scaleLevels(*ch->automation, multiply, offset, center);
        syncFromProject();
        setStatus("Scaled automation levels");
        emitEdit(true);
    }
}

void AutomationClipEditor::normalizeLevels()
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        engine::normalizeLevels(*ch->automation);
        syncFromProject();
        setStatus("Normalized automation levels");
        emitEdit(true);
    }
}

void AutomationClipEditor::smoothUp(double amount, int passes)
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        engine::smoothUp(*ch->automation, amount, passes);
        syncFromProject();
        setStatus("Smoothed automation curve");
        emitEdit(true);
    }
}

void AutomationClipEditor::decimatePoints(double epsilon)
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        const int before = static_cast<int>(ch->automation->nodes.size());
        engine::decimatePoints(*ch->automation, epsilon);
        const int after = static_cast<int>(ch->automation->nodes.size());
        syncFromProject();
        setStatus("Decimated points: " + juce::String(before) + " -> " + juce::String(after));
        emitEdit(true);
    }
}

void AutomationClipEditor::createSequence(int stepCount, double highValue, double lowValue,
                                          double gateFraction, SequencePreset preset)
{
    if (auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        engine::createSequence(*ch->automation, stepCount, highValue, lowValue, gateFraction, preset);
        syncFromProject();
        setStatus("Created " + juce::String(stepCount) + "-step sequence");
        emitEdit(true);
    }
}

bool AutomationClipEditor::addTargetLink(const AutomationTarget& target, const juce::String& formula, float smoothingMs)
{
    auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return false;
    auto& targets = ch->automation->targets;
    if (static_cast<int>(targets.size()) >= maxAutomationTargets)
    {
        setStatus("Maximum target links reached");
        return false;
    }

    for (std::size_t i = 0; i < targets.size(); ++i)
    {
        if (targets[i].target.matchesTarget(target))
        {
            selectTargetLink(static_cast<int>(i));
            setStatus("Target already linked");
            return false;
        }
    }

    AutomationTarget resolvedTarget = target;
    if (const auto desc = describeAutomationTarget(project, target))
    {
        if (resolvedTarget.displayName.isEmpty())
            resolvedTarget.displayName = desc->target.displayName;
        if (project.autoInitializeControls && project.findInitializedControl(resolvedTarget) == nullptr)
            project.setInitializedControl(resolvedTarget, nativeToNormalized(*desc, desc->defaultValue));
    }

    juce::String err;
    AutomationFormulaBytecode bc;
    const juce::String cleanFormula = (formula.trim().isNotEmpty() && compileAutomationFormula(formula, bc, err))
        ? formula.trim()
        : juce::String("Input");

    AutomationTargetLink link;
    link.target = std::move(resolvedTarget);
    link.formula = cleanFormula;
    link.smoothingMs = std::clamp(smoothingMs, 0.0f, 5000.0f);
    targets.push_back(std::move(link));
    selectedTargetIndex = static_cast<int>(targets.size()) - 1;

    syncFromProject();
    setStatus("Linked " + resolveTargetDisplayName(project, targets.back().target));
    emitEdit(true);
    return true;
}

bool AutomationClipEditor::removeTargetLink(int idx)
{
    auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return false;
    auto& targets = ch->automation->targets;
    if (!juce::isPositiveAndBelow(idx, static_cast<int>(targets.size())))
        return false;

    const auto removedTarget = targets[static_cast<std::size_t>(idx)].target;
    const juce::String removedName = resolveTargetDisplayName(project, removedTarget);
    targets.erase(targets.begin() + idx);
    project.pruneOrphanedInitializedControls({ removedTarget });
    if (selectedTargetIndex >= static_cast<int>(targets.size()))
        selectedTargetIndex = static_cast<int>(targets.size()) - 1;

    syncFromProject();
    setStatus("Removed link: " + removedName);
    emitEdit(true);
    return true;
}

bool AutomationClipEditor::setTargetFormula(int idx, const juce::String& formula, float smoothingMs)
{
    auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return false;
    auto& targets = ch->automation->targets;
    if (!juce::isPositiveAndBelow(idx, static_cast<int>(targets.size())))
        return false;

    AutomationFormulaBytecode bc;
    juce::String err;
    if (!compileAutomationFormula(formula, bc, err))
        return false;

    auto& link = targets[static_cast<std::size_t>(idx)];
    link.formula = formula.trim();
    link.smoothingMs = std::clamp(smoothingMs, 0.0f, 5000.0f);
    liveTargetOutputs.clear();
    syncFromProject();
    setStatus("Updated formula: " + link.formula);
    emitEdit(true);
    return true;
}

void AutomationClipEditor::selectTargetLink(int idx)
{
    const auto* ch = findClipChannel();
    const int count = (ch != nullptr && ch->automation) ? static_cast<int>(ch->automation->targets.size()) : 0;
    selectedTargetIndex = juce::isPositiveAndBelow(idx, count) ? idx : -1;
    if (selectedTargetIndex >= 0)
        targetListBox.selectRow(selectedTargetIndex, false, true);
    else
        targetListBox.deselectAllRows();
    updateToolbarState();
}

int AutomationClipEditor::getTargetLinkCount() const noexcept
{
    const auto* ch = findClipChannel();
    return (ch != nullptr && ch->automation) ? static_cast<int>(ch->automation->targets.size()) : 0;
}

void AutomationClipEditor::openMappingFormulaDialog(int idx)
{
    const auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation || !juce::isPositiveAndBelow(idx, static_cast<int>(ch->automation->targets.size())))
        return;

    const auto& link = ch->automation->targets[static_cast<std::size_t>(idx)];
    const juce::String targetName = resolveTargetDisplayName(project, link.target);
    formulaWindow = std::make_unique<MappingFormulaWindow>(*this, idx, targetName, link.formula, link.smoothingMs,
                                                           activeTheme, colors, cornerRadius);
}

void AutomationClipEditor::closeMappingFormulaDialog()
{
    formulaWindow.reset();
}

// =============================================================================
// Popup Menus & Prompts
// =============================================================================
void AutomationClipEditor::showColourMenu()
{
    auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return;

    juce::PopupMenu menu;
    const auto currentArgb = ch->automation->colourArgb;
    for (int i = 0; i < static_cast<int>(flClipPalette.size()); ++i)
    {
        const auto& entry = flClipPalette[static_cast<std::size_t>(i)];
        menu.addColouredItem(i + 1, entry.name, juce::Colour(entry.argb), true, entry.argb == currentArgb);
    }

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(colourSwatchBtn.get()),
        [safe = juce::Component::SafePointer<AutomationClipEditor>(this)](int choice)
        {
            if (!safe || choice <= 0 || choice > static_cast<int>(flClipPalette.size()))
                return;
            if (auto* chPtr = safe->findClipChannel(); chPtr != nullptr && chPtr->automation)
            {
                const auto& picked = flClipPalette[static_cast<std::size_t>(choice - 1)];
                chPtr->automation->colourArgb = picked.argb;
                safe->syncFromProject();
                safe->setStatus(juce::String("Colour: ") + picked.name);
                safe->emitEdit(true);
            }
        });
}

void AutomationClipEditor::showOptionsMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Copy state");
    menu.addItem(2, "Paste state");
    menu.addSeparator();
    menu.addItem(3, "Flip vertically");
    menu.addItem(4, "Scale levels...");
    menu.addItem(5, "Normalize levels");
    menu.addItem(6, "Decimate points...");
    menu.addItem(7, "Smooth up");
    menu.addSeparator();
    menu.addItem(8, "Create sequence...");
    menu.addItem(9, "Analyze audio file...");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&optionsBtn),
        [safe = juce::Component::SafePointer<AutomationClipEditor>(this)](int choice)
        {
            if (!safe || choice == 0)
                return;
            switch (choice)
            {
                case 1: safe->copyStateToClipboard(); break;
                case 2: safe->pasteStateFromClipboard(); break;
                case 3: safe->flipVertically(); break;
                case 4: safe->openScaleLevelsPrompt(); break;
                case 5: safe->normalizeLevels(); break;
                case 6: safe->openDecimatePrompt(); break;
                case 7: safe->smoothUp(); break;
                case 8: safe->openCreateSequencePrompt(); break;
                case 9: safe->openAnalyzeAudioChooser(); break;
                default: break;
            }
        });
}

void AutomationClipEditor::showAddTargetMenu()
{
    const auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return;

    const auto descriptors = listProjectAutomatableTargets(project);
    if (descriptors.empty())
    {
        setStatus("No automatable targets found");
        return;
    }

    const auto isLinked = [&clip = *ch->automation](const AutomationTarget& t)
    {
        return std::any_of(clip.targets.begin(), clip.targets.end(),
                           [&t](const AutomationTargetLink& link) { return link.target.matchesTarget(t); });
    };

    enum class GroupKey { channel = 0, sampler, hexion, buses, effects, vst3, audioClips, transport };
    const auto groupForDomain = [](AutomationDomain d) -> GroupKey
    {
        switch (d)
        {
            case AutomationDomain::channel: return GroupKey::channel;
            case AutomationDomain::sampler: return GroupKey::sampler;
            case AutomationDomain::hexion: return GroupKey::hexion;
            case AutomationDomain::bus: return GroupKey::buses;
            case AutomationDomain::busEffect: return GroupKey::effects;
            case AutomationDomain::vst3Instrument:
            case AutomationDomain::vst3Effect: return GroupKey::vst3;
            case AutomationDomain::audioClip: return GroupKey::audioClips;
            case AutomationDomain::transportBpm: return GroupKey::transport;
        }
        return GroupKey::channel;
    };

    const std::array<std::pair<GroupKey, const char*>, 8> groupDefs {{
        { GroupKey::channel, "Channel" },
        { GroupKey::sampler, "Sampler" },
        { GroupKey::hexion, "Hexion" },
        { GroupKey::buses, "Mixer Buses" },
        { GroupKey::effects, "Effects" },
        { GroupKey::vst3, "VST3" },
        { GroupKey::audioClips, "Audio Clips" },
        { GroupKey::transport, "Transport BPM" }
    }};

    juce::PopupMenu root;
    for (const auto& [groupKey, groupTitle] : groupDefs)
    {
        std::map<juce::String, std::vector<int>> byCategory;
        for (int i = 0; i < static_cast<int>(descriptors.size()); ++i)
        {
            const auto& desc = descriptors[static_cast<std::size_t>(i)];
            if (groupForDomain(desc.target.domain) == groupKey)
                byCategory[desc.category].push_back(i);
        }
        if (byCategory.empty())
            continue;

        if (groupKey == GroupKey::transport)
        {
            for (const auto& [cat, indices] : byCategory)
            {
                for (int idx : indices)
                {
                    const auto& desc = descriptors[static_cast<std::size_t>(idx)];
                    const bool ticked = isLinked(desc.target);
                    root.addItem(idx + 1, "Transport: " + desc.name + (desc.unit.isNotEmpty() ? " (" + desc.unit.trim() + ")" : ""),
                                 !ticked, ticked);
                }
            }
            continue;
        }

        juce::PopupMenu domainMenu;
        for (const auto& [cat, indices] : byCategory)
        {
            juce::PopupMenu catMenu;
            for (int idx : indices)
            {
                const auto& desc = descriptors[static_cast<std::size_t>(idx)];
                const bool ticked = isLinked(desc.target);
                catMenu.addItem(idx + 1, desc.name, !ticked, ticked);
            }
            domainMenu.addSubMenu(cat, catMenu);
        }
        root.addSubMenu(groupTitle, domainMenu);
    }

    root.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addTargetBtn),
        [safe = juce::Component::SafePointer<AutomationClipEditor>(this), descriptors](int choice)
        {
            if (!safe || choice <= 0 || choice > static_cast<int>(descriptors.size()))
                return;
            safe->addTargetLink(descriptors[static_cast<std::size_t>(choice - 1)].target);
        });
}

void AutomationClipEditor::openScaleLevelsPrompt()
{
    promptWindow = std::make_unique<OptionPromptWindow>(*this, "Scale Levels", OptionPromptWindow::Mode::scaleLevels,
                                                        activeTheme, colors, cornerRadius);
}

void AutomationClipEditor::openDecimatePrompt()
{
    promptWindow = std::make_unique<OptionPromptWindow>(*this, "Decimate Points", OptionPromptWindow::Mode::decimatePoints,
                                                        activeTheme, colors, cornerRadius);
}

void AutomationClipEditor::openCreateSequencePrompt()
{
    promptWindow = std::make_unique<OptionPromptWindow>(*this, "Create Sequence", OptionPromptWindow::Mode::createSequence,
                                                        activeTheme, colors, cornerRadius);
}

void AutomationClipEditor::openAnalyzeAudioChooser()
{
    if (fileChooser != nullptr)
        return;
    fileChooser = std::make_unique<juce::FileChooser>("Analyze audio file for automation envelope",
                                                      juce::File(), "*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff");
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<AutomationClipEditor>(this)](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto file = dialog.getResult();
            safe->fileChooser.reset();
            if (!file.existsAsFile())
                return;

            const auto sample = storage::ProjectSerializer::decodeSample(file);
            if (!sample)
            {
                safe->setStatus("Could not decode audio file");
                return;
            }

            auto nodes = engine::analyzeAudioToEnvelope(*sample, safe->project.bpm);
            if (nodes.empty())
            {
                safe->setStatus("Audio file produced empty envelope");
                return;
            }

            if (auto* ch = safe->findClipChannel(); ch != nullptr && ch->automation)
            {
                ch->automation->nodes = std::move(nodes);
                ch->automation->lengthTicks = std::max<Tick>(ticksPerBar,
                    std::max(ch->automation->lengthTicks, ch->automation->nodes.back().tick));
                safe->syncFromProject();
                safe->setStatus("Analyzed envelope from " + file.getFileName());
                safe->emitEdit(true);
            }
        });
}

void AutomationClipEditor::copyStateToClipboard()
{
    if (const auto* ch = findClipChannel(); ch != nullptr && ch->automation)
    {
        juce::SystemClipboard::copyTextToClipboard(encodeAutomationStateJson(*ch->automation));
        setStatus("Copied automation state to clipboard");
    }
}

void AutomationClipEditor::pasteStateFromClipboard()
{
    auto* ch = findClipChannel();
    if (ch == nullptr || !ch->automation)
        return;

    const auto text = juce::SystemClipboard::getTextFromClipboard();
    AutomationClipData parsed;
    if (!decodeAutomationStateJson(text, parsed))
    {
        setStatus("Clipboard has no valid automation state");
        return;
    }

    auto& dst = *ch->automation;
    dst.minRange = parsed.minRange;
    dst.maxRange = parsed.maxRange;
    dst.timeMult = parsed.timeMult;
    dst.rootNote = parsed.rootNote;
    dst.lfo = parsed.lfo;
    dst.nodes = std::move(parsed.nodes);

    syncFromProject();
    setStatus("Pasted automation state");
    emitEdit(true);
}

// =============================================================================
// Paint & Layout
// =============================================================================
void AutomationClipEditor::paint(juce::Graphics& g)
{
    g.fillAll(colors.bg);

    const auto topHighlight = colors.isLight ? juce::Colours::white.withAlpha(0.55f) : colors.ink.withAlpha(0.08f);
    const float cardRadius = std::clamp(cornerRadius * 0.83f, 2.0f, 10.0f);
    const float smallRadius = std::clamp(cornerRadius * 0.67f, 2.0f, 8.0f);

    const auto header = getLocalBounds().removeFromTop(56);
    g.setColour(colors.surface);
    g.fillRect(header);
    g.setColour(topHighlight);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.setColour(colors.border);
    g.drawHorizontalLine(header.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    // Center live readout pill
    if (!readoutBounds.isEmpty())
    {
        const auto pill = readoutBounds.toFloat();
        g.setColour(colors.canvas);
        g.fillRoundedRectangle(pill, smallRadius);
        g.setColour(livePlaying && liveTelemetry.active ? colors.audio.withAlpha(0.65f) : colors.borderStrong);
        g.drawRoundedRectangle(pill.reduced(0.5f), smallRadius, 1.0f);
        g.setColour(livePlaying && liveTelemetry.active ? colors.audio : colors.ink);
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawFittedText(readoutText, readoutBounds.reduced(8, 2), juce::Justification::centred, 1);
    }

    const auto drawCard = [&](juce::Rectangle<int> r, int headerUnderlineY)
    {
        const auto rf = r.toFloat();
        g.setColour(colors.surface);
        g.fillRoundedRectangle(rf, cardRadius);
        g.setColour(colors.border);
        g.drawRoundedRectangle(rf.reduced(0.5f), cardRadius, 1.0f);
        g.setColour(topHighlight);
        g.drawHorizontalLine(r.getY() + 1, static_cast<float>(r.getX() + 4), static_cast<float>(r.getRight() - 4));
        if (headerUnderlineY > r.getY())
        {
            g.setColour(colors.border.withAlpha(0.75f));
            g.drawHorizontalLine(headerUnderlineY, static_cast<float>(r.getX() + 8), static_cast<float>(r.getRight() - 8));
        }
    };

    auto body = getLocalBounds().withTrimmedTop(56).reduced(8);
    body.removeFromTop(148 + 8); // spline canvas + gap

    auto midRow = body.removeFromTop(198);
    const int mod1W = std::clamp(midRow.getWidth() * 36 / 100, 236, 285);
    const auto mod1Card = midRow.removeFromLeft(mod1W);
    midRow.removeFromLeft(8);
    const auto mod2Card = midRow;

    drawCard(mod1Card, mod1Card.getY() + 26);
    drawCard(mod2Card, mod2Card.getY() + 26);

    // 4-cell live telemetry box in Module 1
    const auto* ch = findClipChannel();
    const double minR = (ch && ch->automation) ? ch->automation->minRange : 0.0;
    const double maxR = (ch && ch->automation) ? ch->automation->maxRange : 1.0;

    AutomationEvalResult displayEval {};
    if (livePlaying && liveTelemetry.active)
    {
        displayEval = { liveTelemetry.raw, liveTelemetry.lfo, liveTelemetry.combined, liveTelemetry.scaled };
    }
    else if (ch && ch->automation)
    {
        displayEval = evaluateAutomationClip(*ch->automation, std::max(0.0, livePlayheadTick));
    }

    const std::array<std::tuple<const char*, juce::String, juce::Colour>, 4> cellDefs {{
        { "RAW SPLINE", formatPct(displayEval.raw), colors.warn },
        { "LFO SIGNAL", formatSignedPct(displayEval.lfo), colors.accent },
        { "COMBINED",   formatPct(displayEval.combined), colors.audio },
        { "SCALED",     formatPct(displayEval.scaled) + " [" + juce::String(static_cast<int>(std::llround(minR * 100.0)))
                            + ".." + juce::String(static_cast<int>(std::llround(maxR * 100.0))) + "%]", colors.signal }
    }};

    for (std::size_t i = 0; i < 4; ++i)
    {
        const auto& cell = telemetryCells[i];
        if (cell.isEmpty())
            continue;
        const auto& [title, val, col] = cellDefs[i];
        const auto cf = cell.toFloat();
        g.setColour(colors.canvas);
        g.fillRoundedRectangle(cf, std::clamp(cornerRadius * 0.58f, 2.0f, 6.0f));
        g.setColour((livePlaying && liveTelemetry.active) ? col.withAlpha(0.55f) : colors.border);
        g.drawRoundedRectangle(cf.reduced(0.5f), std::clamp(cornerRadius * 0.58f, 2.0f, 6.0f), 1.0f);

        auto inner = cell.reduced(6, 3);
        g.setColour(colors.textSec);
        g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
        g.drawText(title, inner.removeFromTop(11), juce::Justification::centredLeft);

        g.setColour(col.withAlpha(livePlaying && liveTelemetry.active ? 1.0f : 0.85f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawFittedText(val, inner, juce::Justification::centredLeft, 1);
    }

    body.removeFromTop(8);
    drawCard(body, body.getY() + 28);
}

void AutomationClipEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(56).reduced(8, 6);

    onLed->setBounds(header.removeFromLeft(34));
    header.removeFromLeft(6);
    colourSwatchBtn->setBounds(header.removeFromLeft(30).reduced(0, 8));
    header.removeFromLeft(8);
    clipNameLabel.setBounds(header.removeFromLeft(165).reduced(0, 8));
    header.removeFromLeft(8);

    auto rootCol = header.removeFromRight(74);
    rootNoteLbl.setBounds(rootCol.removeFromBottom(12));
    rootNoteSpinner->setBounds(rootCol.reduced(2, 3));
    header.removeFromRight(6);

    readoutBounds = header.reduced(4, 7);

    auto body = area.reduced(8);
    splineCanvas->setBounds(body.removeFromTop(148));
    body.removeFromTop(8);

    auto midRow = body.removeFromTop(198);
    const int mod1W = std::clamp(midRow.getWidth() * 36 / 100, 236, 285);
    auto mod1 = midRow.removeFromLeft(mod1W).reduced(8, 6);
    midRow.removeFromLeft(8);
    auto mod2 = midRow.reduced(8, 6);

    // Module 1 layout
    mod1TitleLbl.setBounds(mod1.removeFromTop(20));
    mod1.removeFromTop(8);
    auto m1Knobs = mod1.removeFromTop(66);
    const int k1W = m1Knobs.getWidth() / 3;
    const auto placeKnob = [](juce::Rectangle<int> slot, juce::Slider& k, juce::Label& l)
    {
        l.setBounds(slot.removeFromBottom(13));
        k.setBounds(slot.reduced(2, 0));
    };
    placeKnob(m1Knobs.removeFromLeft(k1W), minKnob, minLbl);
    placeKnob(m1Knobs.removeFromLeft(k1W), maxKnob, maxLbl);
    placeKnob(m1Knobs, timeKnob, timeLbl);

    mod1.removeFromTop(8);
    auto teleTop = mod1.removeFromTop((mod1.getHeight() - 4) / 2);
    mod1.removeFromTop(4);
    auto teleBot = mod1;
    const int cellW = (teleTop.getWidth() - 4) / 2;
    telemetryCells[0] = teleTop.removeFromLeft(cellW);
    teleTop.removeFromLeft(4);
    telemetryCells[1] = teleTop;
    telemetryCells[2] = teleBot.removeFromLeft(cellW);
    teleBot.removeFromLeft(4);
    telemetryCells[3] = teleBot;

    // Module 2 layout
    auto mod2Hdr = mod2.removeFromTop(20);
    lfoModeBtn.setBounds(mod2Hdr.removeFromRight(76));
    mod2Hdr.removeFromRight(6);
    lfoEnableLed->setBounds(mod2Hdr.removeFromRight(52));
    mod2TitleLbl.setBounds(mod2Hdr);
    mod2.removeFromTop(8);

    auto m2Knobs = mod2.removeFromTop(70);
    const int k2W = m2Knobs.getWidth() / 5;
    placeKnob(m2Knobs.removeFromLeft(k2W), lfoSpdKnob, lfoSpdLbl);
    placeKnob(m2Knobs.removeFromLeft(k2W), lfoTensKnob, lfoTensLbl);
    placeKnob(m2Knobs.removeFromLeft(k2W), lfoSkewKnob, lfoSkewLbl);
    placeKnob(m2Knobs.removeFromLeft(k2W), lfoPwKnob, lfoPwLbl);
    placeKnob(m2Knobs, lfoLvlKnob, lfoLvlLbl);

    mod2.removeFromTop(10);
    auto optRow1 = mod2.removeFromTop(26);
    optionsBtn.setBounds(optRow1.removeFromLeft(78));
    optRow1.removeFromLeft(6);
    const int pillW1 = (optRow1.getWidth() - 12) / 3;
    copyPillBtn.setBounds(optRow1.removeFromLeft(pillW1));
    optRow1.removeFromLeft(6);
    pastePillBtn.setBounds(optRow1.removeFromLeft(pillW1));
    optRow1.removeFromLeft(6);
    flipPillBtn.setBounds(optRow1);

    mod2.removeFromTop(6);
    auto optRow2 = mod2.removeFromTop(26);
    const int pillW2 = (optRow2.getWidth() - 18) / 4;
    normPillBtn.setBounds(optRow2.removeFromLeft(pillW2));
    optRow2.removeFromLeft(6);
    smoothPillBtn.setBounds(optRow2.removeFromLeft(pillW2));
    optRow2.removeFromLeft(6);
    seqPillBtn.setBounds(optRow2.removeFromLeft(pillW2));
    optRow2.removeFromLeft(6);
    analyzePillBtn.setBounds(optRow2);

    // Module 3 layout
    body.removeFromTop(8);
    auto mod3 = body.reduced(8, 6);
    auto mod3Hdr = mod3.removeFromTop(24);
    selectPlaylistBtn.setBounds(mod3Hdr.removeFromRight(106));
    mod3Hdr.removeFromRight(4);
    convertEventsBtn.setBounds(mod3Hdr.removeFromRight(114));
    mod3Hdr.removeFromRight(4);
    animateBtn.setBounds(mod3Hdr.removeFromRight(62));
    mod3Hdr.removeFromRight(4);
    locateBtn.setBounds(mod3Hdr.removeFromRight(58));
    mod3Hdr.removeFromRight(4);
    editFormulaBtn.setBounds(mod3Hdr.removeFromRight(66));
    mod3Hdr.removeFromRight(4);
    removeTargetBtn.setBounds(mod3Hdr.removeFromRight(28));
    mod3Hdr.removeFromRight(4);
    addTargetBtn.setBounds(mod3Hdr.removeFromRight(28));
    mod3Hdr.removeFromRight(8);
    mod3TitleLbl.setBounds(mod3Hdr);

    mod3.removeFromTop(6);
    targetListBox.setBounds(mod3);
}

// =============================================================================
// AutomationClipWindow
// =============================================================================
AutomationClipWindow::AutomationClipWindow(const juce::String& title,
                                           std::unique_ptr<AutomationClipEditor> content,
                                           PluginWindowHost* host,
                                           const WorkspaceTheme* theme)
    : PluginWindowFrame(title,
                        host,
                        theme,
                        juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setResizable(true, false);
    setResizeLimits(660, 540, 1180, 920);
    setContentOwned(content.release(), true);
    if (theme != nullptr)
    {
        if (auto* ed = getEditor())
            ed->applyTheme(*theme);
    }
    placeAttachedInitial(getWidth(), getHeight());
}

AutomationClipWindow::AutomationClipWindow(int channelId, Project& project)
    : AutomationClipWindow(
          [&project, channelId]() -> juce::String
          {
              const auto* ch = project.findAutomationChannel(channelId);
              return ch != nullptr ? (ch->name + " - Automation Clip") : juce::String("Automation Clip");
          }(),
          std::make_unique<AutomationClipEditor>(channelId, project),
          nullptr,
          nullptr)
{}

AutomationClipWindow::~AutomationClipWindow()
{
    clearContentComponent();
}

void AutomationClipWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (auto* ed = getEditor())
        ed->applyTheme(theme);
}

AutomationClipEditor* AutomationClipWindow::getEditor() const noexcept
{
    return dynamic_cast<AutomationClipEditor*>(getContentComponent());
}

AutomationClipEditor& AutomationClipWindow::editor()
{
    return *static_cast<AutomationClipEditor*>(getContentComponent());
}

void AutomationClipWindow::updateTitle(const juce::String& channelName)
{
    setName(channelName + " - Automation Clip");
}

void AutomationClipWindow::syncFromProject()
{
    if (auto* ed = getEditor())
        ed->syncFromProject();
}

void AutomationClipWindow::updateLiveTelemetry(const AutomationTelemetry& telemetry,
                                               double playheadLocalTick,
                                               bool playing,
                                               const std::vector<double>& targetOutputs)
{
    if (auto* ed = getEditor())
        ed->updateLiveTelemetry(telemetry, playheadLocalTick, playing, targetOutputs);
}

bool AutomationClipWindow::isEditing() const noexcept
{
    if (const auto* ed = getEditor())
        return ed->isEditing();
    return false;
}

void AutomationClipWindow::finishGesture()
{
    if (auto* ed = getEditor())
        ed->finishGesture();
}

void AutomationClipWindow::closeButtonPressed()
{
    if (auto* ed = getEditor())
    {
        ed->finishGesture();
        ed->closeMappingFormulaDialog();
    }
    setVisible(false);
}

bool AutomationClipWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    const auto shortcut = onShortcut;
    const auto safe = SafePointer<AutomationClipWindow>(this);
    if (shortcut && shortcut(key))
        return true;
    return safe && PluginWindowFrame::keyPressed(key);
}
} // namespace musika::ui
