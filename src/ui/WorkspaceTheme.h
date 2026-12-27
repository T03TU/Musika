// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>

namespace musika::ui
{
class WorkspaceTheme;

namespace workspace
{
struct Palette
{
    juce::Colour background, panel, canvas, raised, line, text, muted, accent, audio, signal;
};

inline constexpr int presetCount = 9;

inline const std::array<const char*, presetCount> names {
    "Slate",
    "Midnight",
    "Warm Studio",
    "FL Carbon",
    "Obsidian",
    "Nordic Frost",
    "Emerald Lab",
    "Crimson Dark",
    "Daylight Studio"
};

inline const std::array<Palette, presetCount> palettes {
    Palette { juce::Colour(0xff101419), juce::Colour(0xff191f27), juce::Colour(0xff131920), juce::Colour(0xff222c36),
              juce::Colour(0xff35414e), juce::Colour(0xffedf3f8), juce::Colour(0xffa8b6c4), juce::Colour(0xff71e1c0),
              juce::Colour(0xff8ebdf7), juce::Colour(0xffb9e488) },
    Palette { juce::Colour(0xff15121e), juce::Colour(0xff201b31), juce::Colour(0xff191526), juce::Colour(0xff2c2542),
              juce::Colour(0xff433856), juce::Colour(0xfff2eef9), juce::Colour(0xffbdb1d1), juce::Colour(0xffcab0ff),
              juce::Colour(0xff92c7fb), juce::Colour(0xffa8e4c0) },
    Palette { juce::Colour(0xff181512), juce::Colour(0xff24201c), juce::Colour(0xff1d1916), juce::Colour(0xff312a24),
              juce::Colour(0xff493c31), juce::Colour(0xfff7efe6), juce::Colour(0xffc7b7a8), juce::Colour(0xfff3ba73),
              juce::Colour(0xff9ac9d2), juce::Colour(0xffc1d993) },
    Palette { juce::Colour(0xff1b1e23), juce::Colour(0xff242830), juce::Colour(0xff16181d), juce::Colour(0xff2e333d),
              juce::Colour(0xff424956), juce::Colour(0xffedf1f5), juce::Colour(0xff9ba5b4), juce::Colour(0xffff8c2e),
              juce::Colour(0xff70d6ff), juce::Colour(0xff9ee37d) },
    Palette { juce::Colour(0xff0e1015), juce::Colour(0xff171b24), juce::Colour(0xff11141c), juce::Colour(0xff212734),
              juce::Colour(0xff343d4f), juce::Colour(0xffedf2f7), juce::Colour(0xff99a5b8), juce::Colour(0xff818cf8),
              juce::Colour(0xff38bdf8), juce::Colour(0xff4ade80) },
    Palette { juce::Colour(0xff161e26), juce::Colour(0xff1f2a35), juce::Colour(0xff18222b), juce::Colour(0xff293846),
              juce::Colour(0xff3e5264), juce::Colour(0xffeef6fc), juce::Colour(0xffa2b8cc), juce::Colour(0xff7cc4ff),
              juce::Colour(0xff67e8f9), juce::Colour(0xff86efac) },
    Palette { juce::Colour(0xff0d1512), juce::Colour(0xff15221d), juce::Colour(0xff101a16), juce::Colour(0xff1e3029),
              juce::Colour(0xff314b40), juce::Colour(0xffebf7f1), juce::Colour(0xff95b8a8), juce::Colour(0xff3fe08c),
              juce::Colour(0xff5eead4), juce::Colour(0xffbef264) },
    Palette { juce::Colour(0xff161013), juce::Colour(0xff23191e), juce::Colour(0xff1b1317), juce::Colour(0xff31232a),
              juce::Colour(0xff4d3742), juce::Colour(0xfff8eef2), juce::Colour(0xffc2a3b0), juce::Colour(0xffff5c77),
              juce::Colour(0xfff472b6), juce::Colour(0xfffbbf24) },
    Palette { juce::Colour(0xffe6eaf0), juce::Colour(0xfff3f5f8), juce::Colour(0xffdce1e8), juce::Colour(0xffffffff),
              juce::Colour(0xffbfc7d4), juce::Colour(0xff1a202c), juce::Colour(0xff5a6577), juce::Colour(0xff2563eb),
              juce::Colour(0xff0284c7), juce::Colour(0xff16a34a) }
};

struct ThemeOverrides
{
    static constexpr float minContrast = 0.5f;
    static constexpr float maxContrast = 1.5f;
    static constexpr float defaultContrast = 1.0f;
    static constexpr float minCornerRadius = 0.0f;
    static constexpr float maxCornerRadius = 14.0f;
    static constexpr float defaultCornerRadius = 6.0f;

    std::optional<juce::Colour> background, panel, canvas, raised, line, text, muted, accent, audio, signal;
    float contrast { defaultContrast };
    float cornerRadius { defaultCornerRadius };

    bool hasAnyColourOverride() const noexcept
    {
        return background.has_value() || panel.has_value() || canvas.has_value() || raised.has_value()
            || line.has_value() || text.has_value() || muted.has_value() || accent.has_value()
            || audio.has_value() || signal.has_value();
    }

    bool isDefault() const noexcept
    {
        return !hasAnyColourOverride()
            && std::abs(contrast - defaultContrast) < 1e-4f
            && std::abs(cornerRadius - defaultCornerRadius) < 1e-4f;
    }

    void sanitise() noexcept
    {
        if (!std::isfinite(contrast))
            contrast = defaultContrast;
        contrast = juce::jlimit(minContrast, maxContrast, contrast);

        if (!std::isfinite(cornerRadius))
            cornerRadius = defaultCornerRadius;
        cornerRadius = juce::jlimit(minCornerRadius, maxCornerRadius, cornerRadius);
    }

    static std::optional<juce::Colour> parseHexColour(juce::String raw)
    {
        raw = raw.trim();
        if (raw.isEmpty())
            return std::nullopt;
        if (raw.startsWithChar('#'))
            raw = raw.substring(1);
        else if (raw.startsWithIgnoreCase("0x"))
            raw = raw.substring(2);

        if (raw.length() == 6)
            raw = "ff" + raw;
        if (raw.length() != 8 || !raw.containsOnly("0123456789abcdefABCDEF"))
            return std::nullopt;

        return juce::Colour(static_cast<juce::uint32>(raw.getHexValue32()));
    }

    static juce::String formatHexColour(juce::Colour colour)
    {
        return "#" + colour.toDisplayString(colour.getAlpha() != 0xff);
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("themeOverrides");
        xml->setAttribute("contrast", static_cast<double>(contrast));
        xml->setAttribute("cornerRadius", static_cast<double>(cornerRadius));

        const auto writeColour = [&](const char* attr, const std::optional<juce::Colour>& value)
        {
            if (value.has_value())
                xml->setAttribute(attr, formatHexColour(*value));
        };
        writeColour("background", background);
        writeColour("panel", panel);
        writeColour("canvas", canvas);
        writeColour("raised", raised);
        writeColour("line", line);
        writeColour("text", text);
        writeColour("muted", muted);
        writeColour("accent", accent);
        writeColour("audio", audio);
        writeColour("signal", signal);
        return xml;
    }

    static ThemeOverrides fromXml(const juce::XmlElement* xml, std::optional<juce::Colour> legacyAccent = std::nullopt)
    {
        ThemeOverrides result;
        if (xml != nullptr)
        {
            result.contrast = static_cast<float>(xml->getDoubleAttribute("contrast", defaultContrast));
            result.cornerRadius = static_cast<float>(xml->getDoubleAttribute("cornerRadius", defaultCornerRadius));

            const auto readColour = [&](const char* attr) -> std::optional<juce::Colour>
            {
                if (!xml->hasAttribute(attr))
                    return std::nullopt;
                return parseHexColour(xml->getStringAttribute(attr));
            };
            result.background = readColour("background");
            result.panel = readColour("panel");
            result.canvas = readColour("canvas");
            result.raised = readColour("raised");
            result.line = readColour("line");
            result.text = readColour("text");
            result.muted = readColour("muted");
            result.accent = readColour("accent");
            result.audio = readColour("audio");
            result.signal = readColour("signal");
        }
        if (!result.accent.has_value() && legacyAccent.has_value())
            result.accent = legacyAccent;
        result.sanitise();
        return result;
    }

    bool operator==(const ThemeOverrides&) const noexcept = default;
};

inline Palette resolvePalette(int preset, const ThemeOverrides& overrides)
{
    const int clampedPreset = juce::jlimit(0, presetCount - 1, preset);
    Palette p = palettes[static_cast<std::size_t>(clampedPreset)];

    if (overrides.background) p.background = *overrides.background;
    if (overrides.panel)      p.panel      = *overrides.panel;
    if (overrides.canvas)     p.canvas     = *overrides.canvas;
    if (overrides.raised)     p.raised     = *overrides.raised;
    if (overrides.line)       p.line       = *overrides.line;
    if (overrides.text)       p.text       = *overrides.text;
    if (overrides.muted)      p.muted      = *overrides.muted;
    if (overrides.accent)     p.accent     = *overrides.accent;
    if (overrides.audio)      p.audio      = *overrides.audio;
    if (overrides.signal)     p.signal     = *overrides.signal;

    const float contrast = juce::jlimit(ThemeOverrides::minContrast, ThemeOverrides::maxContrast,
                                        std::isfinite(overrides.contrast) ? overrides.contrast : ThemeOverrides::defaultContrast);
    if (std::abs(contrast - ThemeOverrides::defaultContrast) > 1e-4f)
    {
        const bool isLight = p.background.getPerceivedBrightness() > 0.5f;
        const float delta = contrast - 1.0f;
        if (delta > 0.0f)
        {
            const float amount = juce::jlimit(0.0f, 1.0f, delta * 0.7f);
            const auto extremeBg = isLight ? juce::Colours::white : juce::Colours::black;
            const auto extremeFg = isLight ? juce::Colours::black : juce::Colours::white;
            p.background = p.background.interpolatedWith(extremeBg, amount * 0.35f);
            p.canvas     = p.canvas.interpolatedWith(extremeBg, amount * 0.25f);
            p.raised     = p.raised.interpolatedWith(extremeFg, amount * 0.10f);
            p.line       = p.line.interpolatedWith(p.text, amount * 0.35f);
            p.muted      = p.muted.interpolatedWith(p.text, amount * 0.30f);
            p.text       = p.text.interpolatedWith(extremeFg, amount * 0.40f);
        }
        else
        {
            const float amount = juce::jlimit(0.0f, 1.0f, (-delta) * 0.75f);
            p.panel  = p.panel.interpolatedWith(p.background, amount * 0.45f);
            p.canvas = p.canvas.interpolatedWith(p.background, amount * 0.45f);
            p.raised = p.raised.interpolatedWith(p.background, amount * 0.45f);
            p.line   = p.line.interpolatedWith(p.background, amount * 0.50f);
            p.muted  = p.muted.interpolatedWith(p.background, amount * 0.35f);
            p.text   = p.text.interpolatedWith(p.background, amount * 0.25f);
        }
    }

    return p;
}

struct PluginColours
{
    bool isLight { false };
    juce::Colour bg, surface, canvas, elevated, elevatedHover;
    juce::Colour border, borderStrong;
    juce::Colour ink, textSec, textMuted;
    juce::Colour accent, accentSoft, accentBorder, onAccent;
    juce::Colour audio, audioSoft, audioBorder;
    juce::Colour signal, signalSoft;
    juce::Colour warn, warnSoft, warnBorder;
    juce::Colour crit, critSoft, critBorder;
    juce::Colour lcdBg, lcdText;
};

inline PluginColours resolvePluginColours(const Palette& p) noexcept
{
    const bool isLight = p.background.getPerceivedBrightness() > 0.5f;
    PluginColours c;
    c.isLight = isLight;

    c.bg = p.background;
    c.surface = p.panel;
    c.canvas = p.canvas;
    c.elevated = p.raised;
    c.elevatedHover = isLight ? p.raised.darker(0.06f) : p.raised.brighter(0.09f);

    c.border = p.line;
    c.borderStrong = isLight ? p.line.darker(0.22f) : p.line.brighter(0.22f);

    c.ink = p.text;
    c.textSec = p.muted;
    c.textMuted = p.muted.interpolatedWith(p.panel, isLight ? 0.28f : 0.32f);

    c.accent = p.accent;
    c.accentSoft = p.accent.withAlpha(isLight ? 0.14f : 0.16f);
    c.accentBorder = p.accent.withAlpha(isLight ? 0.45f : 0.50f);
    c.onAccent = p.accent.contrasting();

    c.audio = p.audio;
    c.audioSoft = p.audio.withAlpha(isLight ? 0.14f : 0.16f);
    c.audioBorder = p.audio.withAlpha(isLight ? 0.45f : 0.50f);

    c.signal = p.signal;
    c.signalSoft = p.signal.withAlpha(isLight ? 0.14f : 0.16f);

    const auto baseWarn = isLight ? juce::Colour(0xffb45309) : juce::Colour(0xfff59e0b);
    c.warn = baseWarn;
    c.warnSoft = baseWarn.withAlpha(isLight ? 0.13f : 0.16f);
    c.warnBorder = baseWarn.withAlpha(isLight ? 0.42f : 0.48f);

    const auto baseCrit = isLight ? juce::Colour(0xffb91c1c) : juce::Colour(0xffef4444);
    c.crit = baseCrit;
    c.critSoft = baseCrit.withAlpha(isLight ? 0.12f : 0.16f);
    c.critBorder = baseCrit.withAlpha(isLight ? 0.42f : 0.48f);

    c.lcdBg = isLight ? p.canvas.darker(0.08f) : p.canvas.darker(0.35f);
    c.lcdText = isLight ? p.text : p.accent.interpolatedWith(p.text, 0.25f);

    return c;
}

const Palette& colours(const juce::Component&);
PluginColours pluginColours(const juce::Component&);
float cornerRadius(const juce::Component&) noexcept;

inline juce::Font font(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}
}

class WorkspaceTheme final : public juce::LookAndFeel_V4
{
public:
    static constexpr int customTitleBarHeight = 32;
    static constexpr int pluginTitleBarHeight = 30;

    WorkspaceTheme() { apply(0, workspace::ThemeOverrides{}); }

    const workspace::Palette& colours() const noexcept { return palette; }
    workspace::PluginColours pluginColours() const noexcept { return workspace::resolvePluginColours(palette); }
    const workspace::ThemeOverrides& overrides() const noexcept { return activeOverrides; }
    int presetIndex() const noexcept { return activePreset; }
    float cornerRadius() const noexcept { return activeOverrides.cornerRadius; }
    float contrast() const noexcept { return activeOverrides.contrast; }

    void apply(int preset, const workspace::ThemeOverrides& overrides = {})
    {
        activePreset = juce::jlimit(0, workspace::presetCount - 1, preset);
        activeOverrides = overrides;
        activeOverrides.sanitise();
        palette = workspace::resolvePalette(activePreset, activeOverrides);

        const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = palette;
        const auto onAccent = accent.contrasting();
        const bool isLight = background.getPerceivedBrightness() > 0.5f;
        auto scheme = isLight ? getLightColourScheme() : getDarkColourScheme();
        scheme.setUIColour(ColourScheme::windowBackground, background);
        scheme.setUIColour(ColourScheme::widgetBackground, raised);
        scheme.setUIColour(ColourScheme::menuBackground, panel);
        scheme.setUIColour(ColourScheme::defaultText, text);
        scheme.setUIColour(ColourScheme::highlightedFill, accent);
        scheme.setUIColour(ColourScheme::highlightedText, onAccent);
        setColourScheme(scheme);

        setColour(juce::ResizableWindow::backgroundColourId, background);
        setColour(juce::DocumentWindow::textColourId, text);
        setColour(juce::AlertWindow::backgroundColourId, panel);
        setColour(juce::AlertWindow::textColourId, text);
        setColour(juce::AlertWindow::outlineColourId, line);
        setColour(juce::PopupMenu::backgroundColourId, panel);
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour(juce::PopupMenu::highlightedTextColourId, onAccent);
        setColour(juce::TabbedButtonBar::tabOutlineColourId, line);
        setColour(juce::TabbedButtonBar::frontOutlineColourId, accent);
        setColour(juce::TabbedButtonBar::tabTextColourId, muted);
        setColour(juce::TabbedButtonBar::frontTextColourId, text);
        setColour(juce::Label::textColourId, text);
        setColour(juce::ComboBox::backgroundColourId, canvas);
        setColour(juce::ComboBox::outlineColourId, line);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::TextEditor::backgroundColourId, canvas);
        setColour(juce::TextEditor::textColourId, text);
        setColour(juce::TextEditor::outlineColourId, line);
        setColour(juce::TextEditor::focusedOutlineColourId, accent);
        setColour(juce::ListBox::backgroundColourId, canvas);
        setColour(juce::Slider::backgroundColourId, canvas);
        setColour(juce::Slider::thumbColourId, accent);
        setColour(juce::Slider::trackColourId, accent.withAlpha(0.5f));
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::Slider::textBoxBackgroundColourId, canvas);
        setColour(juce::Slider::textBoxOutlineColourId, line);
        setColour(juce::ScrollBar::thumbColourId, muted.withAlpha(0.42f));
    }

    void apply(int preset, std::optional<juce::Colour> customAccent)
    {
        workspace::ThemeOverrides overrides;
        overrides.accent = customAccent;
        apply(preset, overrides);
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return workspace::font(13.0f); }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float start, float end, juce::Slider& slider) override
    {
        const auto radius = 0.5f * static_cast<float>(std::min(width, height)) - 5.0f;
        if (radius <= 2.0f)
            return;
        const juce::Point<float> centre(x + width * 0.5f, y + height * 0.5f);
        const auto dial = juce::Rectangle<float>(radius * 1.5f, radius * 1.5f).withCentre(centre);
        auto accent = slider.isColourSpecified(juce::Slider::rotarySliderFillColourId)
            ? slider.findColour(juce::Slider::rotarySliderFillColourId) : palette.accent;
        const auto opacity = slider.isEnabled() ? 1.0f : 0.36f;
        g.setOpacity(opacity);
        g.setColour(palette.background.withAlpha(opacity));
        g.fillEllipse(dial.translated(0.0f, 2.0f));
        g.setGradientFill(juce::ColourGradient(palette.raised.withAlpha(opacity), dial.getX(), dial.getY(),
                                              palette.canvas.withAlpha(opacity), dial.getRight(), dial.getBottom(), false));
        g.fillEllipse(dial);
        g.setColour(palette.line.withAlpha(opacity));
        g.drawEllipse(dial, 1.0f);

        const auto drawArc = [&](float from, float to, juce::Colour colour)
        {
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, from, to, true);
            g.setColour(colour.withAlpha(opacity));
            g.strokePath(arc, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        const auto current = start + position * (end - start);
        drawArc(start, end, palette.line);
        if (current > start)
            drawArc(start, current, accent);
        g.setColour(accent.withAlpha(opacity));
        g.drawLine({ centre.getPointOnCircumference(radius * 0.29f, current),
                     centre.getPointOnCircumference(radius * 0.61f, current) }, 2.4f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool hovered, bool pressed) override
    {
        const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = palette;
        const auto role = button.getComponentID();
        const bool primary = role == "primary";
        const bool nav = role == "navigation";
        const bool selected = button.getToggleState();
        const auto area = button.getLocalBounds().toFloat().reduced(0.5f);
        const auto radius = activeOverrides.cornerRadius;
        auto fill = primary ? accent : selected ? accent.withAlpha(0.16f) : nav ? panel : raised;
        if (pressed)
            fill = fill.darker(0.2f);
        else if (hovered)
            fill = fill.brighter(0.13f);
        g.setColour(fill.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.55f));
        g.fillRoundedRectangle(area, radius);
        if (!nav || selected || button.hasKeyboardFocus(false))
        {
            g.setColour(button.hasKeyboardFocus(false) ? audio : selected ? accent.withAlpha(0.6f) : line);
            g.drawRoundedRectangle(area, radius, 1.0f);
        }
        if (nav && selected)
        {
            g.setColour(accent);
            g.fillRoundedRectangle(1.0f, 7.0f, 3.0f, area.getHeight() - 14.0f, 1.5f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const auto role = button.getComponentID();
        const bool primary = role == "primary";
        const bool nav = role == "navigation";
        const auto colour = primary ? palette.accent.contrasting() : button.getToggleState() ? palette.accent : palette.text;
        g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
        g.setFont(workspace::font(nav ? 14.0f : 13.0f, primary || nav ? juce::Font::bold : juce::Font::plain));
        const auto area = button.getLocalBounds().reduced(nav ? 12 : 4, 2);
        g.drawFittedText(button.getButtonText(), area, juce::Justification::centred, 1);
    }

    void drawDocumentWindowTitleBar(juce::DocumentWindow& window, juce::Graphics& g,
                                     int w, int h, int titleSpaceX, int titleSpaceW,
                                     const juce::Image* icon, bool drawTitleTextOnLeft) override
    {
        const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = palette;

        g.setGradientFill(juce::ColourGradient(panel, 0.0f, 0.0f, background, 0.0f, static_cast<float>(h), false));
        g.fillRect(0, 0, w, h);

        g.setColour(accent);
        g.fillRect(0, 0, w, 2);

        g.setColour(line);
        g.fillRect(0, h - 1, w, 1);

        int textLeft = titleSpaceX;
        int textWidth = titleSpaceW;
        if (icon != nullptr && icon->isValid())
        {
            const int iconSize = juce::jmin(18, h - 10);
            const int iconY = (h - iconSize) / 2;
            const int iconX = textLeft + 8;
            g.drawImageWithin(*icon, iconX, iconY, iconSize, iconSize,
                              juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            textLeft = iconX + iconSize + 8;
            textWidth = juce::jmax(0, titleSpaceX + titleSpaceW - textLeft);
        }
        else
        {
            textLeft += 10;
            textWidth = juce::jmax(0, textWidth - 10);
        }

        const float dotSize = 5.0f;
        const float dotX = static_cast<float>(textLeft);
        const float dotY = (static_cast<float>(h) - dotSize) * 0.5f;
        g.setColour(accent);
        g.fillEllipse(dotX, dotY, dotSize, dotSize);

        textLeft += 11;
        textWidth = juce::jmax(0, textWidth - 11);

        g.setColour(text);
        g.setFont(workspace::font(13.0f, juce::Font::bold));
        const auto justification = drawTitleTextOnLeft ? juce::Justification::centredLeft : juce::Justification::centred;
        g.drawText(window.getName(), textLeft, 1, textWidth, h - 2, justification, true);
    }

    juce::Button* createDocumentWindowButton(int buttonType) override
    {
        return new MusikaWindowButton(buttonType);
    }

    void positionDocumentWindowButtons(juce::DocumentWindow&,
                                       int titleBarX, int titleBarY, int titleBarW, int titleBarH,
                                       juce::Button* minimiseButton,
                                       juce::Button* maximiseButton,
                                       juce::Button* closeButton,
                                       bool positionTitleBarButtonsOnLeft) override
    {
        constexpr int buttonWidth = 36;
        const int buttonHeight = titleBarH;
        const std::array<juce::Button*, 3> buttons { closeButton, maximiseButton, minimiseButton };

        if (positionTitleBarButtonsOnLeft)
        {
            int x = titleBarX;
            for (auto* btn : { closeButton, minimiseButton, maximiseButton })
            {
                if (btn != nullptr)
                {
                    btn->setBounds(x, titleBarY, buttonWidth, buttonHeight);
                    x += buttonWidth;
                }
            }
            return;
        }

        int x = titleBarX + titleBarW;
        for (auto* btn : buttons)
        {
            if (btn != nullptr)
            {
                x -= buttonWidth;
                btn->setBounds(x, titleBarY, buttonWidth, buttonHeight);
            }
        }
    }

private:
    class MusikaWindowButton final : public juce::Button
    {
    public:
        explicit MusikaWindowButton(int type)
            : juce::Button(type == juce::DocumentWindow::closeButton ? "Close"
                         : type == juce::DocumentWindow::maximiseButton ? "Maximise" : "Minimise"),
              buttonType(type)
        {
            setWantsKeyboardFocus(false);
        }

        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
        {
            const auto& pal = workspace::colours(*this);
            const auto bounds = getLocalBounds().toFloat();
            const bool isClose = buttonType == juce::DocumentWindow::closeButton;

            if (shouldDrawButtonAsDown)
                g.setColour(isClose ? juce::Colour(0xffc9303e) : pal.raised.darker(0.15f));
            else if (shouldDrawButtonAsHighlighted)
                g.setColour(isClose ? juce::Colour(0xffe04355) : pal.raised);
            else
                g.setColour(juce::Colours::transparentBlack);

            if (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
                g.fillRect(bounds);

            const auto iconColour = (isClose && (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown))
                ? juce::Colours::white
                : (shouldDrawButtonAsHighlighted ? pal.text : pal.muted);
            g.setColour(iconColour);

            const auto cx = bounds.getCentreX();
            const auto cy = bounds.getCentreY();
            constexpr float stroke = 1.4f;

            if (buttonType == juce::DocumentWindow::minimiseButton)
            {
                g.fillRect(cx - 5.0f, cy + 3.0f, 10.0f, stroke);
            }
            else if (buttonType == juce::DocumentWindow::maximiseButton)
            {
                bool maximised = getToggleState();
                if (const auto* dw = findParentComponentOfClass<juce::DocumentWindow>())
                    maximised = maximised || dw->isFullScreen();

                if (maximised)
                {
                    g.drawRect(cx - 3.0f, cy - 5.0f, 7.5f, 7.5f, stroke);
                    g.setColour(pal.background);
                    g.fillRect(cx - 5.0f, cy - 2.5f, 7.5f, 7.5f);
                    g.setColour(iconColour);
                    g.drawRect(cx - 5.0f, cy - 2.5f, 7.5f, 7.5f, stroke);
                }
                else
                {
                    g.drawRect(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f, stroke);
                }
            }
            else if (isClose)
            {
                juce::Path cross;
                cross.startNewSubPath(cx - 4.5f, cy - 4.5f);
                cross.lineTo(cx + 4.5f, cy + 4.5f);
                cross.startNewSubPath(cx + 4.5f, cy - 4.5f);
                cross.lineTo(cx - 4.5f, cy + 4.5f);
                g.strokePath(cross, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
            }
        }

    private:
        int buttonType;
    };

    int activePreset { 0 };
    workspace::ThemeOverrides activeOverrides;
    workspace::Palette palette;
};

inline const workspace::Palette& workspace::colours(const juce::Component& component)
{
    if (const auto* theme = dynamic_cast<const WorkspaceTheme*>(&component.getLookAndFeel()))
        return theme->colours();
    return palettes.front();
}

inline workspace::PluginColours workspace::pluginColours(const juce::Component& component)
{
    return resolvePluginColours(colours(component));
}

inline float workspace::cornerRadius(const juce::Component& component) noexcept
{
    if (const auto* theme = dynamic_cast<const WorkspaceTheme*>(&component.getLookAndFeel()))
        return theme->cornerRadius();
    return ThemeOverrides::defaultCornerRadius;
}
}
