// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "KinetikEditor.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace musika::ui
{
using namespace kinetik;

namespace
{
constexpr int kTopBarHeight = 56;
constexpr int kBannerHeight = 34;
constexpr int kPad = 12;
constexpr int kGap = 8;
constexpr int kLoadWavMenuId = 10000;
constexpr int kCustomKitMenuId = 4;

juce::Colour overlayTint(const workspace::PluginColours& c, float alpha) noexcept
{
    return (c.isLight ? juce::Colours::black : juce::Colours::white).withAlpha(alpha);
}

juce::Font makeFont(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}

juce::Font makeMono(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), size, style));
}

void drawCard(juce::Graphics& g, juce::Rectangle<int> r, float radius,
              juce::Colour fill, juce::Colour stroke)
{
    if (r.isEmpty())
        return;
    const auto rf = r.toFloat();
    g.setColour(fill);
    g.fillRoundedRectangle(rf, radius);
    g.setColour(stroke);
    g.drawRoundedRectangle(rf.reduced(0.5f), radius, 1.0f);
}

void styleLabel(juce::Label& lbl, const juce::String& text, float size,
                juce::Colour col, int style = juce::Font::plain,
                juce::Justification just = juce::Justification::centredLeft,
                bool mono = false)
{
    lbl.setText(text, juce::dontSendNotification);
    lbl.setFont(mono ? makeMono(size, style) : makeFont(size, style));
    lbl.setColour(juce::Label::textColourId, col);
    lbl.setJustificationType(just);
    lbl.setBorderSize(juce::BorderSize<int>(0));
}

juce::String formatMidiNote(int note)
{
    static constexpr std::array<const char*, 12> names {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int clamped = std::clamp(note, 0, 127);
    const int octave = (clamped / 12) - 1;
    return juce::String(names[static_cast<std::size_t>(clamped % 12)]) + juce::String(octave);
}

juce::String formatPadMidiBadge(int note)
{
    return formatMidiNote(note) + " / " + juce::String(std::clamp(note, 0, 127));
}

juce::String formatMs(float ms)
{
    if (ms >= 1000.0f)
        return juce::String(ms / 1000.0f, 2) + " s";
    if (ms >= 100.0f)
        return juce::String(juce::roundToInt(ms)) + " ms";
    return juce::String(ms, 1) + " ms";
}

juce::String formatHz(float hz)
{
    if (hz >= 1000.0f)
        return juce::String(hz / 1000.0f, 1) + " kHz";
    return juce::String(juce::roundToInt(hz)) + " Hz";
}

juce::String formatPan(float pan)
{
    const int pct = juce::roundToInt(pan * 100.0f);
    if (std::abs(pct) <= 1)
        return "C";
    return pct < 0 ? ("L" + juce::String(-pct)) : ("R" + juce::String(pct));
}

juce::String formatBytesMb(std::size_t bytes)
{
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 10.0)
        return juce::String(mb, 0) + " MB";
    if (mb >= 0.1)
        return juce::String(mb, 1) + " MB";
    return juce::String(mb > 0.0 ? 0.1 : 0.0, 1) + " MB";
}

juce::String chokeText(int group)
{
    if (group >= 1 && group <= maxChokeGroups)
        return "CH" + juce::String(group);
    return "None";
}

juce::Colour confidenceColour(MatchConfidence c, const workspace::PluginColours& col) noexcept
{
    switch (c)
    {
        case MatchConfidence::high:         return col.signal;
        case MatchConfidence::medium:       return col.audio;
        case MatchConfidence::ambiguous:    return col.warn;
        case MatchConfidence::unrecognized: return col.crit;
    }
    return col.textMuted;
}

// Bottom-to-top MPC 4x4 laptop key layout matching padKeyLabel():
// Row 0 (bottom): Z=0, X=1, C=2, V=3
// Row 1:          A=4, S=5, D=6, F=7
// Row 2:          Q=8, W=9, E=10, R=11
// Row 3 (top):    1=12, 2=13, 3=14, 4=15
int bankPadForKeyCode(int keyCode) noexcept
{
    const auto upper = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(keyCode));
    switch (upper)
    {
        case 'Z': return 0;
        case 'X': return 1;
        case 'C': return 2;
        case 'V': return 3;
        case 'A': return 4;
        case 'S': return 5;
        case 'D': return 6;
        case 'F': return 7;
        case 'Q': return 8;
        case 'W': return 9;
        case 'E': return 10;
        case 'R': return 11;
        case '1': return 12;
        case '2': return 13;
        case '3': return 14;
        case '4': return 15;
        default:  return -1;
    }
}

void setupSlider(juce::Slider& s, double lo, double hi, double step, juce::Colour accent, double skewMid = -1.0)
{
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setRange(lo, hi, step);
    if (skewMid > lo && skewMid < hi)
        s.setSkewFactorFromMidPoint(skewMid);
    s.setColour(juce::Slider::trackColourId, accent);
}
} // namespace

// ============================================================================
// Theme-Synced LookAndFeel
// ============================================================================
class KinetikEditor::Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        applyColours(colours, radius);
    }

    void applyColours(const workspace::PluginColours& c, float cornerR)
    {
        colours = c;
        radius = cornerR;

        setColour(juce::ResizableWindow::backgroundColourId, c.bg);
        setColour(juce::PopupMenu::backgroundColourId, c.surface);
        setColour(juce::PopupMenu::textColourId, c.ink);
        setColour(juce::PopupMenu::headerTextColourId, c.textSec);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, c.accentSoft);
        setColour(juce::PopupMenu::highlightedTextColourId, c.accent);
        setColour(juce::ComboBox::backgroundColourId, c.elevated);
        setColour(juce::ComboBox::outlineColourId, c.borderStrong);
        setColour(juce::ComboBox::textColourId, c.ink);
        setColour(juce::ComboBox::arrowColourId, c.textSec);
        setColour(juce::ListBox::backgroundColourId, c.bg);
        setColour(juce::ListBox::outlineColourId, c.border);
        setColour(juce::TableHeaderComponent::backgroundColourId, c.surface);
        setColour(juce::TableHeaderComponent::textColourId, c.textSec);
        setColour(juce::TableHeaderComponent::outlineColourId, c.border);
        setColour(juce::TableHeaderComponent::highlightColourId, c.elevated);
        setColour(juce::ScrollBar::thumbColourId, c.textSec.withAlpha(c.isLight ? 0.42f : 0.28f));
        setColour(juce::ToggleButton::textColourId, c.textSec);
        setColour(juce::ToggleButton::tickColourId, c.accent);
        setColour(juce::ToggleButton::tickDisabledColourId, c.textMuted);
        setColour(juce::Slider::backgroundColourId, c.canvas);
        setColour(juce::Slider::thumbColourId, c.accent);
        setColour(juce::Slider::trackColourId, c.accent);
        setColour(juce::Label::textColourId, c.ink);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                              bool hovered, bool pressed) override
    {
        const auto& c = colours;
        const auto role = b.getComponentID();
        const bool on = b.getToggleState();
        const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
        const float btnRadius = std::clamp(radius, 0.0f, 6.0f);

        juce::Colour fill = c.elevated;
        juce::Colour stroke = c.borderStrong;

        if (role == "nav")
        {
            fill = on ? c.accentSoft : (hovered ? overlayTint(c, c.isLight ? 0.06f : 0.05f) : juce::Colours::transparentBlack);
            stroke = on ? c.accentBorder : juce::Colours::transparentBlack;
        }
        else if (role == "primary")
        {
            fill = pressed ? c.accent.darker(0.15f)
                 : (hovered ? (c.isLight ? c.accent.darker(0.08f) : c.accent.brighter(0.1f)) : c.accent);
            stroke = c.accent;
        }
        else if (role == "blue")
        {
            fill = on ? c.audioSoft : (hovered ? c.elevatedHover : c.elevated);
            stroke = on ? c.audioBorder : c.borderStrong;
        }
        else if (role == "bank")
        {
            fill = on ? c.audioSoft : (hovered ? c.elevatedHover : c.bg);
            stroke = on ? c.audioBorder : c.borderStrong;
        }
        else if (role == "pill")
        {
            fill = on ? c.elevated : (hovered ? overlayTint(c, c.isLight ? 0.06f : 0.05f) : juce::Colours::transparentBlack);
            stroke = on ? c.accentBorder : c.border;
        }
        else if (role == "ghost")
        {
            fill = hovered ? overlayTint(c, c.isLight ? 0.07f : 0.055f) : juce::Colours::transparentBlack;
            stroke = c.border;
        }
        else if (role == "amberGhost")
        {
            fill = hovered ? c.warnSoft : c.warn.withAlpha(c.isLight ? 0.10f : 0.09f);
            stroke = c.warnBorder;
        }
        else if (on)
        {
            fill = c.accentSoft;
            stroke = c.accentBorder;
        }
        else if (pressed)
        {
            fill = c.elevated.darker(c.isLight ? 0.10f : 0.15f);
        }
        else if (hovered)
        {
            fill = c.elevatedHover;
        }

        g.setColour(fill.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
        g.fillRoundedRectangle(r, btnRadius);
        if (stroke.getAlpha() > 0)
        {
            g.setColour(stroke.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
            g.drawRoundedRectangle(r, btnRadius, 1.0f);
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto& c = colours;
        const auto role = b.getComponentID();
        const bool on = b.getToggleState();
        juce::Colour col = c.ink;
        if (role == "primary")
            col = c.onAccent;
        else if (role == "nav")
            col = on ? c.accent : c.textSec;
        else if (role == "blue" || role == "bank")
            col = on ? c.audio : c.textSec;
        else if (role == "amberGhost")
            col = c.warn;
        else if (role == "pill")
            col = on ? c.accent : c.textSec;
        else if (role == "ghost")
            col = c.textSec;
        else if (on)
            col = c.accent;

        g.setColour(col.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
        g.setFont(makeFont(role == "bank" ? 11.0f : 11.5f,
                           (role == "primary" || on) ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(4, 1), juce::Justification::centred, 1);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto& c = colours;
        const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(w - 1), static_cast<float>(h - 1));
        const bool compact = box.getComponentID() == "variant";
        const float boxRadius = compact ? std::clamp(radius * 0.67f, 0.0f, 5.0f) : std::clamp(radius, 0.0f, 6.0f);
        g.setColour(compact ? c.surface : c.elevated);
        g.fillRoundedRectangle(r, boxRadius);
        g.setColour(box.hasKeyboardFocus(false) ? c.accentBorder : (compact ? c.border : c.borderStrong));
        g.drawRoundedRectangle(r, boxRadius, 1.0f);

        // Down chevron
        const float cx = static_cast<float>(w) - (compact ? 11.0f : 13.0f);
        const float cy = static_cast<float>(h) * 0.5f;
        juce::Path p;
        p.startNewSubPath(cx - 3.5f, cy - 1.5f);
        p.lineTo(cx, cy + 2.0f);
        p.lineTo(cx + 3.5f, cy - 1.5f);
        g.setColour(c.textSec);
        g.strokePath(p, juce::PathStrokeType(1.4f));
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h,
                          float sliderPos, float, float,
                          juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto& c = colours;
        const auto fill = slider.isColourSpecified(juce::Slider::trackColourId)
            ? slider.findColour(juce::Slider::trackColourId) : c.accent;
        const float cy = y + h * 0.5f;
        const float trackH = 4.0f;
        const float left = static_cast<float>(x + 6);
        const float right = static_cast<float>(x + w - 6);
        const float pos = std::clamp(sliderPos, left, right);

        g.setColour(overlayTint(c, c.isLight ? 0.14f : 0.13f));
        g.fillRoundedRectangle(left, cy - trackH * 0.5f, std::max(1.0f, right - left), trackH, 2.0f);
        g.setColour(fill.withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.35f));
        g.fillRoundedRectangle(left, cy - trackH * 0.5f, std::max(0.0f, pos - left), trackH, 2.0f);
        g.setColour((c.isLight ? c.elevated : c.ink).withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.45f));
        g.fillEllipse(pos - 5.5f, cy - 5.5f, 11.0f, 11.0f);
        g.setColour(fill.withMultipliedAlpha(slider.isEnabled() ? 1.0f : 0.45f));
        g.drawEllipse(pos - 5.5f, cy - 5.5f, 11.0f, 11.0f, 1.4f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& tb, bool hovered, bool) override
    {
        const auto& c = colours;
        const auto r = tb.getLocalBounds().toFloat();
        const bool on = tb.getToggleState();
        const auto box = juce::Rectangle<float>(r.getX() + 2.0f, r.getCentreY() - 6.5f, 13.0f, 13.0f);
        const auto accent = tb.getComponentID() == "blue" ? c.audio : c.accent;

        g.setColour(on ? accent.withAlpha(0.22f) : (hovered ? c.elevatedHover : c.bg));
        g.fillRoundedRectangle(box, std::clamp(radius * 0.5f, 0.0f, 4.0f));
        g.setColour(on ? accent : c.borderStrong);
        g.drawRoundedRectangle(box, std::clamp(radius * 0.5f, 0.0f, 4.0f), 1.2f);
        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath(box.getX() + 2.8f, box.getCentreY());
            tick.lineTo(box.getX() + 5.6f, box.getBottom() - 3.2f);
            tick.lineTo(box.getRight() - 2.8f, box.getY() + 3.2f);
            g.setColour(accent);
            g.strokePath(tick, juce::PathStrokeType(1.7f));
        }
        g.setColour(on ? c.ink : c.textSec);
        g.setFont(makeFont(11.5f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText(tb.getButtonText(),
                   tb.getLocalBounds().withTrimmedLeft(20),
                   juce::Justification::centredLeft, true);
    }

    juce::Font getComboBoxFont(juce::ComboBox& box) override
    {
        return makeFont(box.getComponentID() == "variant" ? 10.5f : 11.5f);
    }

    juce::Font getPopupMenuFont() override { return makeFont(12.0f); }

private:
    workspace::PluginColours colours { workspace::resolvePluginColours(workspace::palettes.front()) };
    float radius { workspace::ThemeOverrides::defaultCornerRadius };
};

// ============================================================================
// Tactile Velocity-Sensitive Drum Pad Button
// ============================================================================
class KinetikEditor::PadButton final : public juce::Component
{
public:
    PadButton(KinetikEditor& owner, int slotIdx) : editor(owner), slot(slotIdx)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    int padIndex() const noexcept { return editor.model.activeBank * padsPerBank + slot; }

    void paint(juce::Graphics& g) override
    {
        const auto rf = getLocalBounds().toFloat().reduced(0.5f);
        if (rf.getWidth() < 16.0f || rf.getHeight() < 16.0f)
            return;

        const auto& c = editor.colors;
        const float padRadius = std::clamp(editor.cornerRadius + 1.0f, 0.0f, 10.0f);
        const int idx = padIndex();
        const auto& pad = editor.model.pads[static_cast<std::size_t>(idx)];
        const bool isSelected = (idx == editor.selectedPadIdx);
        const bool isDragHover = (editor.dragHoverPadSlot == slot);
        const float level = std::clamp(editor.displayedPadLevels[static_cast<std::size_t>(idx)], 0.0f, 1.0f);
        const float glow = std::max(level, isPressed ? 0.85f : 0.0f);

        juce::Colour base = c.elevated;
        if (pad.muted)
            base = c.surface;
        else if (isHovered && !isPressed)
            base = c.elevatedHover;

        g.setColour(base);
        g.fillRoundedRectangle(rf, padRadius);

        // Velocity/hit glow overlay
        if (glow > 0.01f)
        {
            g.setGradientFill(juce::ColourGradient(
                c.accent.withAlpha(0.32f * glow), rf.getCentreX(), rf.getY(),
                c.accent.withAlpha(0.08f * glow), rf.getCentreX(), rf.getBottom(), false));
            g.fillRoundedRectangle(rf, padRadius);
        }

        // Border
        const juce::Colour borderCol = isDragHover ? c.signal
                                     : (isPressed ? c.accent
                                     : (isSelected ? c.accentBorder
                                     : (glow > 0.15f ? c.accent.withAlpha(0.35f + 0.5f * glow)
                                     : c.borderStrong)));
        g.setColour(borderCol);
        g.drawRoundedRectangle(rf, padRadius, (isSelected || isDragHover) ? 1.8f : 1.0f);

        // Top row: laptop keycap (left) + MIDI note (right)
        const auto inner = rf.reduced(7.0f, 5.0f);
        const juce::Rectangle<float> keycap(inner.getX(), inner.getY(), 18.0f, 16.0f);
        g.setColour(isPressed ? c.accent : overlayTint(c, c.isLight ? 0.10f : 0.125f));
        g.fillRoundedRectangle(keycap, 3.0f);
        g.setColour(isPressed ? c.onAccent : c.ink);
        g.setFont(makeMono(10.0f, juce::Font::bold));
        g.drawText(padKeyLabel(slot), keycap, juce::Justification::centred);

        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText(formatPadMidiBadge(pad.midiNote),
                   inner.withTrimmedLeft(22.0f).withHeight(16.0f),
                   juce::Justification::centredRight);

        // Center: Role label + active sample badge
        const float centerTop = inner.getY() + 18.0f;
        const float centerH = std::max(18.0f, inner.getHeight() - 36.0f);
        const auto centerArea = juce::Rectangle<float>(inner.getX(), centerTop, inner.getWidth(), centerH);
        g.setColour(pad.muted ? c.textMuted : c.ink);
        g.setFont(makeFont(12.5f, juce::Font::bold));
        const juce::String roleText = pad.label.isNotEmpty() ? pad.label : juce::String(categoryName(pad.category));
        g.drawFittedText(roleText, centerArea.withTrimmedBottom(centerH * 0.42f).toNearestInt(),
                         juce::Justification::centred, 1);

        const auto* variant = pad.activeVariant();
        const juce::String sampleName = variant != nullptr ? variant->displayName : juce::String("Empty");
        if (pad.isFallbackDefault)
        {
            const juce::String warnText = "Default";
            g.setColour(c.warnSoft);
            const auto pillW = std::min(inner.getWidth() - 8.0f, 64.0f);
            const auto pillR = juce::Rectangle<float>(inner.getCentreX() - pillW * 0.5f,
                                                      centerArea.getCentreY() + 2.0f, pillW, 15.0f);
            g.fillRoundedRectangle(pillR, 3.0f);
            g.setColour(c.warnBorder);
            g.drawRoundedRectangle(pillR, 3.0f, 0.8f);
            g.setColour(c.warn);
            g.setFont(makeMono(9.0f, juce::Font::bold));
            g.drawText(warnText, pillR, juce::Justification::centred);
        }
        else
        {
            g.setColour(c.textSec);
            g.setFont(makeMono(9.5f));
            g.drawText(sampleName, centerArea.withTrimmedTop(centerH * 0.52f).toNearestInt(),
                       juce::Justification::centred, true);
        }

        // Bottom badges: Choke pill (left), M/S pills (right)
        float bx = inner.getX();
        const float by = inner.getBottom() - 18.0f;
        if (pad.chokeGroup >= 1 && pad.chokeGroup <= maxChokeGroups)
        {
            const juce::Rectangle<float> chR(bx, by, 30.0f, 13.0f);
            g.setColour(c.audioSoft);
            g.fillRoundedRectangle(chR, 3.0f);
            g.setColour(c.audioBorder);
            g.drawRoundedRectangle(chR, 3.0f, 0.8f);
            g.setColour(c.audio);
            g.setFont(makeMono(8.5f, juce::Font::bold));
            g.drawText(chokeText(pad.chokeGroup), chR, juce::Justification::centred);
            bx += 34.0f;
        }
        if (pad.reverse)
        {
            const juce::Rectangle<float> rvR(bx, by, 26.0f, 13.0f);
            g.setColour(c.accentSoft);
            g.fillRoundedRectangle(rvR, 3.0f);
            g.setColour(c.accent);
            g.setFont(makeMono(8.0f, juce::Font::bold));
            g.drawText("REV", rvR, juce::Justification::centred);
        }

        float rx = inner.getRight();
        if (pad.solo)
        {
            rx -= 16.0f;
            const juce::Rectangle<float> sR(rx, by, 16.0f, 13.0f);
            g.setColour(c.accent);
            g.fillRoundedRectangle(sR, 3.0f);
            g.setColour(c.onAccent);
            g.setFont(makeMono(8.5f, juce::Font::bold));
            g.drawText("S", sR, juce::Justification::centred);
            rx -= 3.0f;
        }
        if (pad.muted)
        {
            rx -= 16.0f;
            const juce::Rectangle<float> mR(rx, by, 16.0f, 13.0f);
            g.setColour(c.critSoft);
            g.fillRoundedRectangle(mR, 3.0f);
            g.setColour(c.crit);
            g.setFont(makeMono(8.5f, juce::Font::bold));
            g.drawText("M", mR, juce::Justification::centred);
        }

        // Peak meter bar along bottom edge
        const auto barBg = juce::Rectangle<float>(inner.getX(), inner.getBottom() - 3.0f, inner.getWidth(), 3.0f);
        g.setColour(overlayTint(c, c.isLight ? 0.10f : 0.095f));
        g.fillRoundedRectangle(barBg, 1.5f);
        if (level > 0.005f)
        {
            const auto barFill = barBg.withWidth(barBg.getWidth() * level);
            g.setColour(level > 0.92f ? c.crit : c.accent);
            g.fillRoundedRectangle(barFill, 1.5f);
        }
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        isHovered = true;
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        isHovered = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int idx = padIndex();
        if (e.mods.isRightButtonDown())
        {
            editor.selectPad(idx);
            editor.showPadContextMenu(idx, this);
            return;
        }

        isPressed = true;
        editor.selectPad(idx);

        // Vertical position sets velocity: bottom = 1, top = 127
        const float h = static_cast<float>(std::max(1, getHeight()));
        const float normY = std::clamp(1.0f - (static_cast<float>(e.y) / h), 0.0f, 1.0f);
        const int vel = std::clamp(1 + juce::roundToInt(normY * 126.0f), 1, 127);
        pressedMidiNote = editor.model.pads[static_cast<std::size_t>(idx)].midiNote;
        editor.previewNoteOn(pressedMidiNote, vel);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (isPressed)
        {
            isPressed = false;
            if (pressedMidiNote >= 0)
            {
                editor.previewNoteOff(pressedMidiNote);
                pressedMidiNote = -1;
            }
            repaint();
        }
    }

private:
    KinetikEditor& editor;
    int slot { 0 };
    bool isHovered { false };
    bool isPressed { false };
    int pressedMidiNote { -1 };
};

// ============================================================================
// Interactive Waveform Trim Canvas
// ============================================================================
class KinetikEditor::WaveformCanvas final : public juce::Component
{
public:
    WaveformCanvas(KinetikEditor& owner, bool compactMode) : editor(owner), compact(compactMode)
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        drawCard(g, r, std::clamp(editor.cornerRadius, 0.0f, 10.0f), c.bg, c.border);
        const auto area = r.toFloat().reduced(compact ? 4.0f : 8.0f);
        if (area.getWidth() < 16.0f || area.getHeight() < 16.0f)
            return;

        const int idx = std::clamp(editor.selectedPadIdx, 0, totalPads - 1);
        const auto& pad = editor.model.pads[static_cast<std::size_t>(idx)];
        const float mid = area.getCentreY();
        const float amp = area.getHeight() * 0.44f;

        g.setColour(overlayTint(c, c.isLight ? 0.10f : 0.08f));
        g.drawHorizontalLine(juce::roundToInt(mid), area.getX(), area.getRight());

        std::shared_ptr<const PadAudioSet> audioSet;
        if (editor.readAudioSet)
            audioSet = editor.readAudioSet();

        const DecodedSample* sample = audioSet ? audioSet->pads[static_cast<std::size_t>(idx)].get() : nullptr;
        if (sample != nullptr && sample->audio.getNumSamples() > 0)
        {
            const int buckets = std::clamp(static_cast<int>(area.getWidth()), 32, 512);
            minBuf.resize(static_cast<std::size_t>(buckets));
            maxBuf.resize(static_cast<std::size_t>(buckets));
            const int filled = Engine::copyPadWaveformPeakEnvelope(sample, minBuf.data(), maxBuf.data(), buckets, 0.0f, 1.0f);
            if (filled > 1)
            {
                juce::Path upper;
                for (int i = 0; i < filled; ++i)
                {
                    const int src = pad.reverse ? (filled - 1 - i) : i;
                    const float x = area.getX() + (static_cast<float>(i) / static_cast<float>(filled - 1)) * area.getWidth();
                    const float yTop = mid - std::clamp(maxBuf[static_cast<std::size_t>(src)], -1.0f, 1.0f) * amp;
                    const float yBot = mid - std::clamp(minBuf[static_cast<std::size_t>(src)], -1.0f, 1.0f) * amp;
                    const float lo = std::min(yTop, yBot);
                    const float hi = std::max(yTop, yBot);
                    const float t = static_cast<float>(i) / static_cast<float>(filled - 1);
                    const bool inTrim = (t >= pad.startNorm && t <= pad.endNorm);
                    g.setColour(inTrim ? c.audio.withAlpha(c.isLight ? 0.85f : 0.75f)
                                       : c.textMuted.withAlpha(c.isLight ? 0.35f : 0.28f));
                    g.fillRect(x, lo, 1.3f, std::max(1.2f, hi - lo));
                    if (i == 0) upper.startNewSubPath(x, yTop);
                    else upper.lineTo(x, yTop);
                }
            }
        }
        else
        {
            g.setColour(c.textMuted);
            g.setFont(makeMono(compact ? 9.5f : 11.0f));
            g.drawText("No audio loaded", area, juce::Justification::centred);
        }

        // Shade trimmed-out regions
        const float startX = area.getX() + pad.startNorm * area.getWidth();
        const float endX = area.getX() + pad.endNorm * area.getWidth();
        if (pad.startNorm > 0.001f)
        {
            g.setColour(c.bg.withAlpha(c.isLight ? 0.55f : 0.45f));
            g.fillRect(area.getX(), area.getY(), startX - area.getX(), area.getHeight());
        }
        if (pad.endNorm < 0.999f)
        {
            g.setColour(c.bg.withAlpha(c.isLight ? 0.55f : 0.45f));
            g.fillRect(endX, area.getY(), area.getRight() - endX, area.getHeight());
        }

        // Start & End markers
        g.setColour(c.accent);
        g.drawVerticalLine(juce::roundToInt(startX), area.getY(), area.getBottom());
        juce::Path startFlag;
        startFlag.startNewSubPath(startX, area.getY());
        startFlag.lineTo(startX + 8.0f, area.getY());
        startFlag.lineTo(startX, area.getY() + 8.0f);
        startFlag.closeSubPath();
        g.fillPath(startFlag);

        g.setColour(c.crit);
        g.drawVerticalLine(juce::roundToInt(endX), area.getY(), area.getBottom());
        juce::Path endFlag;
        endFlag.startNewSubPath(endX, area.getY());
        endFlag.lineTo(endX - 8.0f, area.getY());
        endFlag.lineTo(endX, area.getY() + 8.0f);
        endFlag.closeSubPath();
        g.fillPath(endFlag);

        if (!compact)
        {
            g.setColour(c.textMuted);
            g.setFont(makeMono(9.5f));
            const juce::String info = (pad.reverse ? "REVERSED · " : "")
                                    + juce::String("Start ") + juce::String(juce::roundToInt(pad.startNorm * 100.0f)) + "% · "
                                    + juce::String("End ") + juce::String(juce::roundToInt(pad.endNorm * 100.0f)) + "%";
            g.drawText(info, area, juce::Justification::bottomLeft);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto area = getLocalBounds().toFloat().reduced(compact ? 4.0f : 8.0f);
        if (area.getWidth() < 16.0f)
            return;
        const auto& pad = editor.model.pads[static_cast<std::size_t>(editor.selectedPadIdx)];
        const float startX = area.getX() + pad.startNorm * area.getWidth();
        const float endX = area.getX() + pad.endNorm * area.getWidth();
        const float distStart = std::abs(static_cast<float>(e.x) - startX);
        const float distEnd = std::abs(static_cast<float>(e.x) - endX);
        dragTarget = (distEnd < distStart) ? DragTarget::end : DragTarget::start;
        editor.beginGesture();
        applyDrag(e.x, area);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragTarget == DragTarget::none)
            return;
        const auto area = getLocalBounds().toFloat().reduced(compact ? 4.0f : 8.0f);
        applyDrag(e.x, area);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragTarget != DragTarget::none)
        {
            dragTarget = DragTarget::none;
            editor.finishGesture();
        }
    }

private:
    enum class DragTarget { none, start, end };

    void applyDrag(int mouseX, juce::Rectangle<float> area)
    {
        const float norm = std::clamp((static_cast<float>(mouseX) - area.getX()) / std::max(1.0f, area.getWidth()), 0.0f, 1.0f);
        auto& pad = editor.model.pads[static_cast<std::size_t>(editor.selectedPadIdx)];
        if (dragTarget == DragTarget::start)
            pad.startNorm = std::clamp(norm, 0.0f, std::max(0.0f, pad.endNorm - 0.01f));
        else if (dragTarget == DragTarget::end)
            pad.endNorm = std::clamp(norm, std::min(1.0f, pad.startNorm + 0.01f), 1.0f);
        editor.peTrimLabel.setText("Start " + juce::String(juce::roundToInt(pad.startNorm * 100.0f)) + "% · End "
                                   + juce::String(juce::roundToInt(pad.endNorm * 100.0f)) + "%",
                                   juce::dontSendNotification);
        if (editor.qsWaveform) editor.qsWaveform->repaint();
        if (editor.peWaveform) editor.peWaveform->repaint();
        editor.emitPatch(false);
    }

    KinetikEditor& editor;
    bool compact { false };
    DragTarget dragTarget { DragTarget::none };
    std::vector<float> minBuf;
    std::vector<float> maxBuf;
};

// ============================================================================
// AHDSR Envelope Preview Canvas
// ============================================================================
class KinetikEditor::AhdsrCanvas final : public juce::Component
{
public:
    explicit AhdsrCanvas(KinetikEditor& owner) : editor(owner) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        drawCard(g, r, std::clamp(editor.cornerRadius, 0.0f, 10.0f), c.bg, c.border);
        const auto area = r.toFloat().reduced(10.0f, 8.0f);
        if (area.getWidth() < 24.0f || area.getHeight() < 20.0f)
            return;

        const auto& pad = editor.model.pads[static_cast<std::size_t>(editor.selectedPadIdx)];
        const float aW = std::clamp(std::sqrt(pad.attackMs / 2000.0f), 0.03f, 0.30f);
        const float hW = std::clamp(std::sqrt(pad.holdMs / 2000.0f), 0.0f, 0.22f);
        const float dW = std::clamp(std::sqrt(pad.decayMs / 8000.0f), 0.06f, 0.35f);
        const float rW = std::clamp(std::sqrt(pad.releaseMs / 4000.0f), 0.05f, 0.28f);
        const float susSpan = pad.oneShot ? 0.04f : 0.16f;
        const float total = aW + hW + dW + susSpan + rW;
        const float s = area.getWidth() / std::max(0.01f, total);

        const float x0 = area.getX();
        const float x1 = x0 + aW * s;
        const float x2 = x1 + hW * s;
        const float x3 = x2 + dW * s;
        const float x4 = x3 + susSpan * s;
        const float x5 = area.getRight();

        const float yBot = area.getBottom();
        const float yTop = area.getY() + 4.0f;
        const float ySus = yBot - (pad.oneShot ? 0.0f : pad.sustain) * (yBot - yTop);

        juce::Path curve;
        curve.startNewSubPath(x0, yBot);
        curve.lineTo(x1, yTop);
        curve.lineTo(x2, yTop);
        curve.quadraticTo(x2 + (x3 - x2) * 0.35f, ySus, x3, ySus);
        curve.lineTo(x4, ySus);
        curve.quadraticTo(x4 + (x5 - x4) * 0.35f, yBot, x5, yBot);

        juce::Path fill = curve;
        fill.lineTo(x5, yBot);
        fill.lineTo(x0, yBot);
        fill.closeSubPath();

        g.setColour(c.accent.withAlpha(0.14f));
        g.fillPath(fill);
        g.setColour(c.accent);
        g.strokePath(curve, juce::PathStrokeType(1.8f));

        g.setColour(c.ink);
        for (const auto& pt : { juce::Point<float>(x1, yTop), juce::Point<float>(x2, yTop),
                                juce::Point<float>(x3, ySus), juce::Point<float>(x4, ySus) })
            g.fillEllipse(pt.x - 2.6f, pt.y - 2.6f, 5.2f, 5.2f);

        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText(pad.oneShot ? "AHDSR (ONE-SHOT)" : "AHDSR (GATE)", area, juce::Justification::topRight);
    }

private:
    KinetikEditor& editor;
};

// ============================================================================
// Live Stereo Waveform / Spectrum Scope (Bus FX View)
// ============================================================================
class KinetikEditor::ScopeCanvas final : public juce::Component
{
public:
    explicit ScopeCanvas(KinetikEditor& owner) : editor(owner) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        drawCard(g, r, std::clamp(editor.cornerRadius, 0.0f, 10.0f), c.bg, c.border);
        const auto area = r.toFloat().reduced(10.0f);
        if (area.getWidth() < 24.0f || area.getHeight() < 24.0f)
            return;

        if (editor.busVizMode == 0)
            paintWaveform(g, area);
        else
            paintSpectrum(g, area);
    }

private:
    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        g.setColour(overlayTint(c, c.isLight ? 0.10f : 0.08f));
        g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
        for (int i = 1; i < 4; ++i)
        {
            const float x = area.getX() + area.getWidth() * (static_cast<float>(i) * 0.25f);
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
        }

        const int n = static_cast<int>(editor.scopeValidCount);
        if (n < 2)
        {
            g.setColour(c.textMuted);
            g.setFont(makeMono(10.5f));
            g.drawText("Play a pad to view output waveform", area, juce::Justification::centred);
            return;
        }

        juce::Path pL, pR;
        const int drawN = std::min(n, 512);
        const int start = n - drawN;
        const float mid = area.getCentreY();
        const float amp = area.getHeight() * 0.45f;
        for (int i = 0; i < drawN; ++i)
        {
            const float x = area.getX() + (static_cast<float>(i) / static_cast<float>(drawN - 1)) * area.getWidth();
            const float yL = mid - std::clamp(editor.scopeL[static_cast<std::size_t>(start + i)], -1.0f, 1.0f) * amp;
            const float yR = mid - std::clamp(editor.scopeR[static_cast<std::size_t>(start + i)], -1.0f, 1.0f) * amp;
            if (i == 0)
            {
                pL.startNewSubPath(x, yL);
                pR.startNewSubPath(x, yR);
            }
            else
            {
                pL.lineTo(x, yL);
                pR.lineTo(x, yR);
            }
        }
        g.setColour(c.accent.withAlpha(c.isLight ? 0.60f : 0.45f));
        g.strokePath(pR, juce::PathStrokeType(1.3f));
        g.setColour(c.audio);
        g.strokePath(pL, juce::PathStrokeType(1.7f));
        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText("STEREO BUS WAVEFORM", area, juce::Justification::topLeft);
    }

    void paintSpectrum(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        auto& buf = editor.fftBuf;
        buf.fill(0.0f);
        const int n = std::clamp(static_cast<int>(editor.scopeValidCount), 0, scopeSamples);
        const int offset = scopeSamples - n;
        for (int i = 0; i < n; ++i)
        {
            const float s = 0.5f * (editor.scopeL[static_cast<std::size_t>(i)]
                                  + editor.scopeR[static_cast<std::size_t>(i)]);
            buf[static_cast<std::size_t>(offset + i)] = s * editor.hannWindow[static_cast<std::size_t>(offset + i)];
        }
        editor.fft.performFrequencyOnlyForwardTransform(buf.data());

        constexpr float minHz = 20.0f;
        constexpr float maxHz = 20000.0f;
        const auto plotArea = area.withTrimmedBottom(14.0f);
        const auto hzToX = [&](float hz)
        {
            const float t = std::log(std::clamp(hz, minHz, maxHz) / minHz) / std::log(maxHz / minHz);
            return plotArea.getX() + t * plotArea.getWidth();
        };

        g.setFont(makeMono(9.5f));
        for (float hz : { 50.0f, 100.0f, 500.0f, 1000.0f, 5000.0f, 12000.0f })
        {
            const float x = hzToX(hz);
            g.setColour(overlayTint(c, c.isLight ? 0.10f : 0.08f));
            g.drawVerticalLine(juce::roundToInt(x), plotArea.getY(), plotArea.getBottom());
            g.setColour(c.textMuted);
            const juce::String lbl = hz >= 1000.0f ? (juce::String(juce::roundToInt(hz / 1000.0f)) + "k")
                                                   : juce::String(juce::roundToInt(hz));
            g.drawText(lbl, juce::roundToInt(x) - 14, juce::roundToInt(area.getBottom() - 12.0f), 28, 12,
                       juce::Justification::centred);
        }

        const float sr = static_cast<float>(std::max(8000.0, editor.rate));
        constexpr float norm = 1.0f / static_cast<float>(scopeSamples * 0.25f);
        juce::Path line, fill;
        const int steps = std::max(2, static_cast<int>(plotArea.getWidth()));
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float hz = minHz * std::pow(maxHz / minHz, t);
            const int bin = std::clamp(juce::roundToInt(hz * static_cast<float>(scopeSamples) / sr),
                                       1, (scopeSamples / 2) - 1);
            const float mag = std::max(1.0e-5f, buf[static_cast<std::size_t>(bin)] * norm);
            const float db = std::clamp(20.0f * std::log10(mag), -72.0f, 6.0f);
            const float normDb = (db + 72.0f) / 78.0f;
            const float x = plotArea.getX() + t * plotArea.getWidth();
            const float y = plotArea.getBottom() - std::clamp(normDb, 0.0f, 1.0f) * plotArea.getHeight();
            if (i == 0)
            {
                line.startNewSubPath(x, y);
                fill.startNewSubPath(x, plotArea.getBottom());
                fill.lineTo(x, y);
            }
            else
            {
                line.lineTo(x, y);
                fill.lineTo(x, y);
            }
        }
        fill.lineTo(plotArea.getRight(), plotArea.getBottom());
        fill.closeSubPath();
        g.setColour(c.accent.withAlpha(0.16f));
        g.fillPath(fill);
        g.setColour(c.accent);
        g.strokePath(line, juce::PathStrokeType(1.6f));
        g.setColour(c.textMuted);
        g.drawText("STEREO BUS FFT SPECTRUM", plotArea, juce::Justification::topLeft);
    }

    KinetikEditor& editor;
};

// ============================================================================
// Mapper Table Model (Unmapped / Ambiguous / All Files)
// ============================================================================
class KinetikEditor::MapperTableModel final : public juce::TableListBoxModel
{
public:
    enum ColumnId { colFile = 1, colCategory = 2, colConfidence = 3, colAudition = 4, colAssign = 5 };

    explicit MapperTableModel(KinetikEditor& owner) : editor(owner) {}

    int getNumRows() override { return static_cast<int>(editor.mapperRows.size()); }

    void paintRowBackground(juce::Graphics& g, int row, int, int, bool selected) override
    {
        const auto& c = editor.colors;
        if (selected)
            g.fillAll(c.elevated);
        else if (row % 2 == 1)
            g.fillAll(overlayTint(c, c.isLight ? 0.03f : 0.024f));
        else
            g.fillAll(c.bg);
    }

    void paintCell(juce::Graphics& g, int row, int colId, int w, int h, bool) override
    {
        if (row < 0 || row >= static_cast<int>(editor.mapperRows.size()))
            return;
        const auto& c = editor.colors;
        const auto& item = editor.mapperRows[static_cast<std::size_t>(row)];

        if (colId == colFile)
        {
            g.setColour(c.ink);
            g.setFont(makeFont(12.0f, item.isIssue ? juce::Font::bold : juce::Font::plain));
            g.drawText(item.displayName, 8, 0, std::max(10, w - 12), h, juce::Justification::centredLeft, true);
        }
        else if (colId == colCategory)
        {
            g.setColour(c.textSec);
            g.setFont(makeMono(10.5f));
            g.drawText(categoryName(item.category), 8, 0, std::max(10, w - 12), h, juce::Justification::centredLeft, true);
        }
        else if (colId == colConfidence)
        {
            juce::String txt = confidenceName(item.confidence);
            juce::Colour col = confidenceColour(item.confidence, c);
            if (item.isIssue && item.assignedPadIndex >= 0)
            {
                txt = "Assigned";
                col = c.signal;
            }
            else if (item.isIssue && item.reason.isNotEmpty())
            {
                txt = item.reason;
            }
            const auto pill = juce::Rectangle<float>(6.0f, (static_cast<float>(h) - 18.0f) * 0.5f,
                                                     static_cast<float>(std::max(32, w - 12)), 18.0f);
            g.setColour(col.withAlpha(0.14f));
            g.fillRoundedRectangle(pill, std::clamp(editor.cornerRadius * 0.67f, 0.0f, 5.0f));
            g.setColour(col.withAlpha(0.55f));
            g.drawRoundedRectangle(pill, std::clamp(editor.cornerRadius * 0.67f, 0.0f, 5.0f), 0.8f);
            g.setColour(col);
            g.setFont(makeMono(9.5f, juce::Font::bold));
            g.drawText(txt, pill.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centred, true);
        }
    }

    juce::Component* refreshComponentForCell(int row, int colId, bool, juce::Component* existing) override
    {
        if (row < 0 || row >= static_cast<int>(editor.mapperRows.size()))
            return nullptr;
        const auto& item = editor.mapperRows[static_cast<std::size_t>(row)];

        if (colId == colAudition)
        {
            auto* btn = dynamic_cast<juce::TextButton*>(existing);
            if (btn == nullptr)
                btn = new juce::TextButton("Audition");
            btn->setComponentID("ghost");
            const int targetPad = item.isIssue ? item.assignedPadIndex : item.mappedPadIndex;
            btn->setEnabled(targetPad >= 0 && targetPad < totalPads);
            btn->setTooltip(btn->isEnabled() ? "Audition assigned pad" : "Assign this file to a pad to audition");
            btn->onClick = [this, targetPad]
            {
                if (targetPad >= 0 && targetPad < totalPads)
                    editor.previewPad(targetPad, 112, 240.0);
            };
            return btn;
        }

        if (colId == colAssign)
        {
            auto* box = dynamic_cast<juce::ComboBox*>(existing);
            if (box == nullptr)
                box = new juce::ComboBox();
            box->clear(juce::dontSendNotification);
            box->setComponentID("variant");

            if (item.isIssue)
            {
                box->setEnabled(true);
                box->addItem("Ignore", 1);
                for (int p = 0; p < totalPads; ++p)
                {
                    const auto& pad = editor.model.pads[static_cast<std::size_t>(p)];
                    const juce::String bankTag = (p < padsPerBank) ? "A" : "B";
                    box->addItem("Pad " + juce::String(p + 1) + " (" + bankTag + "): " + pad.label, p + 2);
                }
                const int selId = (item.assignedPadIndex >= 0 && item.assignedPadIndex < totalPads)
                    ? (item.assignedPadIndex + 2) : 1;
                box->setSelectedId(selId, juce::dontSendNotification);
                const std::size_t issueIdx = item.issueIndex;
                const auto safeEditor = juce::Component::SafePointer<KinetikEditor>(&editor);
                const auto safeBox = juce::Component::SafePointer<juce::ComboBox>(box);
                box->onChange = [safeEditor, safeBox, issueIdx]
                {
                    if (!safeEditor || !safeBox)
                        return;
                    const int id = safeBox->getSelectedId();
                    if (id <= 0)
                        return;
                    const int targetPad = (id == 1) ? -1 : (id - 2);
                    if (reassignIssueToPad(safeEditor->model, issueIdx, targetPad))
                    {
                        safeEditor->syncTopBar();
                        safeEditor->syncPadsView();
                        safeEditor->syncQuickStrip();
                        safeEditor->syncPadEditor();
                        safeEditor->syncBanner();
                        safeEditor->emitPatch(true);
                        safeEditor->requestAudioReload();
                        safeEditor->repaint();
                        juce::MessageManager::callAsync([safeEditor]
                        {
                            if (safeEditor)
                                safeEditor->rebuildMapperRows();
                        });
                    }
                };
            }
            else
            {
                box->setEnabled(false);
                const int p = std::clamp(item.mappedPadIndex, 0, totalPads - 1);
                const juce::String bankTag = (p < padsPerBank) ? "A" : "B";
                box->addItem("Pad " + juce::String(p + 1) + " (" + bankTag + "): "
                             + editor.model.pads[static_cast<std::size_t>(p)].label, 1);
                box->setSelectedId(1, juce::dontSendNotification);
                box->onChange = nullptr;
            }
            return box;
        }

        delete existing;
        return nullptr;
    }

    juce::String getCellTooltip(int row, int colId) override
    {
        if (row < 0 || row >= static_cast<int>(editor.mapperRows.size()))
            return {};
        const auto& item = editor.mapperRows[static_cast<std::size_t>(row)];
        if (colId == colFile)
            return item.sourcePath;
        if (colId == colConfidence && item.reason.isNotEmpty())
            return item.reason;
        return {};
    }

private:
    KinetikEditor& editor;
};

// ============================================================================
// KinetikEditor
// ============================================================================
KinetikEditor::KinetikEditor(std::shared_ptr<const Patch> patch, double sampleRate)
    : look(std::make_unique<Look>()),
      published(patch ? std::move(patch) : compile(defaultPatch())),
      model(*published),
      rate(sampleRate > 0.0 ? sampleRate : 48000.0)
{
    setOpaque(true);
    setWantsKeyboardFocus(true);
    setLookAndFeel(look.get());
    lastBannerSourceFolder = model.sourceFolder;

    for (int i = 0; i < scopeSamples; ++i)
    {
        const float phase = static_cast<float>(i) / static_cast<float>(scopeSamples - 1);
        hannWindow[static_cast<std::size_t>(i)] = 0.5f * (1.0f - std::cos(std::numbers::pi_v<float> * 2.0f * phase));
    }

    // ------------------------------------------------------------------------
    // Top bar
    // ------------------------------------------------------------------------
    for (int i = 0; i < factoryKitCount; ++i)
        kitSelector.addItem(factoryKitName(i), i + 1);
    kitSelector.onChange = [this]
    {
        const int id = kitSelector.getSelectedId();
        if (id >= 1 && id <= factoryKitCount)
            loadFactoryKit(id - 1, true);
    };
    addAndMakeVisible(kitSelector);

    importKitBtn.setComponentID("primary");
    importKitBtn.onClick = [this] { openImportFolderChooser(); };
    addAndMakeVisible(importKitBtn);

    bankABtn.setComponentID("bank");
    bankBBtn.setComponentID("bank");
    bankABtn.onClick = [this] { setActiveBank(0); };
    bankBBtn.onClick = [this] { setActiveBank(1); };
    addAndMakeVisible(bankABtn);
    addAndMakeVisible(bankBBtn);

    constexpr std::array<const char*, 4> navNames { "Pads", "Pad Editor", "Bus FX", "Unmapped / Map" };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = navButtons[static_cast<std::size_t>(i)];
        b.setButtonText(navNames[static_cast<std::size_t>(i)]);
        b.setComponentID("nav");
        b.onClick = [this, i] { setView(static_cast<View>(i)); };
        addAndMakeVisible(b);
    }

    styleLabel(perfLabel, "CPU -- \u00b7 RAM -- (Smp 0.0 MB) \u00b7 0v", 10.0f, colors.textSec,
               juce::Font::plain, juce::Justification::centred, true);
    addAndMakeVisible(perfLabel);

    panicBtn.setComponentID("ghost");
    panicBtn.onClick = [this] { triggerPanic(); };
    addAndMakeVisible(panicBtn);

    // ------------------------------------------------------------------------
    // Warning banner
    // ------------------------------------------------------------------------
    addChildComponent(warningBanner);
    styleLabel(bannerLabel, "", 11.5f, colors.warn, juce::Font::bold);
    warningBanner.addAndMakeVisible(bannerLabel);
    bannerReviewBtn.setComponentID("amberGhost");
    bannerReviewBtn.onClick = [this] { setView(View::mapper); };
    warningBanner.addAndMakeVisible(bannerReviewBtn);
    bannerDismissBtn.setComponentID("ghost");
    bannerDismissBtn.onClick = [this]
    {
        bannerDismissed = true;
        syncBanner();
        resized();
        repaint();
    };
    warningBanner.addAndMakeVisible(bannerDismissBtn);

    // ------------------------------------------------------------------------
    // View 0: Pads (4x4 grid + variant ComboBoxes + bottom Quick Strip)
    // ------------------------------------------------------------------------
    addChildComponent(padsView);
    for (int slot = 0; slot < padsPerBank; ++slot)
    {
        auto& box = variantBoxes[static_cast<std::size_t>(slot)];
        box.setComponentID("variant");
        box.onChange = [this, slot]
        {
            const int id = variantBoxes[static_cast<std::size_t>(slot)].getSelectedId();
            const int padIdx = model.activeBank * padsPerBank + slot;
            if (id <= 0)
                return;
            if (id == kLoadWavMenuId)
            {
                syncVariantBox(slot, padIdx);
                openLoadWavChooser(padIdx);
                return;
            }
            auto& pad = model.pads[static_cast<std::size_t>(padIdx)];
            const int nextVar = id - 1;
            if (nextVar >= 0 && static_cast<std::size_t>(nextVar) < pad.variants.size())
            {
                pad.selectedVariantIndex = nextVar;
                if (pad.variants[static_cast<std::size_t>(nextVar)].sourcePath.isNotEmpty())
                    pad.isFallbackDefault = false;
                selectPad(padIdx);
                emitPatch(true);
                requestAudioReload();
                if (padButtons[static_cast<std::size_t>(slot)])
                    padButtons[static_cast<std::size_t>(slot)]->repaint();
            }
        };
        padsView.addAndMakeVisible(box);

        padButtons[static_cast<std::size_t>(slot)] = std::make_unique<PadButton>(*this, slot);
        padsView.addAndMakeVisible(*padButtons[static_cast<std::size_t>(slot)]);
    }

    // Bottom Selected-Pad Quick Strip
    padsView.addAndMakeVisible(quickStrip);
    styleLabel(qsTitleLabel, "", 11.5f, colors.ink, juce::Font::bold);
    quickStrip.addAndMakeVisible(qsTitleLabel);
    qsEditBtn.setComponentID("blue");
    qsEditBtn.onClick = [this] { setView(View::padEditor); };
    quickStrip.addAndMakeVisible(qsEditBtn);
    qsWaveform = std::make_unique<WaveformCanvas>(*this, true);
    quickStrip.addAndMakeVisible(*qsWaveform);

    constexpr std::array<const char*, 5> qsNames { "Gain", "Pan", "Tune", "Decay", "Cutoff" };
    constexpr std::array<double, 5> qsLo { 0.0, -1.0, -24.0, 5.0, 20.0 };
    constexpr std::array<double, 5> qsHi { 2.0,  1.0,  24.0, 8000.0, 20000.0 };
    constexpr std::array<double, 5> qsStep { 0.01, 0.01, 0.5, 1.0, 1.0 };
    constexpr std::array<double, 5> qsSkew { -1.0, -1.0, -1.0, 400.0, 1000.0 };
    for (int i = 0; i < 5; ++i)
    {
        auto& s = qsSliders[static_cast<std::size_t>(i)];
        setupSlider(s, qsLo[static_cast<std::size_t>(i)], qsHi[static_cast<std::size_t>(i)],
                    qsStep[static_cast<std::size_t>(i)], (i % 2 == 0) ? colors.accent : colors.audio,
                    qsSkew[static_cast<std::size_t>(i)]);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, i]
        {
            auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
            const float v = static_cast<float>(qsSliders[static_cast<std::size_t>(i)].getValue());
            switch (i)
            {
                case 0: pad.gain = v; break;
                case 1: pad.pan = v; break;
                case 2: pad.tuneSemitones = v; break;
                case 3: pad.decayMs = v; break;
                case 4: pad.filterCutoffHz = v; pad.filterEnabled = (v < 19950.0f); break;
                default: break;
            }
            syncQuickStrip();
            syncPadEditor();
            emitPatch(false);
        };
        styleLabel(qsLabels[static_cast<std::size_t>(i)], qsNames[static_cast<std::size_t>(i)], 10.5f, colors.textSec);
        styleLabel(qsValues[static_cast<std::size_t>(i)], "", 10.0f, colors.audio, juce::Font::plain,
                   juce::Justification::centredRight, true);
        quickStrip.addAndMakeVisible(s);
        quickStrip.addAndMakeVisible(qsLabels[static_cast<std::size_t>(i)]);
        quickStrip.addAndMakeVisible(qsValues[static_cast<std::size_t>(i)]);
    }

    styleLabel(qsChokeLabel, "Choke", 10.5f, colors.textSec);
    quickStrip.addAndMakeVisible(qsChokeLabel);
    qsChokeBox.addItem("None", 1);
    for (int c = 1; c <= maxChokeGroups; ++c)
        qsChokeBox.addItem("CH" + juce::String(c), c + 1);
    qsChokeBox.onChange = [this]
    {
        auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
        pad.chokeGroup = std::clamp(qsChokeBox.getSelectedId() - 1, 0, maxChokeGroups);
        syncPadsView();
        syncPadEditor();
        emitPatch(true);
    };
    quickStrip.addAndMakeVisible(qsChokeBox);

    qsOneShotToggle.onClick = [this]
    {
        model.pads[static_cast<std::size_t>(selectedPadIdx)].oneShot = qsOneShotToggle.getToggleState();
        syncPadEditor();
        emitPatch(true);
    };
    qsReverseToggle.onClick = [this]
    {
        model.pads[static_cast<std::size_t>(selectedPadIdx)].reverse = qsReverseToggle.getToggleState();
        if (qsWaveform) qsWaveform->repaint();
        if (peWaveform) peWaveform->repaint();
        syncPadsView();
        syncPadEditor();
        emitPatch(true);
    };
    quickStrip.addAndMakeVisible(qsOneShotToggle);
    quickStrip.addAndMakeVisible(qsReverseToggle);

    // ------------------------------------------------------------------------
    // View 1: Pad Editor
    // ------------------------------------------------------------------------
    addChildComponent(padEditorView);
    pePrevBtn.onClick = [this] { selectPad((selectedPadIdx + totalPads - 1) % totalPads); };
    peNextBtn.onClick = [this] { selectPad((selectedPadIdx + 1) % totalPads); };
    padEditorView.addAndMakeVisible(pePrevBtn);
    padEditorView.addAndMakeVisible(peNextBtn);

    pePadBox.onChange = [this]
    {
        const int id = pePadBox.getSelectedId();
        if (id >= 1 && id <= totalPads)
            selectPad(id - 1);
    };
    padEditorView.addAndMakeVisible(pePadBox);

    peAuditionBtn.setComponentID("primary");
    peAuditionBtn.onClick = [this] { previewPad(selectedPadIdx, 114, 280.0); };
    peLoadWavBtn.onClick = [this] { openLoadWavChooser(selectedPadIdx); };
    peResetBtn.setComponentID("ghost");
    peResetBtn.onClick = [this] { resetPadToDefault(selectedPadIdx); };
    padEditorView.addAndMakeVisible(peAuditionBtn);
    padEditorView.addAndMakeVisible(peLoadWavBtn);
    padEditorView.addAndMakeVisible(peResetBtn);

    styleLabel(peSampleInfoLabel, "", 11.0f, colors.textSec, juce::Font::plain, juce::Justification::centredLeft, true);
    padEditorView.addAndMakeVisible(peSampleInfoLabel);
    peWaveform = std::make_unique<WaveformCanvas>(*this, false);
    padEditorView.addAndMakeVisible(*peWaveform);
    styleLabel(peTrimLabel, "Start 0% \u00b7 End 100%", 10.5f, colors.accent, juce::Font::plain,
               juce::Justification::centredRight, true);
    padEditorView.addAndMakeVisible(peTrimLabel);

    peEnvCanvas = std::make_unique<AhdsrCanvas>(*this);
    padEditorView.addAndMakeVisible(*peEnvCanvas);
    constexpr std::array<const char*, 5> envNames { "Attack", "Hold", "Decay", "Sustain", "Release" };
    constexpr std::array<double, 5> envLo { 0.1, 0.0, 5.0, 0.0, 2.0 };
    constexpr std::array<double, 5> envHi { 2000.0, 2000.0, 8000.0, 1.0, 4000.0 };
    constexpr std::array<double, 5> envStep { 0.1, 1.0, 1.0, 0.01, 1.0 };
    constexpr std::array<double, 5> envSkew { 50.0, 100.0, 400.0, -1.0, 200.0 };
    for (int i = 0; i < 5; ++i)
    {
        auto& s = peEnvSliders[static_cast<std::size_t>(i)];
        setupSlider(s, envLo[static_cast<std::size_t>(i)], envHi[static_cast<std::size_t>(i)],
                    envStep[static_cast<std::size_t>(i)], colors.accent, envSkew[static_cast<std::size_t>(i)]);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, i]
        {
            auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
            const float v = static_cast<float>(peEnvSliders[static_cast<std::size_t>(i)].getValue());
            switch (i)
            {
                case 0: pad.attackMs = v; break;
                case 1: pad.holdMs = v; break;
                case 2: pad.decayMs = v; break;
                case 3: pad.sustain = v; break;
                case 4: pad.releaseMs = v; break;
                default: break;
            }
            peEnvValues[static_cast<std::size_t>(i)].setText(
                i == 3 ? (juce::String(juce::roundToInt(v * 100.0f)) + "%") : formatMs(v),
                juce::dontSendNotification);
            if (peEnvCanvas) peEnvCanvas->repaint();
            syncQuickStrip();
            emitPatch(false);
        };
        styleLabel(peEnvLabels[static_cast<std::size_t>(i)], envNames[static_cast<std::size_t>(i)], 11.0f, colors.textSec);
        styleLabel(peEnvValues[static_cast<std::size_t>(i)], "", 10.5f, colors.accent, juce::Font::plain,
                   juce::Justification::centredRight, true);
        padEditorView.addAndMakeVisible(s);
        padEditorView.addAndMakeVisible(peEnvLabels[static_cast<std::size_t>(i)]);
        padEditorView.addAndMakeVisible(peEnvValues[static_cast<std::size_t>(i)]);
    }

    auto bindPadToggle = [this](juce::ToggleButton& tb, bool PadSettings::*member, bool repaintWave = false)
    {
        tb.onClick = [this, &tb, member, repaintWave]
        {
            model.pads[static_cast<std::size_t>(selectedPadIdx)].*member = tb.getToggleState();
            if (repaintWave)
            {
                if (qsWaveform) qsWaveform->repaint();
                if (peWaveform) peWaveform->repaint();
            }
            if (peEnvCanvas) peEnvCanvas->repaint();
            syncPadsView();
            syncQuickStrip();
            emitPatch(true);
        };
        padEditorView.addAndMakeVisible(tb);
    };
    bindPadToggle(peOneShotToggle, &PadSettings::oneShot);
    bindPadToggle(peReverseToggle, &PadSettings::reverse, true);
    bindPadToggle(peMuteToggle, &PadSettings::muted);
    bindPadToggle(peSoloToggle, &PadSettings::solo);
    bindPadToggle(peFilterToggle, &PadSettings::filterEnabled);

    peFilterTypeBox.addItem("Low Pass", 1);
    peFilterTypeBox.addItem("High Pass", 2);
    peFilterTypeBox.addItem("Band Pass", 3);
    peFilterTypeBox.onChange = [this]
    {
        const int id = peFilterTypeBox.getSelectedId();
        if (id >= 1 && id <= 3)
        {
            model.pads[static_cast<std::size_t>(selectedPadIdx)].filterType = static_cast<FilterType>(id - 1);
            emitPatch(true);
        }
    };
    padEditorView.addAndMakeVisible(peFilterTypeBox);

    auto bindPeSlider = [this](juce::Slider& s, juce::Label& l, juce::Label& v, const char* name,
                               double lo, double hi, double step, juce::Colour accent, double skew,
                               std::function<void(PadSettings&, float)> apply,
                               std::function<juce::String(float)> fmt)
    {
        setupSlider(s, lo, hi, step, accent, skew);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, &s, &v, apply, fmt]
        {
            auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
            const float val = static_cast<float>(s.getValue());
            apply(pad, val);
            v.setText(fmt(val), juce::dontSendNotification);
            syncQuickStrip();
            syncPadsView();
            emitPatch(false);
        };
        styleLabel(l, name, 11.0f, colors.textSec);
        styleLabel(v, "", 10.5f, accent, juce::Font::plain, juce::Justification::centredRight, true);
        padEditorView.addAndMakeVisible(s);
        padEditorView.addAndMakeVisible(l);
        padEditorView.addAndMakeVisible(v);
    };

    bindPeSlider(peTuneSlider, peTuneLabel, peTuneVal, "Tune", -24.0, 24.0, 0.5, colors.accent, -1.0,
                 [](PadSettings& p, float val) { p.tuneSemitones = val; },
                 [](float val) { return (val > 0.0f ? "+" : "") + juce::String(val, 1) + " st"; });
    bindPeSlider(peFineSlider, peFineLabel, peFineVal, "Fine", -100.0, 100.0, 1.0, colors.accent, -1.0,
                 [](PadSettings& p, float val) { p.fineCents = val; },
                 [](float val) { return (val > 0.0f ? "+" : "") + juce::String(juce::roundToInt(val)) + " ct"; });
    bindPeSlider(peCutoffSlider, peCutoffLabel, peCutoffVal, "Cutoff", 20.0, 20000.0, 1.0, colors.audio, 1000.0,
                 [](PadSettings& p, float val) { p.filterCutoffHz = val; },
                 [](float val) { return formatHz(val); });
    bindPeSlider(peResoSlider, peResoLabel, peResoVal, "Resonance", 0.0, 0.95, 0.01, colors.audio, -1.0,
                 [](PadSettings& p, float val) { p.filterReso = val; },
                 [](float val) { return juce::String(juce::roundToInt(val * 100.0f)) + "%"; });
    bindPeSlider(peGainSlider, peGainLabel, peGainVal, "Gain", 0.0, 2.0, 0.01, colors.accent, -1.0,
                 [](PadSettings& p, float val) { p.gain = val; },
                 [](float val) { return juce::String(juce::roundToInt(val * 100.0f)) + "%"; });
    bindPeSlider(pePanSlider, pePanLabel, pePanVal, "Pan", -1.0, 1.0, 0.01, colors.audio, -1.0,
                 [](PadSettings& p, float val) { p.pan = val; },
                 [](float val) { return formatPan(val); });
    bindPeSlider(peDriveSlider, peDriveLabel, peDriveVal, "Drive", 0.0, 1.0, 0.01, colors.accent, -1.0,
                 [](PadSettings& p, float val) { p.drive = val; },
                 [](float val) { return juce::String(juce::roundToInt(val * 100.0f)) + "%"; });
    bindPeSlider(peVelSensSlider, peVelSensLabel, peVelSensVal, "Vel Sens", 0.0, 1.0, 0.01, colors.audio, -1.0,
                 [](PadSettings& p, float val) { p.velocitySensitivity = val; },
                 [](float val) { return juce::String(juce::roundToInt(val * 100.0f)) + "%"; });
    bindPeSlider(peMidiNoteSlider, peMidiNoteLabel, peMidiNoteVal, "MIDI Note", 0.0, 127.0, 1.0, colors.accent, -1.0,
                 [](PadSettings& p, float val) { p.midiNote = std::clamp(juce::roundToInt(val), 0, 127); },
                 [](float val) { return formatPadMidiBadge(juce::roundToInt(val)); });

    styleLabel(peChokeLabel, "Choke Group", 11.0f, colors.textSec);
    padEditorView.addAndMakeVisible(peChokeLabel);
    peChokeBox.addItem("None", 1);
    for (int c = 1; c <= maxChokeGroups; ++c)
        peChokeBox.addItem("CH" + juce::String(c), c + 1);
    peChokeBox.onChange = [this]
    {
        model.pads[static_cast<std::size_t>(selectedPadIdx)].chokeGroup = std::clamp(peChokeBox.getSelectedId() - 1, 0, maxChokeGroups);
        syncPadsView();
        syncQuickStrip();
        emitPatch(true);
    };
    padEditorView.addAndMakeVisible(peChokeBox);

    // ------------------------------------------------------------------------
    // View 2: Bus FX
    // ------------------------------------------------------------------------
    addChildComponent(busFxView);
    constexpr std::array<const char*, 7> busNames {
        "Master Gain", "Master Pan", "Bus Drive", "Tone Tilt", "Glue Comp", "Room Mix", "Limiter Thresh"
    };
    constexpr std::array<double, 7> busLo { 0.0, -1.0, 0.0, -1.0, 0.0, 0.0, -24.0 };
    constexpr std::array<double, 7> busHi { 1.5,  1.0, 1.0,  1.0, 1.0, 0.8,   0.0 };
    constexpr std::array<double, 7> busStep { 0.01, 0.01, 0.01, 0.01, 0.01, 0.01, 0.2 };
    for (int i = 0; i < 7; ++i)
    {
        auto& s = busSliders[static_cast<std::size_t>(i)];
        const auto accent = (i % 2 == 0) ? colors.accent : colors.audio;
        setupSlider(s, busLo[static_cast<std::size_t>(i)], busHi[static_cast<std::size_t>(i)],
                    busStep[static_cast<std::size_t>(i)], accent);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, i]
        {
            const float v = static_cast<float>(busSliders[static_cast<std::size_t>(i)].getValue());
            switch (i)
            {
                case 0: model.bus.gain = v; break;
                case 1: model.bus.pan = v; break;
                case 2: model.bus.drive = v; break;
                case 3: model.bus.toneTilt = v; break;
                case 4: model.bus.glueComp = v; break;
                case 5: model.bus.roomMix = v; break;
                case 6: model.bus.limiterThresholdDb = v; break;
                default: break;
            }
            syncBusFx();
            emitPatch(false);
        };
        styleLabel(busLabels[static_cast<std::size_t>(i)], busNames[static_cast<std::size_t>(i)], 11.5f, colors.textSec);
        styleLabel(busValues[static_cast<std::size_t>(i)], "", 11.0f, accent,
                   juce::Font::plain, juce::Justification::centredRight, true);
        busFxView.addAndMakeVisible(s);
        busFxView.addAndMakeVisible(busLabels[static_cast<std::size_t>(i)]);
        busFxView.addAndMakeVisible(busValues[static_cast<std::size_t>(i)]);
    }

    busLimiterToggle.onClick = [this]
    {
        model.bus.limiterEnabled = busLimiterToggle.getToggleState();
        emitPatch(true);
    };
    busFxView.addAndMakeVisible(busLimiterToggle);
    styleLabel(busLimiterGrLabel, "GR: 0.0 dB", 10.5f, colors.audio, juce::Font::plain,
               juce::Justification::centredRight, true);
    busFxView.addAndMakeVisible(busLimiterGrLabel);

    styleLabel(busVelCurveLabel, "Velocity Curve", 11.5f, colors.textSec);
    busFxView.addAndMakeVisible(busVelCurveLabel);
    busVelCurveBox.addItem("Linear", 1);
    busVelCurveBox.addItem("Soft", 2);
    busVelCurveBox.addItem("Hard", 3);
    busVelCurveBox.addItem("Fixed (Max)", 4);
    busVelCurveBox.onChange = [this]
    {
        const int id = busVelCurveBox.getSelectedId();
        if (id >= 1 && id <= 4)
        {
            model.velocityCurve = static_cast<VelocityCurve>(id - 1);
            emitPatch(true);
        }
    };
    busFxView.addAndMakeVisible(busVelCurveBox);

    busVizBtns[0].setButtonText("Waveform");
    busVizBtns[1].setButtonText("Spectrum");
    for (int i = 0; i < 2; ++i)
    {
        auto& b = busVizBtns[static_cast<std::size_t>(i)];
        b.setComponentID("pill");
        b.onClick = [this, i]
        {
            busVizMode = i;
            busVizBtns[0].setToggleState(i == 0, juce::dontSendNotification);
            busVizBtns[1].setToggleState(i == 1, juce::dontSendNotification);
            if (busScope) busScope->repaint();
        };
        busFxView.addAndMakeVisible(b);
    }
    busVizBtns[0].setToggleState(true, juce::dontSendNotification);
    styleLabel(busScopeMetaLabel, "Idle", 10.5f, colors.textMuted, juce::Font::plain,
               juce::Justification::centredRight, true);
    busFxView.addAndMakeVisible(busScopeMetaLabel);
    busScope = std::make_unique<ScopeCanvas>(*this);
    busFxView.addAndMakeVisible(*busScope);

    // ------------------------------------------------------------------------
    // View 3: Unmapped / Map
    // ------------------------------------------------------------------------
    addChildComponent(mapperView);
    mapNeedsReviewBtn.setComponentID("pill");
    mapAllFilesBtn.setComponentID("pill");
    mapNeedsReviewBtn.onClick = [this] { mapperShowAll = false; rebuildMapperRows(); };
    mapAllFilesBtn.onClick = [this] { mapperShowAll = true; rebuildMapperRows(); };
    mapperView.addAndMakeVisible(mapNeedsReviewBtn);
    mapperView.addAndMakeVisible(mapAllFilesBtn);

    styleLabel(mapSummaryLabel, "", 11.0f, colors.textSec, juce::Font::plain, juce::Justification::centredLeft, true);
    mapperView.addAndMakeVisible(mapSummaryLabel);

    mapImportBtn.onClick = [this] { openImportFolderChooser(); };
    mapRestoreBtn.setComponentID("ghost");
    mapRestoreBtn.onClick = [this] { loadFactoryKit(0, true); };
    mapperView.addAndMakeVisible(mapImportBtn);
    mapperView.addAndMakeVisible(mapRestoreBtn);

    mapperModel = std::make_unique<MapperTableModel>(*this);
    mapperTable.setModel(mapperModel.get());
    mapperTable.setRowHeight(30);
    auto& hdr = mapperTable.getHeader();
    hdr.addColumn("File", MapperTableModel::colFile, 280, 140, 600, juce::TableHeaderComponent::notSortable);
    hdr.addColumn("Inferred", MapperTableModel::colCategory, 100, 70, 180, juce::TableHeaderComponent::notSortable);
    hdr.addColumn("Confidence / Status", MapperTableModel::colConfidence, 190, 110, 320, juce::TableHeaderComponent::notSortable);
    hdr.addColumn("Preview", MapperTableModel::colAudition, 82, 68, 110, juce::TableHeaderComponent::notSortable);
    hdr.addColumn("Assign to Pad", MapperTableModel::colAssign, 210, 140, 320, juce::TableHeaderComponent::notSortable);
    mapperView.addAndMakeVisible(mapperTable);

    setSize(1180, 760);
    syncAllControlsFromModel();
    setView(View::pads);
    updatePerformanceReadout(true);
    startTimerHz(30);
}

KinetikEditor::~KinetikEditor()
{
    stopTimer();
    releaseKeys();
    activeChooser.reset();
    mapperTable.setModel(nullptr);
    setLookAndFeel(nullptr);
}

// ============================================================================
// Public API
// ============================================================================
void KinetikEditor::applyControlColours()
{
    perfLabel.setColour(juce::Label::textColourId,
                        lastPerfTier == 2 ? colors.crit : (lastPerfTier == 1 ? colors.warn : colors.textSec));
    bannerLabel.setColour(juce::Label::textColourId, colors.warn);

    qsTitleLabel.setColour(juce::Label::textColourId, colors.ink);
    for (int i = 0; i < 5; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        qsSliders[idx].setColour(juce::Slider::trackColourId, (i % 2 == 0) ? colors.accent : colors.audio);
        qsLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        qsValues[idx].setColour(juce::Label::textColourId, colors.audio);
    }
    qsChokeLabel.setColour(juce::Label::textColourId, colors.textSec);

    peSampleInfoLabel.setColour(juce::Label::textColourId, colors.textSec);
    peTrimLabel.setColour(juce::Label::textColourId, colors.accent);
    for (int i = 0; i < 5; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        peEnvSliders[idx].setColour(juce::Slider::trackColourId, colors.accent);
        peEnvLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        peEnvValues[idx].setColour(juce::Label::textColourId, colors.accent);
    }

    auto recolourPe = [this](juce::Slider& s, juce::Label& l, juce::Label& v, juce::Colour accent)
    {
        s.setColour(juce::Slider::trackColourId, accent);
        l.setColour(juce::Label::textColourId, colors.textSec);
        v.setColour(juce::Label::textColourId, accent);
    };
    recolourPe(peTuneSlider, peTuneLabel, peTuneVal, colors.accent);
    recolourPe(peFineSlider, peFineLabel, peFineVal, colors.accent);
    recolourPe(peCutoffSlider, peCutoffLabel, peCutoffVal, colors.audio);
    recolourPe(peResoSlider, peResoLabel, peResoVal, colors.audio);
    recolourPe(peGainSlider, peGainLabel, peGainVal, colors.accent);
    recolourPe(pePanSlider, pePanLabel, pePanVal, colors.audio);
    recolourPe(peDriveSlider, peDriveLabel, peDriveVal, colors.accent);
    recolourPe(peVelSensSlider, peVelSensLabel, peVelSensVal, colors.audio);
    recolourPe(peMidiNoteSlider, peMidiNoteLabel, peMidiNoteVal, colors.accent);
    peChokeLabel.setColour(juce::Label::textColourId, colors.textSec);

    for (int i = 0; i < 7; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        const auto accent = (i % 2 == 0) ? colors.accent : colors.audio;
        busSliders[idx].setColour(juce::Slider::trackColourId, accent);
        busLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        busValues[idx].setColour(juce::Label::textColourId, accent);
    }
    busLimiterGrLabel.setColour(juce::Label::textColourId, colors.audio);
    busVelCurveLabel.setColour(juce::Label::textColourId, colors.textSec);
    busScopeMetaLabel.setColour(juce::Label::textColourId, colors.textMuted);

    mapSummaryLabel.setColour(juce::Label::textColourId, colors.textSec);
}

void KinetikEditor::applyTheme(const WorkspaceTheme& theme)
{
    colors = theme.pluginColours();
    cornerRadius = theme.cornerRadius();
    if (look)
        look->applyColours(colors, cornerRadius);

    applyControlColours();
    mapperTable.getHeader().repaint();
    mapperTable.repaint();
    for (auto& pb : padButtons)
    {
        if (pb)
            pb->repaint();
    }
    if (qsWaveform)
        qsWaveform->repaint();
    if (peWaveform)
        peWaveform->repaint();
    if (peEnvCanvas)
        peEnvCanvas->repaint();
    if (busScope)
        busScope->repaint();

    sendLookAndFeelChange();
    repaint();
}

void KinetikEditor::setPatch(std::shared_ptr<const Patch> patch)
{
    if (!patch)
        return;
    const bool folderChanged = (patch->sourceFolder != model.sourceFolder);
    published = std::move(patch);
    model = *published;
    if (folderChanged)
    {
        bannerDismissed = false;
        lastBannerSourceFolder = model.sourceFolder;
    }
    selectedPadIdx = std::clamp(selectedPadIdx, 0, totalPads - 1);
    syncAllControlsFromModel();
    repaint();
}

void KinetikEditor::setView(View view)
{
    activeView = view;
    for (int i = 0; i < 4; ++i)
        navButtons[static_cast<std::size_t>(i)].setToggleState(i == static_cast<int>(view), juce::dontSendNotification);
    if (view == View::mapper)
        rebuildMapperRows();
    updateActiveViewVisibility();
    resized();
    repaint();
}

void KinetikEditor::setActiveBank(int bank)
{
    const int clamped = std::clamp(bank, 0, bankCount - 1);
    if (clamped == model.activeBank && bankABtn.getToggleState() == (clamped == 0))
        return;
    releaseKeys();
    model.activeBank = clamped;
    bankABtn.setToggleState(clamped == 0, juce::dontSendNotification);
    bankBBtn.setToggleState(clamped == 1, juce::dontSendNotification);
    if (selectedPadIdx / padsPerBank != clamped)
        selectedPadIdx = clamped * padsPerBank + (selectedPadIdx % padsPerBank);
    syncPadsView();
    syncQuickStrip();
    syncPadEditor();
    emitPatch(true);
    repaint();
}

void KinetikEditor::selectPad(int padIndex)
{
    const int clamped = std::clamp(padIndex, 0, totalPads - 1);
    selectedPadIdx = clamped;
    syncQuickStrip();
    syncPadEditor();
    for (auto& pb : padButtons)
    {
        if (pb) pb->repaint();
    }
}

void KinetikEditor::loadFactoryKit(int kitIndex, bool commit)
{
    const int clamped = std::clamp(kitIndex, 0, factoryKitCount - 1);
    const int keepBank = model.activeBank;
    releaseKeys();
    model = factoryPatch(clamped);
    model.activeBank = keepBank;
    bannerDismissed = false;
    lastBannerSourceFolder = {};
    importStatusMessage = {};
    syncAllControlsFromModel();
    emitPatch(commit);
    requestAudioReload();
    repaint();
}

void KinetikEditor::importFolder(const juce::File& folder)
{
    if (!folder.isDirectory())
        return;
    const int fallbackIdx = kitSelector.getSelectedId() >= 1 && kitSelector.getSelectedId() <= factoryKitCount
        ? (kitSelector.getSelectedId() - 1) : 0;
    auto result = importKitFolder(folder, fallbackIdx);
    if (!result.ok)
    {
        importStatusMessage = result.errorMessage.isNotEmpty()
            ? result.errorMessage : "No supported audio files found in selected folder.";
        bannerDismissed = false;
        syncBanner();
        resized();
        repaint();
        return;
    }

    releaseKeys();
    const int keepBank = model.activeBank;
    model = std::move(result.patch);
    model.activeBank = keepBank;
    bannerDismissed = false;
    lastBannerSourceFolder = model.sourceFolder;
    importStatusMessage = "Imported " + juce::String(result.mappedVariants) + " one-shots"
                        + (result.skippedLoops > 0 ? (" (" + juce::String(result.skippedLoops) + " loops skipped)") : "");
    syncAllControlsFromModel();
    emitPatch(true);
    requestAudioReload();
    resized();
    repaint();
}

void KinetikEditor::loadSingleFileIntoPad(int padIndex, const juce::File& file)
{
    if (padIndex < 0 || padIndex >= totalPads || !file.existsAsFile() || !isSupportedAudioFile(file))
        return;
    auto& pad = model.pads[static_cast<std::size_t>(padIndex)];
    const juce::String canonical = file.getLinkedTarget().getFullPathName();
    SampleVariant v;
    v.displayName = normalizeSampleDisplayName(file.getFileNameWithoutExtension());
    v.sourcePath = canonical;
    v.noteLabel = extractNoteLabel(v.displayName);
    v.inferredCategory = pad.category;
    v.confidence = MatchConfidence::high;

    int existingIdx = -1;
    for (std::size_t i = 0; i < pad.variants.size(); ++i)
    {
        if (pad.variants[i].sourcePath == canonical)
        {
            existingIdx = static_cast<int>(i);
            break;
        }
    }
    if (existingIdx >= 0)
    {
        pad.selectedVariantIndex = existingIdx;
    }
    else
    {
        pad.variants.push_back(std::move(v));
        pad.selectedVariantIndex = static_cast<int>(pad.variants.size()) - 1;
    }
    pad.isFallbackDefault = false;
    selectPad(padIndex);
    syncPadsView();
    syncQuickStrip();
    syncPadEditor();
    syncBanner();
    emitPatch(true);
    requestAudioReload();
    repaint();
}

void KinetikEditor::resetPadToDefault(int padIndex)
{
    if (padIndex < 0 || padIndex >= totalPads)
        return;
    const auto def = factoryPatch(0);
    const int keepNote = model.pads[static_cast<std::size_t>(padIndex)].midiNote;
    model.pads[static_cast<std::size_t>(padIndex)] = def.pads[static_cast<std::size_t>(padIndex)];
    model.pads[static_cast<std::size_t>(padIndex)].midiNote = keepNote;
    syncPadsView();
    syncQuickStrip();
    syncPadEditor();
    syncBanner();
    emitPatch(true);
    requestAudioReload();
    repaint();
}

void KinetikEditor::triggerPanic()
{
    releaseKeys();
    if (onPanic)
        onPanic();
    audioActive = false;
    displayedPadLevels.fill(0.0f);
    prevPadLevels.fill(0.0f);
    for (auto& pb : padButtons)
    {
        if (pb) pb->repaint();
    }
}

void KinetikEditor::refreshTelemetryNow()
{
    const auto* telemetry = readTelemetry ? readTelemetry() : nullptr;
    updateTelemetry(telemetry);
    updatePerformanceReadout(true);
}

void KinetikEditor::beginGesture()
{
    dragging = true;
}

void KinetikEditor::finishGesture()
{
    if (!dragging && !pendingCommit)
        return;
    dragging = false;
    pendingCommit = false;
    emitPatch(true);
}

void KinetikEditor::emitPatch(bool commit)
{
    auto next = compile(model, published.get());
    const bool changed = !published || *next != *published;
    published = next;
    model.revision = published->revision;
    if (commit)
        pendingCommit = false;
    else if (changed)
        pendingCommit = true;
    if (onEdit && (changed || commit))
        onEdit(published, commit);
}

void KinetikEditor::requestAudioReload()
{
    if (onRequestAudioReload)
        onRequestAudioReload(model);
}

// ============================================================================
// Drag-and-Drop
// ============================================================================
bool KinetikEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const juce::File f(path);
        if (f.isDirectory() || isSupportedAudioFile(f))
            return true;
    }
    return false;
}

void KinetikEditor::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    fileDragMove(files, x, y);
}

void KinetikEditor::fileDragMove(const juce::StringArray& files, int x, int y)
{
    bool isFolder = false;
    for (const auto& path : files)
    {
        if (juce::File(path).isDirectory())
        {
            isFolder = true;
            break;
        }
    }
    const int newPadIdx = isFolder ? -1 : padIndexAtEditorPoint(x, y);
    const int newSlot = (newPadIdx >= 0 && newPadIdx / padsPerBank == model.activeBank)
        ? (newPadIdx % padsPerBank) : -1;
    if (isFolder != dragHoverFolder || newSlot != dragHoverPadSlot)
    {
        dragHoverFolder = isFolder;
        dragHoverPadSlot = newSlot;
        repaint();
        for (auto& pb : padButtons)
        {
            if (pb) pb->repaint();
        }
    }
}

void KinetikEditor::fileDragExit(const juce::StringArray&)
{
    dragHoverFolder = false;
    dragHoverPadSlot = -1;
    repaint();
    for (auto& pb : padButtons)
    {
        if (pb) pb->repaint();
    }
}

void KinetikEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    dragHoverFolder = false;
    dragHoverPadSlot = -1;
    for (auto& pb : padButtons)
    {
        if (pb) pb->repaint();
    }
    if (files.isEmpty())
        return;

    const juce::File first(files[0]);
    if (first.isDirectory())
    {
        importFolder(first);
        return;
    }

    if (isSupportedAudioFile(first))
    {
        const int hitPad = padIndexAtEditorPoint(x, y);
        loadSingleFileIntoPad(hitPad >= 0 ? hitPad : selectedPadIdx, first);
    }
}

int KinetikEditor::padIndexAtEditorPoint(int x, int y) const noexcept
{
    if (activeView != View::pads)
        return -1;
    const juce::Point<int> pt(x, y);
    for (int slot = 0; slot < padsPerBank; ++slot)
    {
        if (const auto& pb = padButtons[static_cast<std::size_t>(slot)])
        {
            const auto localPt = pb->getLocalPoint(this, pt);
            if (pb->getLocalBounds().contains(localPt))
                return model.activeBank * padsPerBank + slot;
        }
    }
    return -1;
}

// ============================================================================
// File Choosers & Context Menus
// ============================================================================
void KinetikEditor::openImportFolderChooser()
{
    const juce::File startDir = model.sourceFolder.isNotEmpty()
        ? juce::File(model.sourceFolder)
        : juce::File::getSpecialLocation(juce::File::userMusicDirectory);

    activeChooser = std::make_unique<juce::FileChooser>(
        "Select Drum Kit Folder to Import", startDir);
    const auto safe = juce::Component::SafePointer<KinetikEditor>(this);
    activeChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe](const juce::FileChooser& chooser)
        {
            if (!safe)
                return;
            const auto dir = chooser.getResult();
            if (dir.isDirectory())
                safe->importFolder(dir);
            safe->activeChooser.reset();
        });
}

void KinetikEditor::openLoadWavChooser(int padIndex)
{
    const juce::File startDir = model.sourceFolder.isNotEmpty()
        ? juce::File(model.sourceFolder)
        : juce::File::getSpecialLocation(juce::File::userMusicDirectory);

    activeChooser = std::make_unique<juce::FileChooser>(
        "Load Audio Sample for Pad " + juce::String(padIndex + 1),
        startDir,
        "*.wav;*.flac;*.ogg;*.aif;*.aiff");
    const auto safe = juce::Component::SafePointer<KinetikEditor>(this);
    activeChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, padIndex](const juce::FileChooser& chooser)
        {
            if (!safe)
                return;
            const auto file = chooser.getResult();
            if (file.existsAsFile())
                safe->loadSingleFileIntoPad(padIndex, file);
            safe->activeChooser.reset();
        });
}

void KinetikEditor::showPadContextMenu(int padIndex, juce::Component* target)
{
    const auto& pad = model.pads[static_cast<std::size_t>(padIndex)];
    juce::PopupMenu menu;
    menu.addItem(1, "Audition");

    juce::PopupMenu chokeMenu;
    chokeMenu.addItem(10, "None", true, pad.chokeGroup == 0);
    for (int c = 1; c <= maxChokeGroups; ++c)
        chokeMenu.addItem(10 + c, "CH" + juce::String(c), true, pad.chokeGroup == c);
    menu.addSubMenu("Choke Group", chokeMenu);

    menu.addItem(2, "Mute", true, pad.muted);
    menu.addItem(3, "Solo", true, pad.solo);
    menu.addSeparator();
    menu.addItem(4, "Load Custom WAV...");
    menu.addItem(5, "Reset Pad to Default");

    const auto safe = juce::Component::SafePointer<KinetikEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target),
        [safe, padIndex](int result)
        {
            if (!safe || result == 0)
                return;
            auto& p = safe->model.pads[static_cast<std::size_t>(padIndex)];
            if (result == 1)
            {
                safe->previewPad(padIndex, 114, 240.0);
            }
            else if (result == 2)
            {
                p.muted = !p.muted;
                safe->syncPadsView();
                safe->syncPadEditor();
                safe->emitPatch(true);
            }
            else if (result == 3)
            {
                p.solo = !p.solo;
                safe->syncPadsView();
                safe->syncPadEditor();
                safe->emitPatch(true);
            }
            else if (result == 4)
            {
                safe->openLoadWavChooser(padIndex);
            }
            else if (result == 5)
            {
                safe->resetPadToDefault(padIndex);
            }
            else if (result >= 10 && result <= 10 + maxChokeGroups)
            {
                p.chokeGroup = result - 10;
                safe->syncPadsView();
                safe->syncQuickStrip();
                safe->syncPadEditor();
                safe->emitPatch(true);
            }
        });
}

// ============================================================================
// Keyboard & Note Preview
// ============================================================================
void KinetikEditor::previewPad(int padIndex, int velocity, double autoOffMs)
{
    if (padIndex < 0 || padIndex >= totalPads)
        return;
    previewNoteOn(model.pads[static_cast<std::size_t>(padIndex)].midiNote, velocity, autoOffMs);
}

void KinetikEditor::previewNoteOn(int pitch, int velocity, double autoOffMs)
{
    const int p = std::clamp(pitch, 0, 127);
    const int v = std::clamp(velocity, 1, 127);
    heldPitches.insert(p);
    if (onPreview)
        onPreview(p, v);
    if (autoOffMs > 0.0)
    {
        const double offAt = juce::Time::getMillisecondCounterHiRes() + autoOffMs;
        auto existing = std::find_if(autoOffNotes.begin(), autoOffNotes.end(),
            [p](const ScheduledNote& sn) { return sn.pitch == p; });
        if (existing != autoOffNotes.end())
            existing->offTimeMs = offAt;
        else if (autoOffNotes.size() < 128)
            autoOffNotes.push_back({ p, offAt });
    }
}

void KinetikEditor::previewNoteOff(int pitch)
{
    const int p = std::clamp(pitch, 0, 127);
    heldPitches.erase(p);
    if (onPreview)
        onPreview(p, 0);
}

void KinetikEditor::releaseKeys()
{
    const auto toRelease = heldPitches;
    heldPitches.clear();
    heldQwertyKeys.clear();
    autoOffNotes.clear();
    if (onPreview)
    {
        for (int p : toRelease)
            onPreview(p, 0);
    }
}

void KinetikEditor::advanceAutoOffs(double nowMs)
{
    for (auto it = autoOffNotes.begin(); it != autoOffNotes.end();)
    {
        if (nowMs >= it->offTimeMs)
        {
            previewNoteOff(it->pitch);
            it = autoOffNotes.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

bool KinetikEditor::handleQwertyPadKey(int keyCode, bool down)
{
    const int slot = bankPadForKeyCode(keyCode);
    if (slot < 0)
        return false;

    const auto upper = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(keyCode));
    const int padIdx = model.activeBank * padsPerBank + slot;
    const int pitch = model.pads[static_cast<std::size_t>(padIdx)].midiNote;

    if (down)
    {
        const bool alreadyHeld = std::any_of(heldQwertyKeys.begin(), heldQwertyKeys.end(),
            [upper, pitch](const auto& entry)
            {
                return juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(entry.first)) == upper
                    || entry.second == pitch;
            });
        if (!alreadyHeld)
        {
            heldQwertyKeys.emplace_back(keyCode, pitch);
            selectPad(padIdx);
            previewNoteOn(pitch, 112);
        }
    }
    else
    {
        for (auto it = heldQwertyKeys.begin(); it != heldQwertyKeys.end();)
        {
            if (it->first == keyCode
                || juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(it->first)) == upper)
            {
                const int releasedPitch = it->second;
                it = heldQwertyKeys.erase(it);
                previewNoteOff(releasedPitch);
            }
            else
            {
                ++it;
            }
        }
    }
    return true;
}

bool KinetikEditor::keyPressed(const juce::KeyPress& key)
{
    if (dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr)
        return false;

    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::escapeKey)
    {
        if (auto* win = findParentComponentOfClass<KinetikWindow>())
        {
            if (win->onShortcut && win->onShortcut(key))
                return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            triggerPanic();
            return true;
        }
        return false;
    }

    const auto ch = key.getTextCharacter();
    const int code = key.getKeyCode();
    if (ch == '[' || code == '[')
    {
        setActiveBank(0);
        return true;
    }
    if (ch == ']' || code == ']')
    {
        setActiveBank(1);
        return true;
    }

    return handleQwertyPadKey(code, true);
}

bool KinetikEditor::keyStateChanged(bool)
{
    if (dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr)
        return false;

    std::vector<int> releasedPitches;
    for (auto it = heldQwertyKeys.begin(); it != heldQwertyKeys.end();)
    {
        if (!juce::KeyPress::isKeyCurrentlyDown(it->first))
        {
            releasedPitches.push_back(it->second);
            it = heldQwertyKeys.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (int pitch : releasedPitches)
        previewNoteOff(pitch);
    return !releasedPitches.empty();
}

// ============================================================================
// Sync Helpers
// ============================================================================
int KinetikEditor::unresolvedIssueCount() const noexcept
{
    int count = 0;
    for (const auto& issue : model.unmappedItems)
    {
        if (issue.assignedPadIndex < 0)
            ++count;
    }
    return count;
}

int KinetikEditor::missingCorePadCount() const noexcept
{
    if (!model.isCustomPack)
        return 0;
    int count = 0;
    for (int i = 0; i < padsPerBank; ++i)
    {
        if (model.pads[static_cast<std::size_t>(i)].isFallbackDefault)
            ++count;
    }
    return count;
}

bool KinetikEditor::shouldShowBanner() const noexcept
{
    if (bannerDismissed)
        return false;
    if (importStatusMessage.isNotEmpty() && !model.isCustomPack)
        return true;
    if (!model.isCustomPack)
        return false;
    return unresolvedIssueCount() > 0 || missingCorePadCount() > 0;
}

void KinetikEditor::syncAllControlsFromModel()
{
    syncTopBar();
    syncBanner();
    syncPadsView();
    syncQuickStrip();
    syncPadEditor();
    syncBusFx();
    rebuildMapperRows();
    updateActiveViewVisibility();
}

void KinetikEditor::syncTopBar()
{
    // Kit selector: 3 built-in kits + optional custom pack entry
    kitSelector.clear(juce::dontSendNotification);
    for (int i = 0; i < factoryKitCount; ++i)
        kitSelector.addItem(factoryKitName(i), i + 1);

    int selectedId = 1;
    if (model.isCustomPack)
    {
        const juce::String customName = model.kitName.isNotEmpty() ? model.kitName : juce::String("Custom Kit");
        kitSelector.addItem("[Pack] " + customName, kCustomKitMenuId);
        selectedId = kCustomKitMenuId;
    }
    else
    {
        for (int i = 0; i < factoryKitCount; ++i)
        {
            if (model.kitName == factoryKitName(i))
            {
                selectedId = i + 1;
                break;
            }
        }
    }
    kitSelector.setSelectedId(selectedId, juce::dontSendNotification);

    bankABtn.setToggleState(model.activeBank == 0, juce::dontSendNotification);
    bankBBtn.setToggleState(model.activeBank == 1, juce::dontSendNotification);

    const int issues = unresolvedIssueCount();
    navButtons[3].setButtonText(issues > 0 ? ("Map (" + juce::String(issues) + ")") : "Unmapped / Map");
}

void KinetikEditor::syncBanner()
{
    const bool show = shouldShowBanner();
    warningBanner.setVisible(show);
    if (!show)
        return;

    const int issues = unresolvedIssueCount();
    const int missing = missingCorePadCount();
    juce::StringArray parts;
    if (issues > 0)
        parts.add(juce::String(issues) + (issues == 1 ? " unmapped/ambiguous file" : " unmapped/ambiguous files"));
    if (missing > 0)
        parts.add(juce::String(missing) + (missing == 1 ? " core pad using built-in fallback" : " core pads using built-in fallbacks"));

    if (parts.isEmpty() && importStatusMessage.isNotEmpty())
        bannerLabel.setText(importStatusMessage, juce::dontSendNotification);
    else
        bannerLabel.setText("Kit import note: " + parts.joinIntoString(" \u00b7 "), juce::dontSendNotification);

    bannerReviewBtn.setVisible(model.isCustomPack);
}

void KinetikEditor::syncVariantBox(int slot, int padIndex)
{
    auto& box = variantBoxes[static_cast<std::size_t>(slot)];
    box.clear(juce::dontSendNotification);
    const auto& pad = model.pads[static_cast<std::size_t>(padIndex)];
    for (std::size_t i = 0; i < pad.variants.size(); ++i)
    {
        const auto& v = pad.variants[i];
        box.addItem(v.displayName.isNotEmpty() ? v.displayName : juce::String("Sample " + juce::String(i + 1)),
                    static_cast<int>(i) + 1);
    }
    box.addSeparator();
    box.addItem("Load WAV...", kLoadWavMenuId);
    if (!pad.variants.empty())
    {
        const int sel = std::clamp(pad.selectedVariantIndex, 0, static_cast<int>(pad.variants.size()) - 1);
        box.setSelectedId(sel + 1, juce::dontSendNotification);
    }
}

void KinetikEditor::syncPadsView()
{
    for (int slot = 0; slot < padsPerBank; ++slot)
    {
        const int padIdx = model.activeBank * padsPerBank + slot;
        syncVariantBox(slot, padIdx);
        if (padButtons[static_cast<std::size_t>(slot)])
            padButtons[static_cast<std::size_t>(slot)]->repaint();
    }
}

void KinetikEditor::syncQuickStrip()
{
    const auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
    const juce::String bankTag = (selectedPadIdx < padsPerBank) ? "A" : "B";
    qsTitleLabel.setText("Pad " + juce::String(selectedPadIdx + 1).paddedLeft('0', 2) + " (" + bankTag + ") \u00b7 "
                         + pad.label + " \u00b7 " + formatPadMidiBadge(pad.midiNote),
                         juce::dontSendNotification);

    qsSliders[0].setValue(pad.gain, juce::dontSendNotification);
    qsSliders[1].setValue(pad.pan, juce::dontSendNotification);
    qsSliders[2].setValue(pad.tuneSemitones, juce::dontSendNotification);
    qsSliders[3].setValue(pad.decayMs, juce::dontSendNotification);
    qsSliders[4].setValue(pad.filterCutoffHz, juce::dontSendNotification);

    qsValues[0].setText(juce::String(juce::roundToInt(pad.gain * 100.0f)) + "%", juce::dontSendNotification);
    qsValues[1].setText(formatPan(pad.pan), juce::dontSendNotification);
    qsValues[2].setText((pad.tuneSemitones > 0.0f ? "+" : "") + juce::String(pad.tuneSemitones, 1) + " st", juce::dontSendNotification);
    qsValues[3].setText(formatMs(pad.decayMs), juce::dontSendNotification);
    qsValues[4].setText(formatHz(pad.filterCutoffHz), juce::dontSendNotification);

    qsChokeBox.setSelectedId(std::clamp(pad.chokeGroup, 0, maxChokeGroups) + 1, juce::dontSendNotification);
    qsOneShotToggle.setToggleState(pad.oneShot, juce::dontSendNotification);
    qsReverseToggle.setToggleState(pad.reverse, juce::dontSendNotification);
    if (qsWaveform) qsWaveform->repaint();
}

void KinetikEditor::syncPadEditor()
{
    pePadBox.clear(juce::dontSendNotification);
    for (int p = 0; p < totalPads; ++p)
    {
        const auto& info = model.pads[static_cast<std::size_t>(p)];
        const juce::String bankTag = (p < padsPerBank) ? "A" : "B";
        pePadBox.addItem("Pad " + juce::String(p + 1).paddedLeft('0', 2) + " (" + bankTag + ") \u00b7 "
                         + info.label + " [" + formatPadMidiBadge(info.midiNote) + "]", p + 1);
    }
    pePadBox.setSelectedId(selectedPadIdx + 1, juce::dontSendNotification);

    const auto& pad = model.pads[static_cast<std::size_t>(selectedPadIdx)];
    const auto* var = pad.activeVariant();
    if (var != nullptr)
    {
        const juce::String info = var->displayName
                                + (var->noteLabel.isNotEmpty() ? (" [" + var->noteLabel + "]") : "")
                                + (pad.isFallbackDefault ? " \u00b7 Built-in fallback" : "");
        peSampleInfoLabel.setText(info, juce::dontSendNotification);
        peSampleInfoLabel.setTooltip(var->sourcePath.isNotEmpty() ? var->sourcePath : var->builtinId);
    }
    else
    {
        peSampleInfoLabel.setText("No sample assigned", juce::dontSendNotification);
        peSampleInfoLabel.setTooltip({});
    }

    peTrimLabel.setText("Start " + juce::String(juce::roundToInt(pad.startNorm * 100.0f)) + "% \u00b7 End "
                        + juce::String(juce::roundToInt(pad.endNorm * 100.0f)) + "%",
                        juce::dontSendNotification);

    const std::array<float, 5> envVals { pad.attackMs, pad.holdMs, pad.decayMs, pad.sustain, pad.releaseMs };
    for (int i = 0; i < 5; ++i)
    {
        peEnvSliders[static_cast<std::size_t>(i)].setValue(envVals[static_cast<std::size_t>(i)], juce::dontSendNotification);
        peEnvValues[static_cast<std::size_t>(i)].setText(
            i == 3 ? (juce::String(juce::roundToInt(envVals[static_cast<std::size_t>(i)] * 100.0f)) + "%")
                   : formatMs(envVals[static_cast<std::size_t>(i)]),
            juce::dontSendNotification);
    }
    peOneShotToggle.setToggleState(pad.oneShot, juce::dontSendNotification);
    peReverseToggle.setToggleState(pad.reverse, juce::dontSendNotification);
    peMuteToggle.setToggleState(pad.muted, juce::dontSendNotification);
    peSoloToggle.setToggleState(pad.solo, juce::dontSendNotification);

    peTuneSlider.setValue(pad.tuneSemitones, juce::dontSendNotification);
    peTuneVal.setText((pad.tuneSemitones > 0.0f ? "+" : "") + juce::String(pad.tuneSemitones, 1) + " st", juce::dontSendNotification);
    peFineSlider.setValue(pad.fineCents, juce::dontSendNotification);
    peFineVal.setText((pad.fineCents > 0.0f ? "+" : "") + juce::String(juce::roundToInt(pad.fineCents)) + " ct", juce::dontSendNotification);

    peFilterToggle.setToggleState(pad.filterEnabled, juce::dontSendNotification);
    peFilterTypeBox.setSelectedId(static_cast<int>(pad.filterType) + 1, juce::dontSendNotification);
    peCutoffSlider.setValue(pad.filterCutoffHz, juce::dontSendNotification);
    peCutoffVal.setText(formatHz(pad.filterCutoffHz), juce::dontSendNotification);
    peResoSlider.setValue(pad.filterReso, juce::dontSendNotification);
    peResoVal.setText(juce::String(juce::roundToInt(pad.filterReso * 100.0f)) + "%", juce::dontSendNotification);

    peGainSlider.setValue(pad.gain, juce::dontSendNotification);
    peGainVal.setText(juce::String(juce::roundToInt(pad.gain * 100.0f)) + "%", juce::dontSendNotification);
    pePanSlider.setValue(pad.pan, juce::dontSendNotification);
    pePanVal.setText(formatPan(pad.pan), juce::dontSendNotification);
    peDriveSlider.setValue(pad.drive, juce::dontSendNotification);
    peDriveVal.setText(juce::String(juce::roundToInt(pad.drive * 100.0f)) + "%", juce::dontSendNotification);
    peVelSensSlider.setValue(pad.velocitySensitivity, juce::dontSendNotification);
    peVelSensVal.setText(juce::String(juce::roundToInt(pad.velocitySensitivity * 100.0f)) + "%", juce::dontSendNotification);

    peChokeBox.setSelectedId(std::clamp(pad.chokeGroup, 0, maxChokeGroups) + 1, juce::dontSendNotification);
    peMidiNoteSlider.setValue(pad.midiNote, juce::dontSendNotification);
    peMidiNoteVal.setText(formatPadMidiBadge(pad.midiNote), juce::dontSendNotification);

    if (peWaveform) peWaveform->repaint();
    if (peEnvCanvas) peEnvCanvas->repaint();
}

void KinetikEditor::syncBusFx()
{
    busSliders[0].setValue(model.bus.gain, juce::dontSendNotification);
    busSliders[1].setValue(model.bus.pan, juce::dontSendNotification);
    busSliders[2].setValue(model.bus.drive, juce::dontSendNotification);
    busSliders[3].setValue(model.bus.toneTilt, juce::dontSendNotification);
    busSliders[4].setValue(model.bus.glueComp, juce::dontSendNotification);
    busSliders[5].setValue(model.bus.roomMix, juce::dontSendNotification);
    busSliders[6].setValue(model.bus.limiterThresholdDb, juce::dontSendNotification);

    busValues[0].setText(juce::String(juce::roundToInt(model.bus.gain * 100.0f)) + "%", juce::dontSendNotification);
    busValues[1].setText(formatPan(model.bus.pan), juce::dontSendNotification);
    busValues[2].setText(juce::String(juce::roundToInt(model.bus.drive * 100.0f)) + "%", juce::dontSendNotification);
    const int tiltPct = juce::roundToInt(model.bus.toneTilt * 100.0f);
    busValues[3].setText((tiltPct > 0 ? "+" : "") + juce::String(tiltPct) + "%", juce::dontSendNotification);
    busValues[4].setText(juce::String(juce::roundToInt(model.bus.glueComp * 100.0f)) + "%", juce::dontSendNotification);
    busValues[5].setText(juce::String(juce::roundToInt(model.bus.roomMix * 100.0f)) + "%", juce::dontSendNotification);
    busValues[6].setText(juce::String(model.bus.limiterThresholdDb, 1) + " dB", juce::dontSendNotification);

    busLimiterToggle.setToggleState(model.bus.limiterEnabled, juce::dontSendNotification);
    busVelCurveBox.setSelectedId(static_cast<int>(model.velocityCurve) + 1, juce::dontSendNotification);
}

void KinetikEditor::rebuildMapperRows()
{
    mapNeedsReviewBtn.setToggleState(!mapperShowAll, juce::dontSendNotification);
    mapAllFilesBtn.setToggleState(mapperShowAll, juce::dontSendNotification);
    mapperRows.clear();

    for (std::size_t i = 0; i < model.unmappedItems.size(); ++i)
    {
        const auto& iss = model.unmappedItems[i];
        if (!mapperShowAll && iss.assignedPadIndex >= 0)
            continue;
        MapperRow r;
        r.isIssue = true;
        r.issueIndex = i;
        r.displayName = iss.displayName.isNotEmpty() ? iss.displayName : juce::File(iss.sourcePath).getFileNameWithoutExtension();
        r.sourcePath = iss.sourcePath;
        r.category = iss.inferredCategory;
        r.confidence = iss.reason.containsIgnoreCase("ambig") ? MatchConfidence::ambiguous : MatchConfidence::unrecognized;
        r.reason = iss.reason;
        r.assignedPadIndex = iss.assignedPadIndex;
        mapperRows.push_back(std::move(r));
    }

    if (mapperShowAll)
    {
        for (int p = 0; p < totalPads; ++p)
        {
            const auto& pad = model.pads[static_cast<std::size_t>(p)];
            for (std::size_t vi = 0; vi < pad.variants.size(); ++vi)
            {
                const auto& v = pad.variants[vi];
                MapperRow r;
                r.isIssue = false;
                r.mappedPadIndex = p;
                r.mappedVariantIndex = static_cast<int>(vi);
                r.displayName = v.displayName;
                r.sourcePath = v.sourcePath.isNotEmpty() ? v.sourcePath : v.builtinId;
                r.category = v.inferredCategory;
                r.confidence = v.confidence;
                r.assignedPadIndex = p;
                mapperRows.push_back(std::move(r));
            }
        }
    }

    const int pending = unresolvedIssueCount();
    mapSummaryLabel.setText(juce::String(pending) + " needing review \u00b7 "
                            + juce::String(static_cast<int>(mapperRows.size())) + " shown",
                            juce::dontSendNotification);
    syncTopBar();
    mapperTable.updateContent();
    mapperTable.repaint();
}

void KinetikEditor::updateActiveViewVisibility()
{
    padsView.setVisible(activeView == View::pads);
    padEditorView.setVisible(activeView == View::padEditor);
    busFxView.setVisible(activeView == View::busFx);
    mapperView.setVisible(activeView == View::mapper);
}

// ============================================================================
// Telemetry & Performance Polling (500 ms throttled pill + idle-gated scopes)
// ============================================================================
void KinetikEditor::updateTelemetry(const EngineTelemetry* telemetry)
{
    bool active = false;
    int voices = 0;
    if (telemetry != nullptr)
    {
        voices = telemetry->activeVoices.load(std::memory_order_relaxed);
        lastVoicesStolen = telemetry->voicesStolen.load(std::memory_order_relaxed);
        lastLimiterGrDb = telemetry->limiterGainReductionDb.load(std::memory_order_relaxed);
        const float pL = telemetry->peakLeft.load(std::memory_order_relaxed);
        const float pR = telemetry->peakRight.load(std::memory_order_relaxed);
        const float peak = std::max(pL, pR);
        active = (voices > 0 || peak > 0.002f);

        const std::size_t mem = telemetry->sampleMemoryBytes.load(std::memory_order_relaxed);
        if (mem > 0 || !lastSampleBytes.has_value())
            lastSampleBytes = mem;

        const int bankBase = model.activeBank * padsPerBank;
        for (int i = 0; i < totalPads; ++i)
        {
            const float raw = std::clamp(telemetry->padLevels[static_cast<std::size_t>(i)].load(std::memory_order_relaxed), 0.0f, 1.0f);
            float& disp = displayedPadLevels[static_cast<std::size_t>(i)];
            disp = raw > disp ? raw : (disp * 0.80f);
            if (disp < 0.004f)
                disp = 0.0f;
            if (activeView == View::pads && i >= bankBase && i < bankBase + padsPerBank)
            {
                const int slot = i - bankBase;
                if (std::abs(disp - prevPadLevels[static_cast<std::size_t>(slot)]) > 0.01f)
                {
                    prevPadLevels[static_cast<std::size_t>(slot)] = disp;
                    if (padButtons[static_cast<std::size_t>(slot)])
                        padButtons[static_cast<std::size_t>(slot)]->repaint();
                }
            }
        }
    }
    lastActiveVoices = voices;
    audioActive = active;

    if (activeView == View::busFx)
    {
        busLimiterGrLabel.setText("GR: " + juce::String(lastLimiterGrDb, 1) + " dB", juce::dontSendNotification);
        busScopeMetaLabel.setText(active ? (juce::String(voices) + "v active") : "Idle", juce::dontSendNotification);
    }
}

void KinetikEditor::updatePerformanceReadout(bool force)
{
    const auto now = juce::Time::getMillisecondCounter();
    if (!force && lastPerformanceRead != 0 && now - lastPerformanceRead < 500)
        return;
    lastPerformanceRead = now;

    if (readPerformance)
    {
        const auto perf = readPerformance();
        lastAudioLoad = perf.audioLoad;
        lastResidentBytes = perf.residentBytes;
        if (perf.sampleBytes.has_value())
            lastSampleBytes = perf.sampleBytes;
    }

    const juce::String cpuStr = lastAudioLoad.has_value()
        ? ("CPU " + juce::String(juce::roundToInt(*lastAudioLoad * 100.0)) + "%")
        : "CPU --";
    const juce::String ramStr = lastResidentBytes.has_value()
        ? ("RAM " + formatBytesMb(*lastResidentBytes))
        : "RAM --";
    const juce::String smpStr = " (Smp " + formatBytesMb(lastSampleBytes.value_or(0)) + ")";
    const juce::String voiceStr = juce::String(lastActiveVoices) + "v";

    const juce::String text = cpuStr + juce::String(L" \u00b7 ") + ramStr + smpStr + juce::String(L" \u00b7 ") + voiceStr;

    // Colour tiers: neutral < 70%, amber >= 70% CPU or >= 48 voices, coral >= 90% CPU
    const int tier = (lastAudioLoad.has_value() && *lastAudioLoad >= 0.90) ? 2
                   : ((lastAudioLoad.has_value() && *lastAudioLoad >= 0.70) || lastActiveVoices >= 48) ? 1
                   : 0;

    if (text != lastPerfText || tier != lastPerfTier)
    {
        lastPerfText = text;
        lastPerfTier = tier;
        perfLabel.setText(text, juce::dontSendNotification);
        perfLabel.setColour(juce::Label::textColourId,
                            tier == 2 ? colors.crit : (tier == 1 ? colors.warn : colors.textSec));
        repaint(perfLabel.getBounds().expanded(10, 6));
    }

    const juce::String tip =
        "Audio CPU deadline share: " + (lastAudioLoad.has_value() ? (juce::String(*lastAudioLoad * 100.0, 1) + "%") : "N/A") + "\n"
        "Process working-set RAM: " + (lastResidentBytes.has_value() ? formatBytesMb(*lastResidentBytes) : "N/A") + "\n"
        "Shared KINETIK sample pool: " + formatBytesMb(lastSampleBytes.value_or(0)) + "\n"
        "Active voices: " + juce::String(lastActiveVoices) + " / " + juce::String(maxVoices) + "\n"
        "Voices stolen: " + juce::String(lastVoicesStolen);
    perfLabel.setTooltip(tip);
}

void KinetikEditor::timerCallback()
{
    advanceAutoOffs(juce::Time::getMillisecondCounterHiRes());

    const auto* telemetry = readTelemetry ? readTelemetry() : nullptr;
    updateTelemetry(telemetry);
    updatePerformanceReadout(false);

    // Idle-gate scope pulls and FFT repaints when audio is silent
    if (audioActive || hadAudioLastTick)
    {
        if (readScope)
            scopeValidCount = readScope(scopeL.data(), scopeR.data(), static_cast<std::size_t>(scopeSamples));
        else
            scopeValidCount = 0;

        if (activeView == View::busFx && busScope)
            busScope->repaint();
    }
    hadAudioLastTick = audioActive;
}

// ============================================================================
// Paint & Responsive Layout
// ============================================================================
void KinetikEditor::paint(juce::Graphics& g)
{
    const auto& c = colors;
    const float cardRadius = std::clamp(cornerRadius + 2.0f, 0.0f, 12.0f);

    g.fillAll(c.bg);

    // Top bar background (56 px)
    g.setColour(c.surface);
    g.fillRect(0, 0, getWidth(), kTopBarHeight);
    g.setColour(c.border);
    g.drawHorizontalLine(kTopBarHeight - 1, 0.0f, static_cast<float>(getWidth()));

    // KN brand mark + KINETIK title
    const juce::Rectangle<float> mark(12.0f, 14.0f, 28.0f, 28.0f);
    g.setColour(c.accent);
    g.fillRoundedRectangle(mark, std::clamp(cornerRadius, 0.0f, 8.0f));
    g.setColour(c.onAccent);
    g.setFont(makeMono(12.0f, juce::Font::bold));
    g.drawText("KN", mark, juce::Justification::centred);

    g.setColour(c.ink);
    g.setFont(makeFont(13.5f, juce::Font::bold));
    g.drawText("KINETIK", 46, 14, 68, 28, juce::Justification::centredLeft);

    // Performance / RAM / Voices monitor pill frame
    if (perfLabel.isVisible() && perfLabel.getWidth() >= 60)
    {
        const auto perfR = perfLabel.getBounds().expanded(6, 4).toFloat();
        g.setColour(c.surface);
        g.fillRoundedRectangle(perfR, 12.0f);
        g.setColour(lastPerfTier == 2 ? c.critBorder : (lastPerfTier == 1 ? c.warnBorder : c.border));
        g.drawRoundedRectangle(perfR, 12.0f, 1.0f);
    }

    // Warning banner background
    if (warningBanner.isVisible())
    {
        const auto br = warningBanner.getBounds().toFloat();
        g.setColour(c.warnSoft);
        g.fillRect(br);
        g.setColour(c.warnBorder);
        g.drawHorizontalLine(juce::roundToInt(br.getBottom() - 1.0f), br.getX(), br.getRight());
    }

    // Active view card chrome
    if (activeView == View::pads && quickStrip.isVisible())
    {
        const auto qr = quickStrip.getBounds().translated(padsView.getX(), padsView.getY());
        drawCard(g, qr, cardRadius, c.surface, c.border);
    }
    else if (activeView == View::busFx)
    {
        const auto bo = busFxView.getPosition();
        if (busScope)
        {
            const auto sr = busScope->getBounds().translated(bo.x, bo.y).expanded(8, 28).withTrimmedBottom(-16);
            drawCard(g, sr, cardRadius, c.surface, c.border);
        }
    }

    // Drag-and-drop folder overlay
    if (dragHoverFolder)
    {
        g.setColour(c.signalSoft);
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(4.0f), cardRadius);
        g.setColour(c.signal);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(4.0f), cardRadius, 2.0f);
        g.setFont(makeFont(18.0f, juce::Font::bold));
        g.drawText("Drop Folder to Import Drum Kit", getLocalBounds(), juce::Justification::centred);
    }
}

void KinetikEditor::resized()
{
    const int w = getWidth();
    const int h = getHeight();
    if (w < 100 || h < 100)
        return;

    layoutTopBar();

    auto content = juce::Rectangle<int>(0, kTopBarHeight, w, std::max(1, h - kTopBarHeight));
    layoutBanner(content);
    content = content.reduced(kPad);

    padsView.setBounds(content);
    padEditorView.setBounds(content);
    busFxView.setBounds(content);
    mapperView.setBounds(content);

    const auto local = juce::Rectangle<int>(0, 0, content.getWidth(), content.getHeight());
    layoutPadsView(local);
    layoutPadEditorView(local);
    layoutBusFxView(local);
    layoutMapperView(local);
}

void KinetikEditor::layoutTopBar()
{
    const int w = getWidth();
    int lx = 112;

    const int kitW = std::clamp(w / 8, 124, 164);
    kitSelector.setBounds(lx, 13, kitW, 30);
    lx += kitW + 5;

    const bool wide = w >= 1220;
    importKitBtn.setButtonText(wide ? "Import Kit Folder..." : "Import Kit...");
    const int importW = wide ? 128 : 96;
    importKitBtn.setBounds(lx, 13, importW, 30);
    lx += importW + 5;

    bankABtn.setBounds(lx, 13, 50, 30);
    lx += 52;
    bankBBtn.setBounds(lx, 13, 50, 30);
    lx += 58;

    // Right side: Panic + Perf Pill
    const int panicW = w >= 1140 ? 82 : 62;
    panicBtn.setButtonText(w >= 1140 ? "Panic / Stop" : "Panic");
    const int perfW = std::clamp(w / 4, 214, 256);
    panicBtn.setBounds(w - panicW - 10, 13, panicW, 30);
    perfLabel.setBounds(panicBtn.getX() - perfW - 10, 17, perfW - 6, 22);

    // Center: 4 View tabs
    const int navAvail = std::max(140, perfLabel.getX() - lx - 12);
    constexpr std::array<int, 4> navWeights { 56, 80, 62, 112 };
    int totalW = 0;
    for (int nw : navWeights) totalW += nw;
    const float scale = std::min(1.0f, static_cast<float>(navAvail) / static_cast<float>(totalW));
    for (int i = 0; i < 4; ++i)
    {
        const int bw = std::max(40, juce::roundToInt(static_cast<float>(navWeights[static_cast<std::size_t>(i)]) * scale));
        navButtons[static_cast<std::size_t>(i)].setBounds(lx, 12, bw, 32);
        lx += bw + 3;
    }
}

void KinetikEditor::layoutBanner(juce::Rectangle<int>& area)
{
    if (!warningBanner.isVisible())
    {
        warningBanner.setBounds(0, kTopBarHeight, getWidth(), 0);
        return;
    }
    auto row = area.removeFromTop(kBannerHeight);
    warningBanner.setBounds(row);
    auto inner = juce::Rectangle<int>(0, 0, row.getWidth(), row.getHeight()).reduced(12, 4);
    bannerDismissBtn.setBounds(inner.removeFromRight(26));
    inner.removeFromRight(6);
    if (bannerReviewBtn.isVisible())
    {
        bannerReviewBtn.setBounds(inner.removeFromRight(120));
        inner.removeFromRight(10);
    }
    bannerLabel.setBounds(inner);
}

void KinetikEditor::layoutPadsView(juce::Rectangle<int> a)
{
    if (a.getWidth() < 240 || a.getHeight() < 220)
        return;

    // Bottom Selected-Pad Quick Strip
    const int qsH = std::clamp(a.getHeight() / 4, 112, 138);
    auto qsArea = a.removeFromBottom(qsH);
    quickStrip.setBounds(qsArea);
    {
        auto q = juce::Rectangle<int>(0, 0, qsArea.getWidth(), qsArea.getHeight()).reduced(10, 8);
        auto hdr = q.removeFromTop(24);
        qsEditBtn.setBounds(hdr.removeFromRight(88));
        hdr.removeFromRight(8);
        qsReverseToggle.setBounds(hdr.removeFromRight(76));
        hdr.removeFromRight(8);
        qsOneShotToggle.setBounds(hdr.removeFromRight(84));
        hdr.removeFromRight(10);
        qsChokeBox.setBounds(hdr.removeFromRight(76));
        hdr.removeFromRight(6);
        qsChokeLabel.setBounds(hdr.removeFromRight(44));
        qsTitleLabel.setBounds(hdr);
        q.removeFromTop(6);

        const int waveW = std::clamp(q.getWidth() * 34 / 100, 180, 340);
        if (qsWaveform)
            qsWaveform->setBounds(q.removeFromLeft(waveW));
        q.removeFromLeft(14);

        // 5 quick sliders arranged across 2 neat rows
        const int colW = std::max(100, (q.getWidth() - kGap * 2) / 3);
        const int rowH = std::max(24, q.getHeight() / 2);
        auto row1 = q.removeFromTop(rowH);
        auto row2 = q;
        auto place = [&](juce::Rectangle<int> cell, int idx)
        {
            qsLabels[static_cast<std::size_t>(idx)].setBounds(cell.removeFromLeft(44));
            qsValues[static_cast<std::size_t>(idx)].setBounds(cell.removeFromRight(52));
            qsSliders[static_cast<std::size_t>(idx)].setBounds(cell);
        };
        place(row1.removeFromLeft(colW), 0);
        row1.removeFromLeft(kGap);
        place(row1.removeFromLeft(colW), 1);
        row1.removeFromLeft(kGap);
        place(row1, 2);

        const int colW2 = std::max(120, (row2.getWidth() - kGap) / 2);
        place(row2.removeFromLeft(colW2), 3);
        row2.removeFromLeft(kGap);
        place(row2, 4);
    }

    a.removeFromBottom(kGap);

    // 4x4 MPC bottom-to-top grid (visual row 0 = pads 12..15, visual row 3 = pads 0..3)
    const int gapX = 10;
    const int gapY = 10;
    const int cellW = std::max(80, (a.getWidth() - 3 * gapX) / 4);
    const int cellH = std::max(60, (a.getHeight() - 3 * gapY) / 4);
    const int comboH = 22;

    for (int visRow = 0; visRow < 4; ++visRow)
    {
        const int padRow = 3 - visRow; // bottom-to-top
        for (int col = 0; col < 4; ++col)
        {
            const int slot = padRow * 4 + col;
            const int cx = a.getX() + col * (cellW + gapX);
            const int cy = a.getY() + visRow * (cellH + gapY);
            variantBoxes[static_cast<std::size_t>(slot)].setBounds(cx, cy, cellW, comboH);
            if (padButtons[static_cast<std::size_t>(slot)])
                padButtons[static_cast<std::size_t>(slot)]->setBounds(cx, cy + comboH + 3, cellW,
                                                                      std::max(34, cellH - comboH - 3));
        }
    }
}

void KinetikEditor::layoutPadEditorView(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 220)
        return;

    auto top = a.removeFromTop(32);
    pePrevBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(4);
    peNextBtn.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(6);
    pePadBox.setBounds(top.removeFromLeft(std::clamp(top.getWidth() / 3, 180, 280)));
    top.removeFromLeft(8);
    peAuditionBtn.setBounds(top.removeFromLeft(82));
    top.removeFromLeft(6);
    peLoadWavBtn.setBounds(top.removeFromLeft(94));
    top.removeFromLeft(6);
    peResetBtn.setBounds(top.removeFromLeft(82));
    top.removeFromLeft(10);
    peTrimLabel.setBounds(top.removeFromRight(160));
    peSampleInfoLabel.setBounds(top);
    a.removeFromTop(kGap);

    const int waveH = std::clamp(a.getHeight() * 34 / 100, 130, 240);
    if (peWaveform)
        peWaveform->setBounds(a.removeFromTop(waveH));
    a.removeFromTop(kGap + 4);

    // Split bottom: AHDSR (left 50%) | Pitch / Filter / Amp (right 50%)
    const int halfW = (a.getWidth() - 16) / 2;
    auto left = a.removeFromLeft(halfW);
    a.removeFromLeft(16);
    auto right = a;

    const int envH = std::clamp(left.getHeight() * 44 / 100, 90, 160);
    if (peEnvCanvas)
        peEnvCanvas->setBounds(left.removeFromTop(envH));
    left.removeFromTop(8);
    for (int i = 0; i < 5; ++i)
    {
        auto r = left.removeFromTop(26);
        peEnvLabels[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(64));
        peEnvValues[static_cast<std::size_t>(i)].setBounds(r.removeFromRight(60));
        peEnvSliders[static_cast<std::size_t>(i)].setBounds(r);
        left.removeFromTop(4);
    }
    left.removeFromTop(6);
    auto togRow = left.removeFromTop(26);
    peOneShotToggle.setBounds(togRow.removeFromLeft(92));
    peReverseToggle.setBounds(togRow.removeFromLeft(86));
    peMuteToggle.setBounds(togRow.removeFromLeft(70));
    peSoloToggle.setBounds(togRow.removeFromLeft(70));

    auto placeRow = [](juce::Rectangle<int> r, juce::Label& l, juce::Slider& s, juce::Label& v)
    {
        l.setBounds(r.removeFromLeft(76));
        v.setBounds(r.removeFromRight(68));
        s.setBounds(r);
    };
    placeRow(right.removeFromTop(26), peTuneLabel, peTuneSlider, peTuneVal);
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), peFineLabel, peFineSlider, peFineVal);
    right.removeFromTop(10);

    auto fltHdr = right.removeFromTop(26);
    peFilterToggle.setBounds(fltHdr.removeFromLeft(120));
    peFilterTypeBox.setBounds(fltHdr.removeFromLeft(120));
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), peCutoffLabel, peCutoffSlider, peCutoffVal);
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), peResoLabel, peResoSlider, peResoVal);
    right.removeFromTop(10);

    placeRow(right.removeFromTop(26), peGainLabel, peGainSlider, peGainVal);
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), pePanLabel, pePanSlider, pePanVal);
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), peDriveLabel, peDriveSlider, peDriveVal);
    right.removeFromTop(4);
    placeRow(right.removeFromTop(26), peVelSensLabel, peVelSensSlider, peVelSensVal);
    right.removeFromTop(8);

    auto chRow = right.removeFromTop(26);
    peChokeLabel.setBounds(chRow.removeFromLeft(88));
    peChokeBox.setBounds(chRow.removeFromLeft(110));
    right.removeFromTop(6);
    placeRow(right.removeFromTop(26), peMidiNoteLabel, peMidiNoteSlider, peMidiNoteVal);
}

void KinetikEditor::layoutBusFxView(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 220)
        return;

    const int leftW = std::clamp(a.getWidth() * 44 / 100, 320, 480);
    auto left = a.removeFromLeft(leftW).reduced(4, 4);
    a.removeFromLeft(16);

    for (int i = 0; i < 6; ++i)
    {
        auto r = left.removeFromTop(32);
        busLabels[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(102));
        busValues[static_cast<std::size_t>(i)].setBounds(r.removeFromRight(62));
        busSliders[static_cast<std::size_t>(i)].setBounds(r);
        left.removeFromTop(6);
    }

    left.removeFromTop(10);
    auto limHdr = left.removeFromTop(26);
    busLimiterToggle.setBounds(limHdr.removeFromLeft(140));
    busLimiterGrLabel.setBounds(limHdr);
    left.removeFromTop(4);
    auto limRow = left.removeFromTop(32);
    busLabels[6].setBounds(limRow.removeFromLeft(102));
    busValues[6].setBounds(limRow.removeFromRight(62));
    busSliders[6].setBounds(limRow);

    left.removeFromTop(16);
    auto velRow = left.removeFromTop(30);
    busVelCurveLabel.setBounds(velRow.removeFromLeft(102));
    busVelCurveBox.setBounds(velRow.removeFromLeft(160));

    // Right: live stereo Waveform/Spectrum scope
    auto right = a.reduced(8, 8);
    auto scopeHdr = right.removeFromTop(26);
    busVizBtns[0].setBounds(scopeHdr.removeFromLeft(84));
    scopeHdr.removeFromLeft(4);
    busVizBtns[1].setBounds(scopeHdr.removeFromLeft(84));
    busScopeMetaLabel.setBounds(scopeHdr);
    right.removeFromTop(8);
    if (busScope)
        busScope->setBounds(right);
}

void KinetikEditor::layoutMapperView(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 180)
        return;

    auto bar = a.removeFromTop(32);
    mapNeedsReviewBtn.setBounds(bar.removeFromLeft(108));
    bar.removeFromLeft(6);
    mapAllFilesBtn.setBounds(bar.removeFromLeft(84));
    bar.removeFromLeft(12);
    mapRestoreBtn.setBounds(bar.removeFromRight(138));
    bar.removeFromRight(6);
    mapImportBtn.setBounds(bar.removeFromRight(134));
    bar.removeFromRight(10);
    mapSummaryLabel.setBounds(bar);

    a.removeFromTop(8);
    mapperTable.setBounds(a);
}

// ============================================================================
// KinetikWindow
// ============================================================================
KinetikWindow::KinetikWindow(const juce::String& title,
                             std::unique_ptr<KinetikEditor> content,
                             PluginWindowHost* host,
                             const WorkspaceTheme* theme)
    : PluginWindowFrame(title, host, theme,
                        juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setResizable(true, false);
    setResizeLimits(1060, 720, 1920, 1280);
    if (content != nullptr && theme != nullptr)
        content->applyTheme(*theme);
    setContentOwned(content.release(), true);
    placeAttachedInitial(getWidth(), getHeight());
}

KinetikWindow::~KinetikWindow()
{
    if (getContentComponent() != nullptr)
        editor().releaseKeys();
    clearContentComponent();
}

KinetikEditor& KinetikWindow::editor()
{
    return *static_cast<KinetikEditor*>(getContentComponent());
}

void KinetikWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (getContentComponent() != nullptr)
        editor().applyTheme(theme);
}

void KinetikWindow::closeButtonPressed()
{
    editor().finishGesture();
    editor().releaseKeys();
    if (onDeactivate)
        onDeactivate();
    setVisible(false);
}

void KinetikWindow::activeWindowStatusChanged()
{
    PluginWindowFrame::activeWindowStatusChanged();
    if (!isActiveWindow() && getContentComponent() != nullptr)
    {
        editor().finishGesture();
        editor().releaseKeys();
        if (onDeactivate)
            onDeactivate();
    }
}

bool KinetikWindow::keyPressed(const juce::KeyPress& key)
{
    const auto shortcut = onShortcut;
    const auto safe = SafePointer(this);
    if (shortcut && shortcut(key))
        return true;
    return safe && PluginWindowFrame::keyPressed(key);
}
} // namespace musika::ui
