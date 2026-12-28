// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "OctaformEditor.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

namespace musika::ui
{
using namespace octaform;

namespace
{
constexpr int kTopBarHeight = 56;
constexpr int kPad = 14;
constexpr int kGap = 8;

juce::Colour subtleOverlay(const workspace::PluginColours& c, float alpha) noexcept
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

juce::String formatProgTag(const Patch& p)
{
    if (p.mode == PresetType::drum)
        return "KIT " + juce::String(p.kitIndex + 1).paddedLeft('0', 2) + " · DRUMS";
    if (p.mode == PresetType::sub808)
        return "SUB " + juce::String(p.subIndex + 1).paddedLeft('0', 2) + " · 808";
    const auto& prog = gmProgram(p.program);
    const auto& fam = gmFamily(prog.familyIndex);
    return "PROG " + juce::String(prog.program).paddedLeft('0', 3) + " · " + juce::String(fam.name).toUpperCase();
}

juce::String formatMidiNote(int note)
{
    const int clamped = std::clamp(note, 0, 127);
    const int octave = (clamped / 12) - 1;
    return juce::String(pitchClassName(clamped)) + juce::String(octave);
}

const char* categoryLabel(DrumCategory cat) noexcept
{
    switch (cat)
    {
        case DrumCategory::kickSnare: return "Kick/Snare";
        case DrumCategory::cymbal:    return "Cymbal";
        case DrumCategory::tom:       return "Tom";
        case DrumCategory::latin:     return "Latin";
        case DrumCategory::aux:       return "Aux";
    }
    return "Aux";
}

juce::String chokeBadge(ChokeGroup grp)
{
    switch (grp)
    {
        case ChokeGroup::hats:    return "CH1 Hats";
        case ChokeGroup::whistle: return "CH2 Whistle";
        case ChokeGroup::guiro:   return "CH3 Guiro";
        case ChokeGroup::cuica:   return "CH4 Cuica";
        case ChokeGroup::none:    break;
    }
    return "-";
}

juce::String formatEnvTime(float sec)
{
    if (sec < 1.0f)
        return juce::String(juce::roundToInt(sec * 1000.0f)) + " ms";
    return juce::String(sec, 2) + " s";
}

bool isBlackKey(int semitoneInOctave) noexcept
{
    return semitoneInOctave == 1 || semitoneInOctave == 3 || semitoneInOctave == 6
        || semitoneInOctave == 8 || semitoneInOctave == 10;
}

// 13-key playable QWERTY offsets (lower octave Z..M, upper octave Q..U)
int qwertyOffsetForKey(int keyCode) noexcept
{
    switch (juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(keyCode)))
    {
        case 'Z': return 0;
        case 'S': return 1;
        case 'X': return 2;
        case 'D': return 3;
        case 'C': return 4;
        case 'V': return 5;
        case 'G': return 6;
        case 'B': return 7;
        case 'H': return 8;
        case 'N': return 9;
        case 'J': return 10;
        case 'M': return 11;
        case 'Q': return 12;
        case '2': return 13;
        case 'W': return 14;
        case '3': return 15;
        case 'E': return 16;
        case 'R': return 17;
        case '5': return 18;
        case 'T': return 19;
        case '6': return 20;
        case 'Y': return 21;
        case '7': return 22;
        case 'U': return 23;
        case 'I': return 24;
        default:  return -1;
    }
}
} // namespace

// ============================================================================
// Theme-Aware Studio LookAndFeel
// ============================================================================
class OctaformEditor::Look final : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        applyColours(workspace::resolvePluginColours(workspace::palettes.front()),
                     workspace::ThemeOverrides::defaultCornerRadius);
    }

    void applyColours(const workspace::PluginColours& c, float radius)
    {
        colors = c;
        cornerRadius = radius;

        setColour(juce::ResizableWindow::backgroundColourId, c.bg);
        setColour(juce::PopupMenu::backgroundColourId, c.surface);
        setColour(juce::PopupMenu::textColourId, c.ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, c.accentSoft);
        setColour(juce::PopupMenu::highlightedTextColourId, c.accent);
        setColour(juce::ComboBox::backgroundColourId, c.elevated);
        setColour(juce::ComboBox::outlineColourId, c.borderStrong);
        setColour(juce::ComboBox::textColourId, c.ink);
        setColour(juce::ComboBox::arrowColourId, c.textSec);
        setColour(juce::TextEditor::backgroundColourId, c.canvas);
        setColour(juce::TextEditor::textColourId, c.ink);
        setColour(juce::TextEditor::outlineColourId, c.borderStrong);
        setColour(juce::TextEditor::focusedOutlineColourId, c.accentBorder);
        setColour(juce::ListBox::backgroundColourId, c.bg);
        setColour(juce::ListBox::outlineColourId, c.border);
        setColour(juce::ScrollBar::thumbColourId, c.textSec.withAlpha(0.28f));
        setColour(juce::ToggleButton::textColourId, c.textSec);
        setColour(juce::ToggleButton::tickColourId, c.accent);
        setColour(juce::ToggleButton::tickDisabledColourId, c.textMuted);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                              bool hovered, bool pressed) override
    {
        const auto role = b.getComponentID();
        const bool on = b.getToggleState();
        const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
        const float btnRadius = role == "step"
            ? std::clamp(cornerRadius * 0.55f, 0.0f, 4.0f)
            : std::clamp(cornerRadius * 0.85f, 0.0f, 8.0f);

        juce::Colour fill = colors.elevated;
        juce::Colour stroke = colors.borderStrong;

        if (role == "nav")
        {
            fill = on ? colors.accentSoft : (hovered ? subtleOverlay(colors, 0.055f) : juce::Colours::transparentBlack);
            stroke = on ? colors.accentBorder : juce::Colours::transparentBlack;
        }
        else if (role == "primary")
        {
            fill = pressed ? colors.accent.darker(0.18f)
                 : (hovered ? (colors.isLight ? colors.accent.darker(0.08f) : colors.accent.brighter(0.10f))
                            : colors.accent);
            stroke = colors.accent;
        }
        else if (role == "blue")
        {
            fill = on ? colors.audioSoft : (hovered ? colors.elevatedHover : colors.elevated);
            stroke = on ? colors.audioBorder : colors.borderStrong;
        }
        else if (role == "pill")
        {
            fill = on ? colors.elevated : (hovered ? subtleOverlay(colors, 0.055f) : juce::Colours::transparentBlack);
            stroke = on ? colors.accentBorder : colors.border;
        }
        else if (role == "ghost")
        {
            fill = hovered ? subtleOverlay(colors, 0.06f) : juce::Colours::transparentBlack;
            stroke = colors.border;
        }
        else if (role == "pad")
        {
            fill = (pressed || on) ? colors.accentSoft : (hovered ? colors.elevatedHover : colors.elevated);
            stroke = (pressed || on) ? colors.accent : colors.borderStrong;
        }
        else if (role == "step")
        {
            fill = on ? colors.accent : (hovered ? colors.elevatedHover : colors.bg);
            stroke = on ? colors.accent : colors.borderStrong;
        }
        else if (on)
        {
            fill = colors.accentSoft;
            stroke = colors.accentBorder;
        }
        else if (pressed)
        {
            fill = colors.elevated.darker(0.15f);
        }
        else if (hovered)
        {
            fill = colors.elevatedHover;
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
        const auto role = b.getComponentID();
        const bool on = b.getToggleState();
        juce::Colour col = colors.ink;
        if (role == "primary")
            col = colors.onAccent;
        else if (role == "step" && on)
            col = colors.onAccent;
        else if (role == "nav")
            col = on ? colors.accent : colors.textSec;
        else if (role == "blue")
            col = on ? colors.audio : colors.textSec;
        else if (role == "pill")
            col = on ? colors.accent : colors.textSec;
        else if (role == "ghost")
            col = colors.textSec;
        else if (on)
            col = colors.accent;

        g.setColour(col.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
        g.setFont(makeFont(role == "step" ? 10.0f : 12.0f,
                           (role == "primary" || on) ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(4, 1), juce::Justification::centred, 2);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h,
                          float sliderPos, float, float,
                          juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        const bool isVert = (style == juce::Slider::LinearVertical || style == juce::Slider::LinearBarVertical);
        const auto fill = slider.isColourSpecified(juce::Slider::trackColourId)
            ? slider.findColour(juce::Slider::trackColourId) : colors.accent;
        const auto trackBg = subtleOverlay(colors, colors.isLight ? 0.16f : 0.14f);

        if (isVert)
        {
            const float cx = x + w * 0.5f;
            const float trackW = 4.0f;
            const float top = static_cast<float>(y + 6);
            const float bot = static_cast<float>(y + h - 6);
            const float pos = std::clamp(sliderPos, top, bot);

            g.setColour(trackBg);
            g.fillRoundedRectangle(cx - trackW * 0.5f, top, trackW, std::max(1.0f, bot - top), 2.0f);
            g.setColour(fill);
            g.fillRoundedRectangle(cx - trackW * 0.5f, pos, trackW, std::max(0.0f, bot - pos), 2.0f);
            g.setColour(colors.isLight ? juce::Colours::white : colors.ink);
            g.fillEllipse(cx - 6.0f, pos - 6.0f, 12.0f, 12.0f);
            g.setColour(fill);
            g.drawEllipse(cx - 6.0f, pos - 6.0f, 12.0f, 12.0f, 1.5f);
        }
        else
        {
            const float cy = y + h * 0.5f;
            const float trackH = 4.0f;
            const float left = static_cast<float>(x + 6);
            const float right = static_cast<float>(x + w - 6);
            const float pos = std::clamp(sliderPos, left, right);

            g.setColour(trackBg);
            g.fillRoundedRectangle(left, cy - trackH * 0.5f, std::max(1.0f, right - left), trackH, 2.0f);
            g.setColour(fill);
            g.fillRoundedRectangle(left, cy - trackH * 0.5f, std::max(0.0f, pos - left), trackH, 2.0f);
            g.setColour(colors.isLight ? juce::Colours::white : colors.ink);
            g.fillEllipse(pos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
            g.setColour(fill);
            g.drawEllipse(pos - 6.0f, cy - 6.0f, 12.0f, 12.0f, 1.5f);
        }
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& tb,
                          bool hovered, bool) override
    {
        const auto r = tb.getLocalBounds().toFloat();
        const bool on = tb.getToggleState();
        const auto box = juce::Rectangle<float>(r.getX() + 2.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f);
        const auto accent = tb.getComponentID() == "blue" ? colors.audio : colors.accent;

        g.setColour(on ? accent.withAlpha(0.22f) : (hovered ? colors.elevatedHover : colors.bg));
        g.fillRoundedRectangle(box, 3.0f);
        g.setColour(on ? accent : colors.borderStrong);
        g.drawRoundedRectangle(box, 3.0f, 1.2f);
        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath(box.getX() + 3.0f, box.getCentreY());
            tick.lineTo(box.getX() + 6.0f, box.getBottom() - 3.5f);
            tick.lineTo(box.getRight() - 3.0f, box.getY() + 3.5f);
            g.setColour(accent);
            g.strokePath(tick, juce::PathStrokeType(1.8f));
        }
        g.setColour(on ? colors.ink : colors.textSec);
        g.setFont(makeFont(12.0f, on ? juce::Font::bold : juce::Font::plain));
        g.drawText(tb.getButtonText(),
                   tb.getLocalBounds().withTrimmedLeft(22),
                   juce::Justification::centredLeft, true);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool,
                      int, int, int, int, juce::ComboBox& box) override
    {
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width),
                                              static_cast<float>(height)).reduced(0.5f);
        const float rad = std::clamp(cornerRadius * 0.85f, 0.0f, 8.0f);
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(r, rad);
        g.setColour(box.hasKeyboardFocus(true) ? colors.accentBorder
                                               : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(r, rad, 1.0f);

        const float ax = static_cast<float>(width) - 16.0f;
        const float ay = static_cast<float>(height) * 0.5f;
        juce::Path arrow;
        arrow.startNewSubPath(ax - 3.5f, ay - 2.0f);
        arrow.lineTo(ax, ay + 2.0f);
        arrow.lineTo(ax + 3.5f, ay - 2.0f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId));
        g.strokePath(arrow, juce::PathStrokeType(1.4f));
    }

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override
    {
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width),
                                              static_cast<float>(height));
        g.setColour(colors.surface);
        g.fillRect(r);
        g.setColour(colors.borderStrong);
        g.drawRect(r.reduced(0.5f), 1.0f);
    }

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        if (isSeparator)
        {
            g.setColour(colors.border);
            g.fillRect(area.reduced(8, 0).withHeight(1).withY(area.getCentreY()));
            return;
        }
        if (isHighlighted && isActive)
        {
            g.setColour(colors.accentSoft);
            g.fillRoundedRectangle(area.toFloat().reduced(3.0f, 1.0f),
                                   std::clamp(cornerRadius * 0.6f, 0.0f, 5.0f));
        }
        juce::LookAndFeel_V4::drawPopupMenuItem(g, area, false, isActive, false,
                                                isTicked, hasSubMenu, text, shortcutKeyText,
                                                icon,
                                                textColourToUse != nullptr ? textColourToUse
                                                    : (isHighlighted && isActive ? &colors.accent : &colors.ink));
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return makeFont(12.0f); }
    juce::Font getPopupMenuFont() override { return makeFont(12.0f); }

private:
    workspace::PluginColours colors { workspace::resolvePluginColours(workspace::palettes.front()) };
    float cornerRadius { workspace::ThemeOverrides::defaultCornerRadius };
};

// ============================================================================
// Real-Time Audio Analyzer Canvas (Waveform / Spectrum / Stereo / Vector / 808)
// ============================================================================
class OctaformEditor::ScopeCanvas final : public juce::Component
{
public:
    ScopeCanvas(OctaformEditor& owner, bool subOnly) : editor(owner), isSubMode(subOnly)
    {
        setOpaque(false);
    }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds();
        if (r.isEmpty())
            return;
        drawCard(g, r, std::clamp(editor.cornerRadius * 0.85f, 0.0f, 8.0f), editor.colors.bg, editor.colors.border);
        const auto area = r.toFloat().reduced(8.0f);
        if (area.getWidth() < 20.0f || area.getHeight() < 20.0f)
            return;

        if (isSubMode)
        {
            paintSubSpectrum(g, area);
            return;
        }

        switch (editor.vizMode)
        {
            case VizMode::waveform:    paintWaveform(g, area); break;
            case VizMode::spectrum:    paintSpectrum(g, area); break;
            case VizMode::stereoScope: paintStereoScope(g, area); break;
            case VizMode::vector:      paintVectorScope(g, area); break;
        }
    }

private:
    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        g.setColour(subtleOverlay(c, c.isLight ? 0.10f : 0.08f));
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
            g.drawText("Awaiting audio...", area, juce::Justification::centred);
            return;
        }

        juce::Path pL, pR;
        const int drawN = std::min(n, 512);
        const int start = n - drawN;
        const float mid = area.getCentreY();
        const float amp = area.getHeight() * 0.45f;
        for (int i = 0; i < drawN; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(drawN - 1);
            const float x = area.getX() + t * area.getWidth();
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
        g.setColour(c.accent.withAlpha(0.45f));
        g.strokePath(pR, juce::PathStrokeType(1.3f));
        g.setColour(c.audio);
        g.strokePath(pL, juce::PathStrokeType(1.7f));

        g.setColour(c.textMuted);
        g.setFont(makeMono(10.0f));
        g.drawText("L/R TIME DOMAIN", area, juce::Justification::topLeft);
    }

    void computeSpectrumDb(std::array<float, scopeSamples / 2>& magsDb) const
    {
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
        constexpr float norm = 1.0f / static_cast<float>(scopeSamples * 0.25f);
        for (std::size_t i = 0; i < scopeSamples / 2; ++i)
        {
            const float mag = std::max(1.0e-5f, buf[i] * norm);
            magsDb[i] = std::clamp(20.0f * std::log10(mag), -72.0f, 6.0f);
        }
    }

    void paintSpectrum(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        constexpr float minHz = 20.0f;
        constexpr float maxHz = 20000.0f;
        const auto hzToX = [&](float hz)
        {
            const float t = std::log(std::clamp(hz, minHz, maxHz) / minHz) / std::log(maxHz / minHz);
            return area.getX() + t * area.getWidth();
        };

        // Grid ticks
        g.setFont(makeMono(9.5f));
        for (float hz : { 50.0f, 100.0f, 500.0f, 1000.0f, 5000.0f, 11000.0f })
        {
            const float x = hzToX(hz);
            const bool isCut = std::abs(hz - 11000.0f) < 10.0f;
            g.setColour(isCut && editor.model.cutout.enabled ? c.accentBorder : subtleOverlay(c, c.isLight ? 0.10f : 0.08f));
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom() - 12.0f);
            g.setColour(isCut && editor.model.cutout.enabled ? c.accent : c.textMuted);
            const juce::String lbl = hz >= 1000.0f ? (juce::String(juce::roundToInt(hz / 1000.0f)) + "k")
                                                   : juce::String(juce::roundToInt(hz));
            g.drawText(lbl, juce::roundToInt(x) - 14, juce::roundToInt(area.getBottom() - 12.0f), 28, 12,
                       juce::Justification::centred);
        }

        // Accent band at ~11 kHz when Cutout enabled
        if (editor.model.cutout.enabled)
        {
            const float x0 = hzToX(9200.0f);
            const float x1 = hzToX(13000.0f);
            g.setColour(c.accentSoft);
            g.fillRect(x0, area.getY(), std::max(4.0f, x1 - x0), area.getHeight() - 12.0f);
        }

        const auto plotArea = area.withTrimmedBottom(14.0f);
        std::array<float, scopeSamples / 2> magsDb {};
        computeSpectrumDb(magsDb);

        const float sr = static_cast<float>(std::max(8000.0, editor.rate));
        juce::Path spec;
        juce::Path specFill;
        const int steps = std::max(2, static_cast<int>(plotArea.getWidth()));
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float hz = minHz * std::pow(maxHz / minHz, t);
            const int bin = std::clamp(juce::roundToInt(hz * static_cast<float>(scopeSamples) / sr),
                                       1, (scopeSamples / 2) - 1);
            const float normDb = (magsDb[static_cast<std::size_t>(bin)] + 72.0f) / 78.0f;
            const float x = plotArea.getX() + t * plotArea.getWidth();
            const float y = plotArea.getBottom() - std::clamp(normDb, 0.0f, 1.0f) * plotArea.getHeight();
            if (i == 0)
            {
                spec.startNewSubPath(x, y);
                specFill.startNewSubPath(x, plotArea.getBottom());
                specFill.lineTo(x, y);
            }
            else
            {
                spec.lineTo(x, y);
                specFill.lineTo(x, y);
            }
        }
        specFill.lineTo(plotArea.getRight(), plotArea.getBottom());
        specFill.closeSubPath();
        g.setColour(c.audio.withAlpha(0.18f));
        g.fillPath(specFill);
        g.setColour(c.audio);
        g.strokePath(spec, juce::PathStrokeType(1.5f));

        // Analytic GM 11 kHz Cutout overlay curve
        juce::Path notch;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float hz = minHz * std::pow(maxHz / minHz, t);
            const float mag = cutoutMagnitude(editor.model.cutout, hz, editor.rate);
            const float db = std::clamp(20.0f * std::log10(std::max(0.01f, mag)), -24.0f, 3.0f);
            const float x = plotArea.getX() + t * plotArea.getWidth();
            const float y = plotArea.getY() + (1.0f - (db + 24.0f) / 27.0f) * plotArea.getHeight() * 0.55f + 4.0f;
            if (i == 0)
                notch.startNewSubPath(x, y);
            else
                notch.lineTo(x, y);
        }
        g.setColour(editor.model.cutout.enabled ? c.accent : c.textMuted.withAlpha(0.6f));
        g.strokePath(notch, juce::PathStrokeType(1.4f));

        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText(editor.model.cutout.enabled ? "FFT + 11 kHz NOTCH ACTIVE" : "FFT FULL RANGE",
                   plotArea, juce::Justification::topLeft);
    }

    void paintStereoScope(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        const auto topHalf = area.withHeight(area.getHeight() * 0.48f);
        const auto botHalf = area.withTrimmedTop(area.getHeight() * 0.52f);
        g.setColour(subtleOverlay(c, c.isLight ? 0.10f : 0.08f));
        g.drawHorizontalLine(juce::roundToInt(topHalf.getCentreY()), topHalf.getX(), topHalf.getRight());
        g.drawHorizontalLine(juce::roundToInt(botHalf.getCentreY()), botHalf.getX(), botHalf.getRight());

        const int n = static_cast<int>(editor.scopeValidCount);
        const int drawN = std::min(n, 512);
        const int start = n - drawN;
        if (drawN >= 2)
        {
            juce::Path pL, pR;
            for (int i = 0; i < drawN; ++i)
            {
                const float x = area.getX() + static_cast<float>(i) / static_cast<float>(drawN - 1) * area.getWidth();
                const float yL = topHalf.getCentreY() - std::clamp(editor.scopeL[static_cast<std::size_t>(start + i)], -1.0f, 1.0f) * topHalf.getHeight() * 0.44f;
                const float yR = botHalf.getCentreY() - std::clamp(editor.scopeR[static_cast<std::size_t>(start + i)], -1.0f, 1.0f) * botHalf.getHeight() * 0.44f;
                if (i == 0) { pL.startNewSubPath(x, yL); pR.startNewSubPath(x, yR); }
                else        { pL.lineTo(x, yL); pR.lineTo(x, yR); }
            }
            g.setColour(c.audio);
            g.strokePath(pL, juce::PathStrokeType(1.5f));
            g.setColour(c.accent);
            g.strokePath(pR, juce::PathStrokeType(1.5f));
        }
        g.setFont(makeMono(9.5f));
        g.setColour(c.audio);
        g.drawText("LEFT", topHalf, juce::Justification::topLeft);
        g.setColour(c.accent);
        g.drawText("RIGHT", botHalf, juce::Justification::topLeft);
    }

    void paintVectorScope(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        const float size = std::min(area.getWidth(), area.getHeight()) - 6.0f;
        const auto sq = juce::Rectangle<float>(size, size).withCentre(area.getCentre());
        g.setColour(subtleOverlay(c, c.isLight ? 0.11f : 0.09f));
        g.drawEllipse(sq, 1.0f);
        g.drawVerticalLine(juce::roundToInt(sq.getCentreX()), sq.getY(), sq.getBottom());
        g.drawHorizontalLine(juce::roundToInt(sq.getCentreY()), sq.getX(), sq.getRight());
        g.drawLine(sq.getX(), sq.getBottom(), sq.getRight(), sq.getY(), 0.7f);
        g.drawLine(sq.getX(), sq.getY(), sq.getRight(), sq.getBottom(), 0.7f);

        const int n = static_cast<int>(editor.scopeValidCount);
        const int drawN = std::min(n, 512);
        const int start = n - drawN;
        if (drawN >= 2)
        {
            juce::Path path;
            const float rad = size * 0.45f;
            for (int i = 0; i < drawN; ++i)
            {
                const float l = std::clamp(editor.scopeL[static_cast<std::size_t>(start + i)], -1.0f, 1.0f);
                const float r = std::clamp(editor.scopeR[static_cast<std::size_t>(start + i)], -1.0f, 1.0f);
                // M/S rotation
                const float x = sq.getCentreX() + (l - r) * 0.7071f * rad;
                const float y = sq.getCentreY() - (l + r) * 0.7071f * rad;
                if (i == 0) path.startNewSubPath(x, y);
                else        path.lineTo(x, y);
            }
            g.setColour(c.audio.withAlpha(0.85f));
            g.strokePath(path, juce::PathStrokeType(1.3f));
        }
        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText("M/S VECTORSCOPE", area, juce::Justification::topLeft);
    }

    void paintSubSpectrum(juce::Graphics& g, juce::Rectangle<float> area) const
    {
        const auto& c = editor.colors;
        constexpr float minHz = 30.0f;
        constexpr float maxHz = 1000.0f;
        const auto hzToX = [&](float hz)
        {
            const float t = std::log(std::clamp(hz, minHz, maxHz) / minHz) / std::log(maxHz / minHz);
            return area.getX() + t * area.getWidth();
        };

        const auto plotArea = area.withTrimmedBottom(14.0f);
        g.setFont(makeMono(9.5f));
        for (float hz : { 30.0f, 60.0f, 90.0f, 180.0f, 350.0f, 700.0f, 1000.0f })
        {
            const float x = hzToX(hz);
            const bool isXover = std::abs(hz - 90.0f) < 1.0f;
            g.setColour(isXover && editor.model.sub808.subSafeXover90Hz ? c.accentBorder : subtleOverlay(c, c.isLight ? 0.10f : 0.08f));
            g.drawVerticalLine(juce::roundToInt(x), plotArea.getY(), plotArea.getBottom());
            g.setColour(isXover && editor.model.sub808.subSafeXover90Hz ? c.accent : c.textMuted);
            g.drawText(juce::String(juce::roundToInt(hz)), juce::roundToInt(x) - 16,
                       juce::roundToInt(plotArea.getBottom() + 1.0f), 32, 12, juce::Justification::centred);
        }

        if (editor.model.sub808.subSafeXover90Hz)
        {
            g.setColour(c.audioSoft);
            g.fillRect(plotArea.getX(), plotArea.getY(), hzToX(90.0f) - plotArea.getX(), plotArea.getHeight());
        }

        std::array<float, scopeSamples / 2> magsDb {};
        computeSpectrumDb(magsDb);
        const float sr = static_cast<float>(std::max(8000.0, editor.rate));
        juce::Path curve;
        const int steps = std::max(2, static_cast<int>(plotArea.getWidth()));
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float hz = minHz * std::pow(maxHz / minHz, t);
            const int bin = std::clamp(juce::roundToInt(hz * static_cast<float>(scopeSamples) / sr),
                                       1, (scopeSamples / 2) - 1);
            const float normDb = (magsDb[static_cast<std::size_t>(bin)] + 72.0f) / 78.0f;
            const float x = plotArea.getX() + t * plotArea.getWidth();
            const float y = plotArea.getBottom() - std::clamp(normDb, 0.0f, 1.0f) * plotArea.getHeight();
            if (i == 0) curve.startNewSubPath(x, y);
            else        curve.lineTo(x, y);
        }
        g.setColour(c.audio);
        g.strokePath(curve, juce::PathStrokeType(1.8f));

        // Fundamental marker
        if (editor.last808HzSeen >= minHz && editor.last808HzSeen <= maxHz)
        {
            const float fx = hzToX(editor.last808HzSeen);
            g.setColour(c.accent);
            g.drawVerticalLine(juce::roundToInt(fx), plotArea.getY(), plotArea.getBottom());
        }
    }

    OctaformEditor& editor;
    bool isSubMode { false };
};

// ============================================================================
// AHDSR Envelope Curve Canvas
// ============================================================================
class OctaformEditor::EnvelopeCanvas final : public juce::Component
{
public:
    EnvelopeCanvas(OctaformEditor& owner, bool isFilter)
        : editor(owner), filterEnv(isFilter) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto col = filterEnv ? c.audio : c.accent;
        const auto r = getLocalBounds();
        if (r.isEmpty())
            return;
        drawCard(g, r, std::clamp(editor.cornerRadius * 0.75f, 0.0f, 7.0f), c.bg, c.border);
        const auto a = r.toFloat().reduced(10.0f, 8.0f);
        if (a.getWidth() < 20.0f || a.getHeight() < 16.0f)
            return;

        const auto& env = filterEnv ? editor.model.fltEnv : editor.model.volEnv;
        const float wA = std::max(0.02f, env.attackSec);
        const float wH = std::max(0.0f, env.holdSec);
        const float wD = std::max(0.03f, env.decaySec);
        const float wS = 0.35f;
        const float wR = std::max(0.03f, env.releaseSec);
        const float total = wA + wH + wD + wS + wR;

        const float x0 = a.getX();
        const float xA = x0 + (wA / total) * a.getWidth();
        const float xH = xA + (wH / total) * a.getWidth();
        const float xD = xH + (wD / total) * a.getWidth();
        const float xS = xD + (wS / total) * a.getWidth();
        const float xR = a.getRight();

        const float yBot = a.getBottom();
        const float yTop = a.getY() + 4.0f;
        const float ySus = yBot - std::clamp(env.sustain, 0.0f, 1.0f) * (yBot - yTop);

        juce::Path line;
        line.startNewSubPath(x0, yBot);
        line.lineTo(xA, yTop);
        line.lineTo(xH, yTop);
        line.lineTo(xD, ySus);
        line.lineTo(xS, ySus);
        line.lineTo(xR, yBot);

        juce::Path fill = line;
        fill.lineTo(x0, yBot);
        fill.closeSubPath();

        g.setColour(col.withAlpha(0.16f));
        g.fillPath(fill);
        g.setColour(col);
        g.strokePath(line, juce::PathStrokeType(2.0f));

        // Node dots
        for (const auto pt : { juce::Point<float>(xA, yTop), { xH, yTop }, { xD, ySus }, { xS, ySus } })
        {
            g.setColour(c.bg);
            g.fillEllipse(pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f);
            g.setColour(col);
            g.drawEllipse(pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f, 1.5f);
        }

        g.setColour(c.textMuted);
        g.setFont(makeMono(9.5f));
        g.drawText("A  ->  H  ->  D  ->  S  ->  R", r.reduced(8, 3), juce::Justification::topRight);
    }

private:
    OctaformEditor& editor;
    bool filterEnv { false };
};

// ============================================================================
// Playable 2-Octave Keyboard Strip (C .. C+24, velocity by vertical click pos)
// ============================================================================
class OctaformEditor::KeyboardStrip final : public juce::Component
{
public:
    explicit KeyboardStrip(OctaformEditor& owner) : editor(owner) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        if (r.isEmpty())
            return;
        drawCard(g, r, std::clamp(editor.cornerRadius * 0.85f, 0.0f, 8.0f), c.bg, c.border);
        const auto inner = r.toFloat().reduced(3.0f);
        const int baseNote = (editor.model.baseOctave + 1) * 12;

        // 15 white keys across 2 octaves + top C (0..24 inclusive)
        const int numWhite = 15;
        const float ww = inner.getWidth() / static_cast<float>(numWhite);

        const auto whiteKeyFill = c.isLight ? juce::Colour(0xffffffff) : juce::Colour(0xffe7ebf0);
        const auto whiteKeyOutline = c.isLight ? c.borderStrong : juce::Colour(0xff232934);
        const auto blackKeyFill = c.isLight ? juce::Colour(0xff222834) : juce::Colour(0xff181c24);
        const auto blackKeyOutline = c.isLight ? juce::Colour(0xff12161e) : juce::Colour(0xff343c4a);

        // Pass 1: white keys
        int wIdx = 0;
        for (int i = 0; i <= 24; ++i)
        {
            if (isBlackKey(i % 12))
                continue;
            const int note = baseNote + i;
            const bool active = editor.heldKeys.contains(note);
            const auto kr = juce::Rectangle<float>(inner.getX() + wIdx * ww, inner.getY(), ww - 1.5f, inner.getHeight());
            g.setColour(active ? c.accent : whiteKeyFill);
            g.fillRoundedRectangle(kr, 3.0f);
            g.setColour(whiteKeyOutline);
            g.drawRoundedRectangle(kr, 3.0f, 1.0f);

            if (i % 12 == 0)
            {
                g.setColour(active ? c.onAccent : (c.isLight ? c.textSec : c.textMuted));
                g.setFont(makeMono(9.0f, juce::Font::bold));
                g.drawText(formatMidiNote(note), kr.reduced(2.0f, 4.0f), juce::Justification::centredBottom);
            }
            ++wIdx;
        }

        // Pass 2: black keys
        wIdx = 0;
        for (int i = 0; i <= 24; ++i)
        {
            const int semi = i % 12;
            if (!isBlackKey(semi))
            {
                ++wIdx;
                continue;
            }
            const int note = baseNote + i;
            const bool active = editor.heldKeys.contains(note);
            const float bw = ww * 0.62f;
            const float bh = inner.getHeight() * 0.60f;
            const float bx = inner.getX() + wIdx * ww - bw * 0.5f - 0.75f;
            const auto kr = juce::Rectangle<float>(bx, inner.getY(), bw, bh);
            g.setColour(active ? c.audio : blackKeyFill);
            g.fillRoundedRectangle(kr, 2.5f);
            g.setColour(active ? (c.isLight ? c.audio.darker(0.25f) : c.ink) : blackKeyOutline);
            g.drawRoundedRectangle(kr, 2.5f, 1.0f);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (mouseNote >= 0)
        {
            editor.previewNoteOff(mouseNote);
            mouseNote = -1;
        }
        const auto hit = hitTestKey(e.position);
        if (hit.first < 0)
            return;
        mouseNote = hit.first;
        editor.previewNoteOn(mouseNote, hit.second);
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const auto hit = hitTestKey(e.position);
        if (hit.first == mouseNote)
            return;
        if (mouseNote >= 0)
            editor.previewNoteOff(mouseNote);
        mouseNote = hit.first;
        if (mouseNote >= 0)
            editor.previewNoteOn(mouseNote, hit.second);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (mouseNote >= 0)
        {
            editor.previewNoteOff(mouseNote);
            mouseNote = -1;
            repaint();
        }
    }

private:
    std::pair<int, int> hitTestKey(juce::Point<float> pt) const
    {
        const auto inner = getLocalBounds().toFloat().reduced(3.0f);
        if (!inner.contains(pt))
            return { -1, 0 };
        const int baseNote = (editor.model.baseOctave + 1) * 12;
        const float ww = inner.getWidth() / 15.0f;

        // Check black keys first
        int wIdx = 0;
        for (int i = 0; i <= 24; ++i)
        {
            if (!isBlackKey(i % 12))
            {
                ++wIdx;
                continue;
            }
            const float bw = ww * 0.62f;
            const float bh = inner.getHeight() * 0.60f;
            const float bx = inner.getX() + wIdx * ww - bw * 0.5f - 0.75f;
            const juce::Rectangle<float> kr(bx, inner.getY(), bw, bh);
            if (kr.contains(pt))
            {
                const float normY = std::clamp((pt.y - kr.getY()) / std::max(1.0f, kr.getHeight()), 0.0f, 1.0f);
                const int vel = std::clamp(juce::roundToInt(40.0f + normY * 87.0f), 1, 127);
                return { baseNote + i, vel };
            }
        }

        // White keys
        wIdx = 0;
        for (int i = 0; i <= 24; ++i)
        {
            if (isBlackKey(i % 12))
                continue;
            const juce::Rectangle<float> kr(inner.getX() + wIdx * ww, inner.getY(), ww, inner.getHeight());
            if (kr.contains(pt))
            {
                const float normY = std::clamp((pt.y - kr.getY()) / std::max(1.0f, kr.getHeight()), 0.0f, 1.0f);
                const int vel = std::clamp(juce::roundToInt(32.0f + normY * 95.0f), 1, 127);
                return { baseNote + i, vel };
            }
            ++wIdx;
        }
        return { -1, 0 };
    }

    OctaformEditor& editor;
    int mouseNote { -1 };
};

// ============================================================================
// 6-Lane x 16-Step Drum Sequencer Grid
// ============================================================================
class OctaformEditor::DrumGridCanvas final : public juce::Component
{
public:
    explicit DrumGridCanvas(OctaformEditor& owner) : editor(owner) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        if (r.isEmpty())
            return;
        drawCard(g, r, std::clamp(editor.cornerRadius * 0.85f, 0.0f, 8.0f), c.bg, c.border);

        const int labelW = 112;
        const int pad = 6;
        const int gridW = std::max(16, r.getWidth() - labelW - pad * 2);
        const int gridH = std::max(12, r.getHeight() - pad * 2);
        const float cellW = static_cast<float>(gridW) / static_cast<float>(seqSteps);
        const float cellH = static_cast<float>(gridH) / static_cast<float>(drumSeqLanes);
        const float cellRadius = std::clamp(editor.cornerRadius * 0.5f, 0.0f, 4.0f);

        for (int lane = 0; lane < drumSeqLanes; ++lane)
        {
            const float y = static_cast<float>(pad) + lane * cellH;
            g.setColour(c.textSec);
            g.setFont(makeMono(11.0f));
            g.drawText(drumSeqLanesInfo[static_cast<std::size_t>(lane)].label,
                       pad, juce::roundToInt(y), labelW - 6, juce::roundToInt(cellH),
                       juce::Justification::centredRight);

            for (int step = 0; step < seqSteps; ++step)
            {
                const float x = static_cast<float>(labelW + pad) + step * cellW;
                const auto cell = juce::Rectangle<float>(x, y, cellW, cellH).reduced(2.0f);
                const std::uint8_t val = editor.drumSteps[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
                const bool isPlayhead = (editor.drumSeqPlaying && editor.drumSeqStep == step);
                const bool isBeat = (step % 4 == 0);

                juce::Colour fill = isBeat ? c.elevated : c.surface;
                juce::Colour stroke = isPlayhead ? c.accent : c.border;
                if (val == 1)
                {
                    fill = c.audioSoft;
                    stroke = c.audioBorder;
                }
                else if (val == 2)
                {
                    fill = c.accent;
                    stroke = c.accent;
                }

                g.setColour(fill);
                g.fillRoundedRectangle(cell, cellRadius);
                g.setColour(stroke);
                g.drawRoundedRectangle(cell, cellRadius, isPlayhead ? 1.8f : 1.0f);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int labelW = 112;
        const int pad = 6;
        const int gridW = std::max(16, getWidth() - labelW - pad * 2);
        const int gridH = std::max(12, getHeight() - pad * 2);
        const float relX = e.position.x - static_cast<float>(labelW + pad);
        const float relY = e.position.y - static_cast<float>(pad);
        if (relX < 0.0f || relY < 0.0f)
            return;
        const int step = static_cast<int>(std::floor(relX * static_cast<float>(seqSteps) / static_cast<float>(gridW)));
        const int lane = static_cast<int>(std::floor(relY * static_cast<float>(drumSeqLanes) / static_cast<float>(gridH)));
        if (lane < 0 || lane >= drumSeqLanes || step < 0 || step >= seqSteps)
            return;
        auto& cell = editor.drumSteps[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
        if (e.mods.isPopupMenu())
            cell = (cell == 0) ? 2 : 0;
        else
            cell = static_cast<std::uint8_t>((cell + 1) % 3);

        if (cell > 0)
        {
            const int note = drumSeqLanesInfo[static_cast<std::size_t>(lane)].note;
            editor.previewNoteOn(note, cell == 2 ? 120 : 88, 120.0);
        }
        repaint();
    }

private:
    OctaformEditor& editor;
};

// ============================================================================
// Architecture & Spec Custom-Painted Diagrams
// ============================================================================
class OctaformEditor::DiagramCanvas final : public juce::Component
{
public:
    enum class Kind { pipeline, cutout, midi };
    DiagramCanvas(OctaformEditor& owner, Kind k) : editor(owner), kind(k) {}

    void paint(juce::Graphics& g) override
    {
        const auto& c = editor.colors;
        const auto r = getLocalBounds();
        if (r.isEmpty())
            return;
        drawCard(g, r, std::clamp(editor.cornerRadius, 0.0f, 10.0f), c.bg, c.border);
        const auto a = r.toFloat().reduced(16.0f);
        if (a.getWidth() < 40.0f || a.getHeight() < 40.0f)
            return;

        if (kind == Kind::pipeline)
            paintPipeline(g, a);
        else if (kind == Kind::cutout)
            paintCutoutCurve(g, a);
        else
            paintMidiDiagram(g, a);
    }

private:
    void paintBox(juce::Graphics& g, juce::Rectangle<float> box, const juce::String& tag,
                  const juce::String& title, const juce::StringArray& lines, juce::Colour accent) const
    {
        const auto& c = editor.colors;
        const float boxRadius = std::clamp(editor.cornerRadius * 0.85f, 0.0f, 8.0f);
        g.setColour(c.surface);
        g.fillRoundedRectangle(box, boxRadius);
        g.setColour(accent);
        g.drawRoundedRectangle(box, boxRadius, 1.2f);
        auto inner = box.reduced(10.0f, 8.0f);
        g.setColour(accent);
        g.setFont(makeMono(9.5f, juce::Font::bold));
        g.drawText(tag, inner.removeFromTop(14.0f), juce::Justification::centredLeft);
        g.setColour(c.ink);
        g.setFont(makeFont(12.5f, juce::Font::bold));
        g.drawText(title, inner.removeFromTop(18.0f), juce::Justification::centredLeft);
        inner.removeFromTop(4.0f);
        g.setColour(c.textSec);
        g.setFont(makeFont(10.5f));
        for (const auto& l : lines)
            g.drawText(l, inner.removeFromTop(15.0f), juce::Justification::centredLeft, true);
    }

    void paintArrow(juce::Graphics& g, float x0, float y0, float x1, float y1, juce::Colour col) const
    {
        g.setColour(col);
        g.drawArrow(juce::Line<float>(x0, y0, x1, y1), 1.8f, 7.0f, 6.0f);
    }

    void paintPipeline(juce::Graphics& g, juce::Rectangle<float> a) const
    {
        const auto& c = editor.colors;
        struct Stage { const char* tag; const char* title; const char* l1; const char* l2; const char* l3; bool amber; };
        constexpr std::array<Stage, 5> stages {{
            { "01 · INPUT",      "MIDI / Note Router", "Velocity & Sustain",   "Ch.10 Choke Arbiter",  "Mono 4ms 808 Steal", true },
            { "02 · SYNTHESIS",  "Physical DSP Core",  "Fletcher & Thiran",    "Helmholtz 7-Band Bow", "Bessel Drum & 808",  true },
            { "03 · MODULATION", "AHDSR & Macros",     "Dual Vol / Filter Env","Hold Before Decay",    "8 Context Macros",   false },
            { "04 · ACOUSTICS",  "Body & 11k Cutout",  "Drum Room + Glue",     "GM 11 kHz Notch",      "90 Hz Sub-Safe",     false },
            { "05 · MASTER FX",  "Serial Bus & Out",   "Sat & Stereo Chorus",  "Echo & Concert Hall",  "Limiter & Scope Tap",true }
        }};
        const float gap = 16.0f;
        const float boxW = (a.getWidth() - gap * 4.0f) / 5.0f;
        const float boxH = std::min(148.0f, a.getHeight());
        const float y = a.getCentreY() - boxH * 0.5f;
        for (int i = 0; i < 5; ++i)
        {
            const float x = a.getX() + i * (boxW + gap);
            const auto& s = stages[static_cast<std::size_t>(i)];
            paintBox(g, { x, y, boxW, boxH }, s.tag, s.title, { s.l1, s.l2, s.l3 },
                     s.amber ? c.accentBorder : c.audioBorder);
            if (i < 4)
                paintArrow(g, x + boxW + 2.0f, a.getCentreY(), x + boxW + gap - 2.0f, a.getCentreY(), c.accent);
        }
    }

    void paintCutoutCurve(juce::Graphics& g, juce::Rectangle<float> a) const
    {
        const auto& c = editor.colors;
        auto plot = a.withTrimmedLeft(40.0f).withTrimmedBottom(20.0f).withTrimmedTop(16.0f);
        constexpr float minHz = 20.0f;
        constexpr float maxHz = 20000.0f;
        const auto hzToX = [&](float hz)
        {
            const float t = std::log(std::clamp(hz, minHz, maxHz) / minHz) / std::log(maxHz / minHz);
            return plot.getX() + t * plot.getWidth();
        };

        // Highlight ~11 kHz notch band
        const float x0 = hzToX(9200.0f);
        const float x1 = hzToX(13000.0f);
        g.setColour(c.accentSoft);
        g.fillRect(x0, plot.getY(), std::max(8.0f, x1 - x0), plot.getHeight());
        g.setColour(c.accentBorder);
        g.drawRect(x0, plot.getY(), std::max(8.0f, x1 - x0), plot.getHeight(), 1.0f);
        g.setColour(c.accent);
        g.setFont(makeMono(10.0f, juce::Font::bold));
        g.drawText("~11 kHz Notch", juce::roundToInt((x0 + x1) * 0.5f) - 48,
                   juce::roundToInt(plot.getY() - 16.0f), 96, 14, juce::Justification::centred);

        // dB grid
        g.setFont(makeMono(9.5f));
        for (float db : { 0.0f, -6.0f, -12.0f, -18.0f })
        {
            const float y = plot.getY() + (-db / 22.0f) * plot.getHeight();
            g.setColour(subtleOverlay(c, c.isLight ? 0.11f : 0.09f));
            g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
            g.setColour(c.textMuted);
            g.drawText(juce::String(juce::roundToInt(db)) + " dB",
                       juce::roundToInt(a.getX()), juce::roundToInt(y) - 6, 36, 12,
                       juce::Justification::centredRight);
        }

        // Bypass flat reference line
        g.setColour(c.audio.withAlpha(0.5f));
        g.drawHorizontalLine(juce::roundToInt(plot.getY()), plot.getX(), plot.getRight());

        // Live curve via octaform::cutoutMagnitude()
        Cutout11kParams active = editor.model.cutout;
        active.enabled = true;
        juce::Path curve;
        const int steps = std::max(2, static_cast<int>(plot.getWidth()));
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float hz = minHz * std::pow(maxHz / minHz, t);
            const float mag = cutoutMagnitude(active, hz, editor.rate);
            const float db = std::clamp(20.0f * std::log10(std::max(0.05f, mag)), -22.0f, 1.0f);
            const float x = plot.getX() + t * plot.getWidth();
            const float y = plot.getY() + (-db / 22.0f) * plot.getHeight();
            if (i == 0) curve.startNewSubPath(x, y);
            else        curve.lineTo(x, y);
        }
        g.setColour(c.accent);
        g.strokePath(curve, juce::PathStrokeType(2.4f));

        // Freq axis
        for (float hz : { 20.0f, 100.0f, 1000.0f, 5000.0f, 11000.0f, 20000.0f })
        {
            const float x = hzToX(hz);
            g.setColour(std::abs(hz - 11000.0f) < 10.0f ? c.accent : c.textMuted);
            const juce::String lbl = hz >= 1000.0f ? juce::String(juce::roundToInt(hz / 1000.0f)) + " kHz"
                                                   : juce::String(juce::roundToInt(hz)) + " Hz";
            g.drawText(lbl, juce::roundToInt(x) - 24, juce::roundToInt(plot.getBottom() + 4.0f), 48, 14,
                       juce::Justification::centred);
        }
    }

    void paintMidiDiagram(juce::Graphics& g, juce::Rectangle<float> a) const
    {
        const auto& c = editor.colors;
        const float colW = (a.getWidth() - 56.0f) / 3.0f;
        const float h = std::min(120.0f, a.getHeight() * 0.72f);
        const float cy = a.getCentreY();
        paintBox(g, { a.getX(), cy - h * 0.5f, colW, h },
                 "1 · SMF .MID PARSER", "MThd / MTrk Chunks",
                 { "Reads format 0 / 1 / 2", "Extracts 0xCn PC# & Tempo", "960 PPQ tick conversion" }, c.audioBorder);
        paintBox(g, { a.getX() + colW + 28.0f, cy - h * 0.5f, colW, h },
                 "2 · CHANNEL ROUTER", "Single-Timbral Split",
                 { "1 OCTAFORM per MIDI ch", "Auto-applies BPM if empty", "Single undo history step" }, c.accentBorder);
        const float rightX = a.getX() + (colW + 28.0f) * 2.0f;
        const float halfH = (h - 10.0f) * 0.5f;
        paintBox(g, { rightX, cy - h * 0.5f, colW, halfH },
                 "CH 1-9, 11-16 · MELODIC", "GM1 Prog 001-128",
                 { "Wire 0x00-0x7F -> Patch" }, c.audioBorder);
        paintBox(g, { rightX, cy - h * 0.5f + halfH + 10.0f, colW, halfH },
                 "CH 10 · PERCUSSION", "Studio Drum Kit",
                 { "Notes 35-81, CH1-CH4" }, c.accentBorder);
        paintArrow(g, a.getX() + colW + 2.0f, cy, a.getX() + colW + 26.0f, cy, c.audio);
        paintArrow(g, a.getX() + colW * 2.0f + 30.0f, cy - 12.0f, rightX - 2.0f, cy - h * 0.25f, c.audio);
        paintArrow(g, a.getX() + colW * 2.0f + 30.0f, cy + 12.0f, rightX - 2.0f, cy + h * 0.25f, c.accent);
    }

    OctaformEditor& editor;
    Kind kind;
};

// ============================================================================
// ListBox Models
// ============================================================================
class OctaformEditor::QuickPresetModel final : public juce::ListBoxModel
{
public:
    explicit QuickPresetModel(OctaformEditor& owner) : editor(owner) {}
    int getNumRows() override { return static_cast<int>(editor.quickFilteredIndices.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= static_cast<int>(editor.quickFilteredIndices.size()))
            return;
        const auto& c = editor.colors;
        const int gIdx = editor.quickFilteredIndices[static_cast<std::size_t>(row)];
        const auto& p = presetAt(gIdx);
        const bool isCurrent = (gIdx == editor.activeGlobalPresetIndex());
        if (selected || isCurrent)
        {
            g.setColour(isCurrent ? c.accentSoft : c.elevated);
            g.fillRect(0, 0, w, h);
        }
        g.setColour(c.accent);
        g.setFont(makeMono(10.5f, juce::Font::bold));
        const juce::String badge = p.type == PresetType::drum ? "KIT"
                                 : p.type == PresetType::sub808 ? "808"
                                 : juce::String(p.program).paddedLeft('0', 3);
        g.drawText(badge, 8, 0, 38, h, juce::Justification::centredLeft);

        g.setColour(isCurrent ? c.accent : c.ink);
        g.setFont(makeFont(12.0f, isCurrent ? juce::Font::bold : juce::Font::plain));
        g.drawText(p.name, 50, 0, std::max(10, w - 200), h, juce::Justification::centredLeft, true);

        g.setColour(c.textMuted);
        g.setFont(makeMono(10.5f));
        g.drawText(p.familyName, std::max(50, w - 145), 0, 137, h, juce::Justification::centredRight, true);
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        if (row >= 0 && row < static_cast<int>(editor.quickFilteredIndices.size()))
            editor.loadPresetByGlobalIndex(editor.quickFilteredIndices[static_cast<std::size_t>(row)], true);
    }

private:
    OctaformEditor& editor;
};

class OctaformEditor::GmTableModel final : public juce::ListBoxModel
{
public:
    explicit GmTableModel(OctaformEditor& owner) : editor(owner) {}
    int getNumRows() override { return static_cast<int>(editor.gmFilteredPrograms.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= static_cast<int>(editor.gmFilteredPrograms.size()))
            return;
        const auto& c = editor.colors;
        const int progNum = editor.gmFilteredPrograms[static_cast<std::size_t>(row)];
        const auto& info = gmProgram(progNum);
        const bool active = (progNum == editor.gmSelectedProgram);
        if (selected || active)
        {
            g.setColour(active ? c.accentSoft : c.elevated);
            g.fillRect(0, 0, w, h);
        }
        g.setColour(c.accent);
        g.setFont(makeMono(10.5f, juce::Font::bold));
        g.drawText(juce::String(info.program).paddedLeft('0', 3), 8, 0, 38, h, juce::Justification::centredLeft);

        g.setColour(active ? c.accent : c.ink);
        g.setFont(makeFont(12.0f, active ? juce::Font::bold : juce::Font::plain));
        g.drawText(info.name, 48, 0, std::max(10, w - 210), h, juce::Justification::centredLeft, true);

        g.setColour(c.textSec);
        g.setFont(makeMono(10.5f));
        g.drawText(synthModelName(info.model), std::max(48, w - 156), 0, 148, h, juce::Justification::centredRight, true);
    }

    void selectedRowsChanged(int lastRow) override
    {
        if (lastRow >= 0 && lastRow < static_cast<int>(editor.gmFilteredPrograms.size()))
        {
            editor.gmSelectedProgram = editor.gmFilteredPrograms[static_cast<std::size_t>(lastRow)];
            editor.syncGmInspector();
        }
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override
    {
        if (row >= 0 && row < static_cast<int>(editor.gmFilteredPrograms.size()))
        {
            const int progNum = editor.gmFilteredPrograms[static_cast<std::size_t>(row)];
            editor.loadPresetByGlobalIndex(presetIndexForMelodic(progNum), true);
            editor.setView(View::workstation);
        }
    }

private:
    OctaformEditor& editor;
};

class OctaformEditor::Map47Model final : public juce::ListBoxModel
{
public:
    explicit Map47Model(OctaformEditor& owner) : editor(owner) {}
    int getNumRows() override { return static_cast<int>(editor.map47FilteredNotes.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= static_cast<int>(editor.map47FilteredNotes.size()))
            return;
        const auto& c = editor.colors;
        const int note = editor.map47FilteredNotes[static_cast<std::size_t>(row)];
        const auto* key = findDrumKey(note);
        if (!key)
            return;
        if (selected)
        {
            g.setColour(c.elevated);
            g.fillRect(0, 0, w, h);
        }
        g.setColour(c.accent);
        g.setFont(makeMono(10.5f, juce::Font::bold));
        g.drawText(juce::String(key->note), 8, 0, 32, h, juce::Justification::centredLeft);

        g.setColour(c.ink);
        g.setFont(makeFont(12.0f, juce::Font::bold));
        g.drawText(key->name, 44, 0, 170, h, juce::Justification::centredLeft, true);

        g.setColour(c.textSec);
        g.setFont(makeMono(10.5f));
        g.drawText(categoryLabel(key->category), 220, 0, 86, h, juce::Justification::centredLeft);

        const bool hasChoke = key->chokeGroup != ChokeGroup::none;
        g.setColour(hasChoke ? c.audio : c.textMuted);
        g.drawText(chokeBadge(key->chokeGroup), 310, 0, 84, h, juce::Justification::centredLeft);

        g.setColour(c.textMuted);
        g.setFont(makeFont(11.0f));
        g.drawText(key->description, 400, 0, std::max(10, w - 410), h, juce::Justification::centredLeft, true);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override
    {
        if (row < 0 || row >= static_cast<int>(editor.map47FilteredNotes.size()))
            return;
        const int note = editor.map47FilteredNotes[static_cast<std::size_t>(row)];
        if (editor.model.mode != PresetType::drum)
            editor.loadPresetByGlobalIndex(presetIndexForDrumKit(editor.model.kitIndex), true);
        editor.previewNoteOn(note, 112, 220.0);
    }

private:
    OctaformEditor& editor;
};

// ============================================================================
// OctaformEditor
// ============================================================================
OctaformEditor::OctaformEditor(std::shared_ptr<const Patch> patch, double sampleRate)
    : look(std::make_unique<Look>()),
      published(patch ? std::move(patch) : compile(defaultPatch())),
      model(*published),
      rate(sampleRate > 0.0 ? sampleRate : 48000.0)
{
    setOpaque(true);
    setWantsKeyboardFocus(true);
    setLookAndFeel(look.get());

    // Precompute Hann window for spectrum FFT
    for (int i = 0; i < scopeSamples; ++i)
    {
        const float phase = static_cast<float>(i) / static_cast<float>(scopeSamples - 1);
        hannWindow[static_cast<std::size_t>(i)] = 0.5f * (1.0f - std::cos(std::numbers::pi_v<float> * 2.0f * phase));
    }

    // Seed default sequencer patterns
    drumSteps = drumPatterns[0].steps;
    drumSeqBpm = drumPatterns[0].defaultBpm;
    drumSeqSwing = drumPatterns[0].defaultSwing;
    subSteps = sub808Patterns[0].steps;
    subSeqBpm = sub808Patterns[0].defaultBpm;

    // Top bar
    constexpr std::array<const char*, 5> navNames {
        "Workstation", "GM1 Bank (128)", "Drums & Percussion", "808 Sub Lab", "Architecture & Spec"
    };
    for (int i = 0; i < 5; ++i)
    {
        auto& b = navButtons[static_cast<std::size_t>(i)];
        b.setButtonText(navNames[static_cast<std::size_t>(i)]);
        b.setComponentID("nav");
        b.onClick = [this, i] { setView(static_cast<View>(i)); };
        addAndMakeVisible(b);
    }
    styleLabel(activePresetPill, "Acoustic Grand Piano", 11.5f, colors.textSec, juce::Font::plain,
               juce::Justification::centredLeft, false);
    addAndMakeVisible(activePresetPill);
    styleLabel(perfLabel, "CPU -- · RAM -- · 0v", 10.5f, colors.textSec, juce::Font::plain,
               juce::Justification::centred, true);
    perfLabel.setTooltip("Audio CPU is the share of the audio buffer deadline used by Musika. RAM is the Musika process working set. Voice count shows active OCTAFORM voices.");
    addAndMakeVisible(perfLabel);
    panicButton.setComponentID("ghost");
    panicButton.onClick = [this] { triggerPanic(); };
    addAndMakeVisible(panicButton);

    // ------------------------------------------------------------------------
    // View 1: Workstation
    // ------------------------------------------------------------------------
    addChildComponent(wsView);
    styleLabel(wsProgTag, "", 10.5f, colors.accent, juce::Font::bold, juce::Justification::centredLeft, true);
    styleLabel(wsPresetTitle, "", 17.0f, colors.ink, juce::Font::bold, juce::Justification::centredLeft, false);
    wsView.addAndMakeVisible(wsProgTag);
    wsView.addAndMakeVisible(wsPresetTitle);

    wsPrevBtn.onClick = [this]
    {
        const int idx = (activeGlobalPresetIndex() + totalPresetCount - 1) % totalPresetCount;
        loadPresetByGlobalIndex(idx, true);
    };
    wsNextBtn.onClick = [this]
    {
        const int idx = (activeGlobalPresetIndex() + 1) % totalPresetCount;
        loadPresetByGlobalIndex(idx, true);
    };
    wsView.addAndMakeVisible(wsPrevBtn);
    wsView.addAndMakeVisible(wsNextBtn);

    for (const auto& p : allPresets())
    {
        const juce::String prefix = p.type == PresetType::drum ? "[KIT] "
                                  : p.type == PresetType::sub808 ? "[808] "
                                  : (juce::String(p.program).paddedLeft('0', 3) + " · ");
        wsPresetBox.addItem(prefix + p.name, p.globalIndex + 1);
    }
    wsPresetBox.onChange = [this]
    {
        if (wsPresetBox.getSelectedId() > 0)
            loadPresetByGlobalIndex(wsPresetBox.getSelectedId() - 1, true);
    };
    wsView.addAndMakeVisible(wsPresetBox);

    wsDemoBtn.setComponentID("primary");
    wsDemoBtn.onClick = [this] { playDemoPhrase(); };
    wsView.addAndMakeVisible(wsDemoBtn);

    wsSustainBtn.setComponentID("blue");
    wsSustainBtn.onClick = [this]
    {
        beginGesture();
        model.sustainPedal = !model.sustainPedal;
        wsSustainBtn.setToggleState(model.sustainPedal, juce::dontSendNotification);
        wsSustainBtn.setButtonText(model.sustainPedal ? "Sustain: ON" : "Sustain: OFF");
        finishGesture();
    };
    wsView.addAndMakeVisible(wsSustainBtn);

    styleLabel(wsVelLabel, "mf 96", 11.0f, colors.audio, juce::Font::bold, juce::Justification::centredRight, true);
    wsVelSlider.setRange(1.0, 127.0, 1.0);
    wsVelSlider.setValue(previewVelocity, juce::dontSendNotification);
    wsVelSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    wsVelSlider.setColour(juce::Slider::trackColourId, colors.audio);
    wsVelSlider.onValueChange = [this]
    {
        previewVelocity = juce::roundToInt(wsVelSlider.getValue());
        const char* dyn = previewVelocity < 65 ? "pp " : (previewVelocity < 105 ? "mf " : "ff ");
        wsVelLabel.setText(juce::String(dyn) + juce::String(previewVelocity), juce::dontSendNotification);
    };
    wsView.addAndMakeVisible(wsVelLabel);
    wsView.addAndMakeVisible(wsVelSlider);

    constexpr std::array<const char*, 4> vizNames { "Waveform", "Spectrum", "Stereo", "Vector" };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = vizButtons[static_cast<std::size_t>(i)];
        b.setButtonText(vizNames[static_cast<std::size_t>(i)]);
        b.setComponentID("pill");
        b.onClick = [this, i] { setVizMode(static_cast<VizMode>(i)); };
        wsView.addAndMakeVisible(b);
    }

    wsCutoutToggle.onClick = [this]
    {
        model.cutout.enabled = wsCutoutToggle.getToggleState();
        emitPatch(true);
        if (wsScope)
            wsScope->repaint();
    };
    wsView.addAndMakeVisible(wsCutoutToggle);

    wsScope = std::make_unique<ScopeCanvas>(*this, false);
    wsView.addAndMakeVisible(*wsScope);

    // 8 context-aware macro faders (0.0..1.0 displayed as 0%..100%)
    for (int i = 0; i < macroCount; ++i)
    {
        auto& s = macroSliders[static_cast<std::size_t>(i)];
        auto& l = macroLabels[static_cast<std::size_t>(i)];
        auto& v = macroValues[static_cast<std::size_t>(i)];
        s.setSliderStyle(juce::Slider::LinearVertical);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRange(0.0, 1.0, 0.01);
        s.setColour(juce::Slider::trackColourId, (i % 2 == 0) ? colors.accent : colors.audio);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, i]
        {
            model.macros[static_cast<std::size_t>(i)] = static_cast<float>(macroSliders[static_cast<std::size_t>(i)].getValue());
            macroValues[static_cast<std::size_t>(i)].setText(
                juce::String(juce::roundToInt(model.macros[static_cast<std::size_t>(i)] * 100.0f)) + "%",
                juce::dontSendNotification);
            emitPatch(false);
        };
        styleLabel(l, "Macro " + juce::String(i + 1), 10.5f, colors.textSec, juce::Font::plain, juce::Justification::centred);
        styleLabel(v, "50%", 10.0f, colors.audio, juce::Font::bold, juce::Justification::centred, true);
        wsView.addAndMakeVisible(s);
        wsView.addAndMakeVisible(l);
        wsView.addAndMakeVisible(v);
    }

    constexpr std::array<const char*, 3> wsSubNames { "AHDSR Envelopes", "Master FX Rack", "Quick Preset Browser (148)" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = wsSubButtons[static_cast<std::size_t>(i)];
        b.setButtonText(wsSubNames[static_cast<std::size_t>(i)]);
        b.setComponentID("nav");
        b.onClick = [this, i] { setWorkstationSubTab(i); };
        wsView.addAndMakeVisible(b);
    }

    // Sub-tab 0: Dual AHDSR Envelopes
    wsView.addChildComponent(wsEnvPane);
    volEnvCanvas = std::make_unique<EnvelopeCanvas>(*this, false);
    fltEnvCanvas = std::make_unique<EnvelopeCanvas>(*this, true);
    wsEnvPane.addAndMakeVisible(*volEnvCanvas);
    wsEnvPane.addAndMakeVisible(*fltEnvCanvas);

    constexpr std::array<const char*, 5> envNames { "Attack", "Hold", "Decay", "Sustain", "Release" };
    constexpr std::array<double, 5> envMins { 0.002, 0.0, 0.03, 0.0, 0.03 };
    constexpr std::array<double, 5> envMaxs { 1.0,   0.5, 2.0,  1.0, 2.5  };
    for (int i = 0; i < 5; ++i)
    {
        auto setupEnv = [&](std::array<juce::Slider, 5>& sls, std::array<juce::Label, 5>& lbs,
                            std::array<juce::Label, 5>& vals, bool isFlt)
        {
            auto& s = sls[static_cast<std::size_t>(i)];
            s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            const double minVal = (!isFlt && i == 3) ? 0.05 : envMins[static_cast<std::size_t>(i)];
            s.setRange(minVal, envMaxs[static_cast<std::size_t>(i)], 0.001);
            s.setColour(juce::Slider::trackColourId, isFlt ? colors.audio : colors.accent);
            s.onDragStart = [this] { beginGesture(); };
            s.onDragEnd = [this] { finishGesture(); };
            s.onValueChange = [this, i, isFlt, &s, &vals]
            {
                auto& env = isFlt ? model.fltEnv : model.volEnv;
                const float v = static_cast<float>(s.getValue());
                switch (i)
                {
                    case 0: env.attackSec = v; break;
                    case 1: env.holdSec = v; break;
                    case 2: env.decaySec = v; break;
                    case 3: env.sustain = v; break;
                    case 4: env.releaseSec = v; break;
                }
                vals[static_cast<std::size_t>(i)].setText(
                    i == 3 ? (juce::String(juce::roundToInt(v * 100.0f)) + "%") : formatEnvTime(v),
                    juce::dontSendNotification);
                if (isFlt && fltEnvCanvas) fltEnvCanvas->repaint();
                if (!isFlt && volEnvCanvas) volEnvCanvas->repaint();
                emitPatch(false);
            };
            styleLabel(lbs[static_cast<std::size_t>(i)], envNames[static_cast<std::size_t>(i)], 11.0f, colors.textSec);
            styleLabel(vals[static_cast<std::size_t>(i)], "", 10.5f, isFlt ? colors.audio : colors.accent,
                       juce::Font::plain, juce::Justification::centredRight, true);
            wsEnvPane.addAndMakeVisible(s);
            wsEnvPane.addAndMakeVisible(lbs[static_cast<std::size_t>(i)]);
            wsEnvPane.addAndMakeVisible(vals[static_cast<std::size_t>(i)]);
        };
        setupEnv(volEnvSliders, volEnvLabels, volEnvVals, false);
        setupEnv(fltEnvSliders, fltEnvLabels, fltEnvVals, true);
    }

    // Sub-tab 1: Master FX Rack
    wsView.addChildComponent(wsFxPane);
    auto bindFxToggle = [this](juce::ToggleButton& tb, bool FxParams::*member)
    {
        tb.onClick = [this, &tb, member]
        {
            model.fx.*member = tb.getToggleState();
            emitPatch(true);
        };
        wsFxPane.addAndMakeVisible(tb);
    };
    bindFxToggle(fxSatToggle, &FxParams::satEnabled);
    bindFxToggle(fxChorusToggle, &FxParams::chorusEnabled);
    bindFxToggle(fxDelayToggle, &FxParams::delayEnabled);
    bindFxToggle(fxReverbToggle, &FxParams::reverbEnabled);
    bindFxToggle(fxLimiterToggle, &FxParams::limiterEnabled);

    auto bindFxSlider = [this](int idx, juce::Slider& s, const char* lbl, double lo, double hi, double step,
                               std::function<void(float)> apply, std::function<juce::String(float)> fmt)
    {
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRange(lo, hi, step);
        s.setColour(juce::Slider::trackColourId, (idx % 2 == 0) ? colors.accent : colors.audio);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, idx, &s, apply, fmt]
        {
            const float v = static_cast<float>(s.getValue());
            apply(v);
            fxVals[static_cast<std::size_t>(idx)].setText(fmt(v), juce::dontSendNotification);
            emitPatch(false);
        };
        styleLabel(fxLabels[static_cast<std::size_t>(idx)], lbl, 11.0f, colors.textSec);
        styleLabel(fxVals[static_cast<std::size_t>(idx)], "", 10.5f, colors.audio,
                   juce::Font::plain, juce::Justification::centredRight, true);
        wsFxPane.addAndMakeVisible(s);
        wsFxPane.addAndMakeVisible(fxLabels[static_cast<std::size_t>(idx)]);
        wsFxPane.addAndMakeVisible(fxVals[static_cast<std::size_t>(idx)]);
    };
    auto pctFmt = [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; };
    auto hzFmt = [](float v) { return v >= 1000.0f ? (juce::String(v / 1000.0f, 1) + " kHz") : (juce::String(juce::roundToInt(v)) + " Hz"); };
    bindFxSlider(0, fxSatDrive,      "Sat Drive",     0.0, 1.0, 0.01,      [this](float v) { model.fx.satDrive = v; }, pctFmt);
    bindFxSlider(1, fxSatTone,       "Sat Tone",   1500.0, 18000.0, 50.0,  [this](float v) { model.fx.satToneHz = v; }, hzFmt);
    bindFxSlider(2, fxChorusRate,    "Chorus Rate",   0.1, 4.0, 0.05,      [this](float v) { model.fx.chorusRateHz = v; }, [](float v) { return juce::String(v, 2) + " Hz"; });
    bindFxSlider(3, fxChorusMix,     "Chorus Mix",    0.0, 0.8, 0.01,      [this](float v) { model.fx.chorusMix = v; }, pctFmt);
    bindFxSlider(4, fxDelayTime,     "Echo Time",    0.06, 0.75, 0.01,     [this](float v) { model.fx.delayTimeSec = v; }, [](float v) { return formatEnvTime(v); });
    bindFxSlider(5, fxDelayFeedback, "Feedback",      0.0, 0.75, 0.01,     [this](float v) { model.fx.delayFeedback = v; }, pctFmt);
    bindFxSlider(6, fxDelayMix,      "Echo Mix",      0.0, 0.6, 0.01,      [this](float v) { model.fx.delayMix = v; }, pctFmt);
    bindFxSlider(7, fxReverbMix,     "Hall Mix",      0.0, 0.8, 0.01,      [this](float v) { model.fx.reverbMix = v; }, pctFmt);
    bindFxSlider(8, fxLimiterThresh, "Ceiling",     -24.0, 0.0, 0.2,       [this](float v) { model.fx.limiterThresholdDb = v; }, [](float v) { return juce::String(v, 1) + " dB"; });
    bindFxSlider(9, fxMasterGain,    "Master Vol",    0.0, 1.0, 0.01,      [this](float v) { model.fx.masterGain = v; }, pctFmt);

    // Sub-tab 2: Quick Preset Browser (148)
    wsView.addChildComponent(wsQuickPane);
    constexpr std::array<const char*, 4> qNames { "All (148)", "Melodic (128)", "Drums (8)", "808 (12)" };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = quickFilterBtns[static_cast<std::size_t>(i)];
        b.setButtonText(qNames[static_cast<std::size_t>(i)]);
        b.setComponentID("pill");
        b.onClick = [this, i] { quickFilter = i; rebuildQuickList(); };
        wsQuickPane.addAndMakeVisible(b);
    }
    quickSearch.setTextToShowWhenEmpty("Search 148 presets...", colors.textMuted);
    quickSearch.onTextChange = [this] { rebuildQuickList(); };
    wsQuickPane.addAndMakeVisible(quickSearch);
    quickModel = std::make_unique<QuickPresetModel>(*this);
    quickList.setModel(quickModel.get());
    quickList.setRowHeight(22);
    wsQuickPane.addAndMakeVisible(quickList);
    quickAuditionBtn.onClick = [this]
    {
        const int r = quickList.getSelectedRow();
        if (r >= 0 && r < static_cast<int>(quickFilteredIndices.size()))
        {
            loadPresetByGlobalIndex(quickFilteredIndices[static_cast<std::size_t>(r)], true);
            playDemoPhrase();
        }
    };
    quickLoadBtn.setComponentID("primary");
    quickLoadBtn.onClick = [this]
    {
        const int r = quickList.getSelectedRow();
        if (r >= 0 && r < static_cast<int>(quickFilteredIndices.size()))
            loadPresetByGlobalIndex(quickFilteredIndices[static_cast<std::size_t>(r)], true);
    };
    wsQuickPane.addAndMakeVisible(quickAuditionBtn);
    wsQuickPane.addAndMakeVisible(quickLoadBtn);

    // Keyboard bar
    octDownBtn.onClick = [this] { stepOctave(-1); };
    octUpBtn.onClick = [this] { stepOctave(1); };
    styleLabel(wsOctaveLabel, "Oct 3", 11.0f, colors.textSec, juce::Font::bold, juce::Justification::centred, true);
    styleLabel(wsMidiReadout, "QWERTY Z-M / Q-U · Space Sustain", 10.5f, colors.textMuted, juce::Font::plain,
               juce::Justification::centredRight, true);
    wsView.addAndMakeVisible(octDownBtn);
    wsView.addAndMakeVisible(octUpBtn);
    wsView.addAndMakeVisible(wsOctaveLabel);
    wsView.addAndMakeVisible(wsMidiReadout);
    keyboard = std::make_unique<KeyboardStrip>(*this);
    wsView.addAndMakeVisible(*keyboard);

    // ------------------------------------------------------------------------
    // View 2: GM1 Bank (128)
    // ------------------------------------------------------------------------
    addChildComponent(gmView);
    gmSearch.setTextToShowWhenEmpty("Filter GM1 programs...", colors.textMuted);
    gmSearch.onTextChange = [this] { rebuildGmList(); };
    gmView.addAndMakeVisible(gmSearch);

    gmFamilyBtns[0].setButtonText("All Families (128)");
    gmFamilyBtns[0].setComponentID("pill");
    gmFamilyBtns[0].onClick = [this] { gmSelectedFamily = -1; rebuildGmList(); };
    gmView.addAndMakeVisible(gmFamilyBtns[0]);
    for (int f = 0; f < gmFamilyCount; ++f)
    {
        auto& b = gmFamilyBtns[static_cast<std::size_t>(f + 1)];
        b.setButtonText(gmFamily(f).name);
        b.setComponentID("pill");
        b.onClick = [this, f] { gmSelectedFamily = f; rebuildGmList(); };
        gmView.addAndMakeVisible(b);
    }
    gmModel = std::make_unique<GmTableModel>(*this);
    gmList.setModel(gmModel.get());
    gmList.setRowHeight(24);
    gmView.addAndMakeVisible(gmList);

    styleLabel(gmInsProg, "PROG 001", 10.5f, colors.accent, juce::Font::bold, juce::Justification::centredLeft, true);
    styleLabel(gmInsName, "", 16.0f, colors.ink, juce::Font::bold);
    styleLabel(gmInsModel, "", 12.0f, colors.audio, juce::Font::bold);
    styleLabel(gmInsExc, "", 11.5f, colors.textSec);
    styleLabel(gmInsRes, "", 11.5f, colors.textSec);
    styleLabel(gmInsHarm, "", 11.5f, colors.textSec);
    styleLabel(gmInsMacros, "", 11.0f, colors.accent, juce::Font::plain, juce::Justification::topLeft, true);
    gmInsExc.setMinimumHorizontalScale(0.9f);
    gmInsRes.setMinimumHorizontalScale(0.9f);
    gmInsHarm.setMinimumHorizontalScale(0.9f);
    for (auto* lbl : { &gmInsProg, &gmInsName, &gmInsModel, &gmInsExc, &gmInsRes, &gmInsHarm, &gmInsMacros })
        gmView.addAndMakeVisible(*lbl);

    gmAuditionBtn.onClick = [this]
    {
        loadPresetByGlobalIndex(presetIndexForMelodic(gmSelectedProgram), true);
        previewNoteOn(60, 104, 650.0);
    };
    gmPhraseBtn.onClick = [this]
    {
        loadPresetByGlobalIndex(presetIndexForMelodic(gmSelectedProgram), true);
        playDemoPhrase();
    };
    gmLoadBtn.setComponentID("primary");
    gmLoadBtn.onClick = [this]
    {
        loadPresetByGlobalIndex(presetIndexForMelodic(gmSelectedProgram), true);
        setView(View::workstation);
    };
    gmView.addAndMakeVisible(gmAuditionBtn);
    gmView.addAndMakeVisible(gmPhraseBtn);
    gmView.addAndMakeVisible(gmLoadBtn);

    // ------------------------------------------------------------------------
    // View 3: Drums & Percussion
    // ------------------------------------------------------------------------
    addChildComponent(drumsView);
    for (int k = 0; k < drumKitCount; ++k)
    {
        auto& b = drumKitBtns[static_cast<std::size_t>(k)];
        b.setButtonText(drumKit(k).name);
        b.setComponentID("pill");
        b.onClick = [this, k]
        {
            loadPresetByGlobalIndex(presetIndexForDrumKit(k), true);
            syncDrumControls();
        };
        drumsView.addAndMakeVisible(b);
    }

    auto setupDrumSlider = [this](juce::Slider& s, juce::Label& l, juce::Label& v, const char* txt,
                                  double lo, double hi, float DrumBusParams::*member)
    {
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRange(lo, hi, 0.01);
        s.setColour(juce::Slider::trackColourId, colors.audio);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, &s, &v, member]
        {
            model.drum.*member = static_cast<float>(s.getValue());
            v.setText(juce::String(juce::roundToInt(model.drum.*member * 100.0f)) + "%", juce::dontSendNotification);
            emitPatch(false);
        };
        styleLabel(l, txt, 11.0f, colors.textSec);
        styleLabel(v, "", 10.5f, colors.audio, juce::Font::bold, juce::Justification::centredRight, true);
        drumsView.addAndMakeVisible(s);
        drumsView.addAndMakeVisible(l);
        drumsView.addAndMakeVisible(v);
    };
    setupDrumSlider(drumRoomSlider, drumRoomLabel, drumRoomVal, "Room Reverb", 0.0, 0.8, &DrumBusParams::roomMix);
    setupDrumSlider(drumWidthSlider, drumWidthLabel, drumWidthVal, "OH Width", 0.0, 1.0, &DrumBusParams::overheadWidth);
    setupDrumSlider(drumGlueSlider, drumGlueLabel, drumGlueVal, "Tape Glue", 0.0, 1.0, &DrumBusParams::tapeGlue);

    drumGrooveBtn.setComponentID("primary");
    drumGrooveBtn.onClick = [this] { playDrumGroove(); };
    drumsView.addAndMakeVisible(drumGrooveBtn);

    drumsSubBtns[0].setButtonText("Core 12 Pads + 6-Lane 16-Step Sequencer");
    drumsSubBtns[1].setButtonText("Complete 47-Key GM1 Percussion Map (35-81)");
    for (int i = 0; i < 2; ++i)
    {
        drumsSubBtns[static_cast<std::size_t>(i)].setComponentID("nav");
        drumsSubBtns[static_cast<std::size_t>(i)].onClick = [this, i] { setDrumsSubTab(i); };
        drumsView.addAndMakeVisible(drumsSubBtns[static_cast<std::size_t>(i)]);
    }

    drumsView.addChildComponent(drumsCorePane);
    for (int i = 0; i < drumCorePadCount; ++i)
    {
        const auto& pad = coreDrumPads[static_cast<std::size_t>(i)];
        auto& b = drumPadBtns[static_cast<std::size_t>(i)];
        b.setButtonText(juce::String(pad.name) + "\n" + juce::String(pad.note) + " · " + pad.sublabel);
        b.setComponentID("pad");
        b.onClick = [this, note = pad.note]
        {
            if (model.mode != PresetType::drum)
                loadPresetByGlobalIndex(presetIndexForDrumKit(model.kitIndex), true);
            previewNoteOn(note, 118, 220.0);
        };
        drumsCorePane.addAndMakeVisible(b);
    }

    drumGrid = std::make_unique<DrumGridCanvas>(*this);
    drumsCorePane.addAndMakeVisible(*drumGrid);

    drumPlayBtn.setComponentID("blue");
    drumPlayBtn.onClick = [this]
    {
        if (drumSeqPlaying)
        {
            drumSeqPlaying = false;
            drumSeqStep = -1;
            drumPlayBtn.setToggleState(false, juce::dontSendNotification);
            drumPlayBtn.setButtonText("Play");
        }
        else
        {
            if (model.mode != PresetType::drum)
                loadPresetByGlobalIndex(presetIndexForDrumKit(model.kitIndex), true);
            drumSeqPlaying = true;
            drumSeqStep = -1;
            drumSeqNextMs = juce::Time::getMillisecondCounterHiRes();
            drumPlayBtn.setToggleState(true, juce::dontSendNotification);
            drumPlayBtn.setButtonText("Stop");
        }
        if (drumGrid)
            drumGrid->repaint();
    };
    drumClearBtn.onClick = [this]
    {
        for (auto& lane : drumSteps)
            lane.fill(0);
        if (drumGrid)
            drumGrid->repaint();
    };
    drumSendBtn.setComponentID("primary");
    drumSendBtn.onClick = [this] { sendDrumPatternToHost(); };
    drumsCorePane.addAndMakeVisible(drumPlayBtn);
    drumsCorePane.addAndMakeVisible(drumClearBtn);
    drumsCorePane.addAndMakeVisible(drumSendBtn);

    drumBpmSlider.setRange(60.0, 200.0, 1.0);
    drumBpmSlider.setValue(drumSeqBpm, juce::dontSendNotification);
    drumBpmSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    drumBpmSlider.setColour(juce::Slider::trackColourId, colors.accent);
    drumBpmSlider.onValueChange = [this]
    {
        drumSeqBpm = drumBpmSlider.getValue();
        drumBpmLabel.setText("BPM " + juce::String(juce::roundToInt(drumSeqBpm)), juce::dontSendNotification);
    };
    styleLabel(drumBpmLabel, "BPM 110", 11.0f, colors.accent, juce::Font::bold, juce::Justification::centredLeft, true);

    drumSwingSlider.setRange(0.0, 0.60, 0.01);
    drumSwingSlider.setValue(drumSeqSwing, juce::dontSendNotification);
    drumSwingSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    drumSwingSlider.setColour(juce::Slider::trackColourId, colors.audio);
    drumSwingSlider.onValueChange = [this]
    {
        drumSeqSwing = static_cast<float>(drumSwingSlider.getValue());
        drumSwingLabel.setText("Swing " + juce::String(juce::roundToInt(drumSeqSwing * 100.0f)) + "%", juce::dontSendNotification);
    };
    styleLabel(drumSwingLabel, "Swing 12%", 11.0f, colors.audio, juce::Font::bold, juce::Justification::centredLeft, true);
    drumsCorePane.addAndMakeVisible(drumBpmSlider);
    drumsCorePane.addAndMakeVisible(drumBpmLabel);
    drumsCorePane.addAndMakeVisible(drumSwingSlider);
    drumsCorePane.addAndMakeVisible(drumSwingLabel);

    for (int p = 0; p < drumPatternCount; ++p)
    {
        auto& b = drumPatternBtns[static_cast<std::size_t>(p)];
        b.setButtonText(drumPatterns[static_cast<std::size_t>(p)].name);
        b.setComponentID("pill");
        b.onClick = [this, p] { loadDrumPatternPreset(p); };
        drumsCorePane.addAndMakeVisible(b);
    }

    // Drums sub-tab 1: 47-Key Map
    drumsView.addChildComponent(drumsMapPane);
    constexpr std::array<const char*, 6> catNames { "All (47)", "Kick/Snare", "Cymbals", "Toms", "Latin", "Aux" };
    for (int c = 0; c < 6; ++c)
    {
        auto& b = map47CatBtns[static_cast<std::size_t>(c)];
        b.setButtonText(catNames[static_cast<std::size_t>(c)]);
        b.setComponentID("pill");
        b.onClick = [this, c] { map47Category = c - 1; rebuildMap47List(); };
        drumsMapPane.addAndMakeVisible(b);
    }
    styleLabel(map47ChokeReadout, "Active Choke: None", 11.0f, colors.audio, juce::Font::bold, juce::Justification::centredRight, true);
    drumsMapPane.addAndMakeVisible(map47ChokeReadout);
    map47Model = std::make_unique<Map47Model>(*this);
    map47List.setModel(map47Model.get());
    map47List.setRowHeight(24);
    drumsMapPane.addAndMakeVisible(map47List);

    // ------------------------------------------------------------------------
    // View 4: 808 Sub Lab
    // ------------------------------------------------------------------------
    addChildComponent(subView);
    for (int i = 0; i < sub808PresetCount; ++i)
    {
        auto& b = subPresetBtns[static_cast<std::size_t>(i)];
        b.setButtonText(sub808Preset(i).name);
        b.setComponentID("pill");
        b.onClick = [this, i]
        {
            loadPresetByGlobalIndex(presetIndexForSub808(i), true);
            syncSub808Controls();
        };
        subView.addAndMakeVisible(b);
    }

    subScope = std::make_unique<ScopeCanvas>(*this, true);
    subView.addAndMakeVisible(*subScope);
    styleLabel(subHzReadout, "Fundamental: 43.7 Hz (F1)", 11.0f, colors.accent, juce::Font::bold, juce::Justification::centredRight, true);
    subView.addAndMakeVisible(subHzReadout);

    subMonoToggle.onClick = [this]
    {
        model.sub808.monoCut4ms = subMonoToggle.getToggleState();
        emitPatch(true);
    };
    subXoverToggle.setComponentID("blue");
    subXoverToggle.onClick = [this]
    {
        model.sub808.subSafeXover90Hz = subXoverToggle.getToggleState();
        emitPatch(true);
        if (subScope) subScope->repaint();
    };
    subView.addAndMakeVisible(subMonoToggle);
    subView.addAndMakeVisible(subXoverToggle);

    for (int m = 0; m < 5; ++m)
    {
        auto& b = subSatBtns[static_cast<std::size_t>(m)];
        const auto mode = static_cast<SatMode>(m);
        b.setButtonText(satModeName(mode));
        b.setComponentID("pill");
        b.onClick = [this, mode]
        {
            model.sub808.satMode = mode;
            syncSub808Controls();
            emitPatch(true);
        };
        subView.addAndMakeVisible(b);
    }

    auto bindSubSlider = [this](int idx, const char* lbl, double lo, double hi, double step,
                                std::function<void(float)> apply, std::function<juce::String(float)> fmt)
    {
        auto& s = subSculptSliders[static_cast<std::size_t>(idx)];
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRange(lo, hi, step);
        s.setColour(juce::Slider::trackColourId, (idx % 2 == 0) ? colors.accent : colors.audio);
        s.onDragStart = [this] { beginGesture(); };
        s.onDragEnd = [this] { finishGesture(); };
        s.onValueChange = [this, idx, &s, apply, fmt]
        {
            const float v = static_cast<float>(s.getValue());
            apply(v);
            subSculptVals[static_cast<std::size_t>(idx)].setText(fmt(v), juce::dontSendNotification);
            emitPatch(false);
        };
        styleLabel(subSculptLabels[static_cast<std::size_t>(idx)], lbl, 11.0f, colors.textSec);
        styleLabel(subSculptVals[static_cast<std::size_t>(idx)], "", 10.5f, colors.audio,
                   juce::Font::plain, juce::Justification::centredRight, true);
        subView.addAndMakeVisible(s);
        subView.addAndMakeVisible(subSculptLabels[static_cast<std::size_t>(idx)]);
        subView.addAndMakeVisible(subSculptVals[static_cast<std::size_t>(idx)]);
    };
    bindSubSlider(0, "Pitch Drop",  0.0, 36.0, 0.5,  [this](float v) { model.sub808.pitchDropSt = v; }, [](float v) { return juce::String(v, 1) + " st"; });
    bindSubSlider(1, "Punch Time",  8.0, 60.0, 1.0,  [this](float v) { model.sub808.punchMs = v; }, [](float v) { return juce::String(juce::roundToInt(v)) + " ms"; });
    bindSubSlider(2, "Click",       0.0, 1.0, 0.01,  [this](float v) { model.sub808.click = v; }, pctFmt);
    bindSubSlider(3, "Decay Tail",  0.3, 2.5, 0.02,  [this](float v) { model.sub808.decaySec = v; }, [](float v) { return juce::String(v, 2) + " s"; });
    bindSubSlider(4, "Drive",       0.0, 1.0, 0.01,  [this](float v) { model.sub808.drive = v; }, pctFmt);
    bindSubSlider(5, "Tone LPF",  240.0, 3200.0, 10.0, [this](float v) { model.sub808.toneHz = v; }, hzFmt);
    bindSubSlider(6, "Glide",      10.0, 180.0, 1.0, [this](float v) { model.sub808.glideMs = v; }, [](float v) { return juce::String(juce::roundToInt(v)) + " ms"; });
    bindSubSlider(7, "FM Grit",     0.0, 0.6, 0.01,  [this](float v) { model.sub808.fmGrit = v; }, pctFmt);

    // C1-C2 Sub Pads (MIDI 24..36)
    for (int i = 0; i < 13; ++i)
    {
        const int note = 24 + i;
        auto& b = subPadBtns[static_cast<std::size_t>(i)];
        b.setButtonText(formatMidiNote(note));
        b.setComponentID("pad");
        b.onClick = [this, note]
        {
            if (model.mode != PresetType::sub808)
                loadPresetByGlobalIndex(presetIndexForSub808(model.subIndex), true);
            last808HzSeen = Engine::midiToHz(static_cast<float>(note));
            previewNoteOn(note, 118, 420.0);
        };
        subView.addAndMakeVisible(b);
    }

    // 16-Step 808 Sequencer
    for (int s = 0; s < seqSteps; ++s)
    {
        auto& trig = subStepTrigBtns[static_cast<std::size_t>(s)];
        trig.setButtonText(juce::String(s + 1));
        trig.setComponentID("step");
        trig.onClick = [this, s]
        {
            auto& st = subSteps[static_cast<std::size_t>(s)];
            st.active = !st.active;
            subStepTrigBtns[static_cast<std::size_t>(s)].setToggleState(st.active, juce::dontSendNotification);
        };
        subView.addAndMakeVisible(trig);

        auto& nb = subStepNoteBoxes[static_cast<std::size_t>(s)];
        for (int n = 24; n <= 48; ++n)
            nb.addItem(formatMidiNote(n), n - 23);
        nb.onChange = [this, s]
        {
            const int id = subStepNoteBoxes[static_cast<std::size_t>(s)].getSelectedId();
            if (id > 0)
                subSteps[static_cast<std::size_t>(s)].midiNote = static_cast<std::uint8_t>(23 + id);
        };
        subView.addAndMakeVisible(nb);

        auto& sl = subStepSlideBtns[static_cast<std::size_t>(s)];
        sl.setButtonText("SL");
        sl.setComponentID("blue");
        sl.onClick = [this, s]
        {
            auto& st = subSteps[static_cast<std::size_t>(s)];
            st.slide = !st.slide;
            subStepSlideBtns[static_cast<std::size_t>(s)].setToggleState(st.slide, juce::dontSendNotification);
        };
        subView.addAndMakeVisible(sl);
    }

    subPlayBtn.setComponentID("blue");
    subPlayBtn.onClick = [this]
    {
        if (subSeqPlaying)
        {
            subSeqPlaying = false;
            subSeqStep = -1;
            subPlayBtn.setToggleState(false, juce::dontSendNotification);
            subPlayBtn.setButtonText("Play");
        }
        else
        {
            if (model.mode != PresetType::sub808)
                loadPresetByGlobalIndex(presetIndexForSub808(model.subIndex), true);
            subSeqPlaying = true;
            subSeqStep = -1;
            subSeqNextMs = juce::Time::getMillisecondCounterHiRes();
            subPlayBtn.setToggleState(true, juce::dontSendNotification);
            subPlayBtn.setButtonText("Stop");
        }
    };
    subBackingDrums = false;
    subBackingToggle.setToggleState(false, juce::dontSendNotification);
    subBackingToggle.setEnabled(false);
    subBackingToggle.setTooltip("Add a separate OCTAFORM Drum Kit channel for backing drums.");
    subBpmSlider.setRange(70.0, 190.0, 1.0);
    subBpmSlider.setValue(subSeqBpm, juce::dontSendNotification);
    subBpmSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    subBpmSlider.setColour(juce::Slider::trackColourId, colors.accent);
    subBpmSlider.onValueChange = [this]
    {
        subSeqBpm = subBpmSlider.getValue();
        subBpmLabel.setText("BPM " + juce::String(juce::roundToInt(subSeqBpm)), juce::dontSendNotification);
    };
    styleLabel(subBpmLabel, "BPM 140", 11.0f, colors.accent, juce::Font::bold, juce::Justification::centredLeft, true);
    subSendBtn.setComponentID("primary");
    subSendBtn.onClick = [this] { sendSub808PatternToHost(); };
    subView.addAndMakeVisible(subPlayBtn);
    subView.addAndMakeVisible(subBackingToggle);
    subView.addAndMakeVisible(subBpmSlider);
    subView.addAndMakeVisible(subBpmLabel);
    subView.addAndMakeVisible(subSendBtn);

    for (int p = 0; p < sub808PatternCount; ++p)
    {
        auto& b = subPatternBtns[static_cast<std::size_t>(p)];
        b.setButtonText(sub808Patterns[static_cast<std::size_t>(p)].name);
        b.setComponentID("pill");
        b.onClick = [this, p] { loadSub808PatternPreset(p); };
        subView.addAndMakeVisible(b);
    }

    // ------------------------------------------------------------------------
    // View 5: Architecture & Spec
    // ------------------------------------------------------------------------
    addChildComponent(specView);
    constexpr std::array<const char*, 4> spNames {
        "Engine Pipeline", "Acoustic Physics & 11 kHz Cutout", "MIDI Import Pipeline", "C++20 DSP Spec & Verification"
    };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = specSubBtns[static_cast<std::size_t>(i)];
        b.setButtonText(spNames[static_cast<std::size_t>(i)]);
        b.setComponentID("nav");
        b.onClick = [this, i] { setSpecSubTab(i); };
        specView.addAndMakeVisible(b);
    }
    specView.addChildComponent(specPipePane);
    specView.addChildComponent(specPhysPane);
    specView.addChildComponent(specMidiPane);
    specView.addChildComponent(specCppPane);

    specPipeDiagram = std::make_unique<DiagramCanvas>(*this, DiagramCanvas::Kind::pipeline);
    specCutoutDiagram = std::make_unique<DiagramCanvas>(*this, DiagramCanvas::Kind::cutout);
    specMidiDiagram = std::make_unique<DiagramCanvas>(*this, DiagramCanvas::Kind::midi);
    specPipePane.addAndMakeVisible(*specPipeDiagram);
    specPhysPane.addAndMakeVisible(*specCutoutDiagram);
    specMidiPane.addAndMakeVisible(*specMidiDiagram);

    specCodeBox.setMultiLine(true);
    specCodeBox.setReadOnly(true);
    specCodeBox.setFont(makeMono(11.0f));
    specCodeBox.setText(
        "// Clean-Room C++20 DSP Core (namespace musika::octaform)\n"
        "struct FletcherPianoModel { static constexpr int kPartials = 32; float stiffnessB, promptTauSec, afterTauSec; };\n"
        "struct ThiranWaveguide    { float beta, decaySec; /* dual-polarization <0.2 cent tuning */ };\n"
        "struct HelmholtzBowed     { /* 7-band wood-body modal bank: A0, B1-, B1+, Bridge Hill */ };\n"
        "struct BesselDrumVoice    { static constexpr float kModes[5] = {1.00f, 1.59f, 2.14f, 2.30f, 2.65f}; uint8_t chokeGroup; };\n"
        "struct Sub808Params       { float pitchDropSt, punchMs, decaySec, glideMs, fmGrit; bool monoCut4ms, subSafeXover90Hz; };\n"
        "struct Cutout11kParams    { bool enabled = true; float centerHz = 11000.0f, qFactor = 9.5f; };\n"
        "// Real-time contract: zero heap allocs & zero locks in Engine::render().\n",
        false);
    specCppPane.addAndMakeVisible(specCodeBox);

    constexpr std::array<const char*, 10> checklistItems {{
        "Fletcher 32-partial stiff-string Piano with Weinreich dual-decay & keybed thump",
        "Dual-polarization Thiran all-pass plucked waveguides (<0.2c accuracy)",
        "Helmholtz stick-slip bowed strings with 7-band wood-body modal bank",
        "All 128 GM1 melodic patches searchable by 16 families with physics inspector",
        "8 Drum Kits + 47-key Ch.10 percussion map with CH1-CH4 choke arbiter",
        "Bessel drum membranes (1.00, 1.59, 2.14, 2.30, 2.65) + 22-partial bronze cymbals",
        "Dedicated Stereo Drum Room + parallel analog tape glue bus",
        "12 Studio 808 Subs with 90 Hz sub-safe crossover & 4 ms mono cut",
        "Toggleable GM 11 kHz Cutout parity filter & 4-mode audio analyzer",
        "Zero external dependencies, zero Store feature, clean 5-view shell"
    }};
    for (int i = 0; i < 10; ++i)
    {
        auto& tb = specChecklist[static_cast<std::size_t>(i)];
        tb.setButtonText(checklistItems[static_cast<std::size_t>(i)]);
        tb.setToggleState(true, juce::dontSendNotification);
        specCppPane.addAndMakeVisible(tb);
    }

    // Initial sync & visibility
    refreshThemeColours();
    rebuildQuickList();
    rebuildGmList();
    rebuildMap47List();
    loadDrumPatternPreset(0);
    loadSub808PatternPreset(0);
    syncAllControlsFromModel();
    setView(View::workstation);
    setVizMode(VizMode::waveform);
    setWorkstationSubTab(0);
    setDrumsSubTab(0);
    setSpecSubTab(0);

    setSize(1180, 820);
    startTimerHz(30);
}

OctaformEditor::~OctaformEditor()
{
    stopTimer();
    stopAllPlayback();
    releaseKeys();
    quickList.setModel(nullptr);
    gmList.setModel(nullptr);
    map47List.setModel(nullptr);
    setLookAndFeel(nullptr);
}

void OctaformEditor::applyTheme(const WorkspaceTheme& theme)
{
    colors = theme.pluginColours();
    cornerRadius = theme.cornerRadius();
    refreshThemeColours();
    sendLookAndFeelChange();
    repaint();
    if (wsScope) wsScope->repaint();
    if (subScope) subScope->repaint();
    if (volEnvCanvas) volEnvCanvas->repaint();
    if (fltEnvCanvas) fltEnvCanvas->repaint();
    if (keyboard) keyboard->repaint();
    if (drumGrid) drumGrid->repaint();
    if (specPipeDiagram) specPipeDiagram->repaint();
    if (specCutoutDiagram) specCutoutDiagram->repaint();
    if (specMidiDiagram) specMidiDiagram->repaint();
    quickList.repaint();
    gmList.repaint();
    map47List.repaint();
    wsView.repaint();
    gmView.repaint();
    drumsView.repaint();
    subView.repaint();
    specView.repaint();
}

void OctaformEditor::refreshThemeColours()
{
    if (look)
        look->applyColours(colors, cornerRadius);

    // Top bar
    activePresetPill.setColour(juce::Label::textColourId, colors.textSec);
    perfLabel.setColour(juce::Label::textColourId,
                        lastPerfTier == 2 ? colors.crit : (lastPerfTier == 1 ? colors.warn : colors.textSec));

    // Workstation labels & sliders
    wsProgTag.setColour(juce::Label::textColourId, colors.accent);
    wsPresetTitle.setColour(juce::Label::textColourId, colors.ink);
    wsVelLabel.setColour(juce::Label::textColourId, colors.audio);
    wsVelSlider.setColour(juce::Slider::trackColourId, colors.audio);
    wsOctaveLabel.setColour(juce::Label::textColourId, colors.textSec);
    wsMidiReadout.setColour(juce::Label::textColourId, colors.textMuted);

    for (int i = 0; i < macroCount; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        macroSliders[idx].setColour(juce::Slider::trackColourId, (i % 2 == 0) ? colors.accent : colors.audio);
        macroLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        macroValues[idx].setColour(juce::Label::textColourId, colors.audio);
    }

    for (int i = 0; i < 5; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        volEnvSliders[idx].setColour(juce::Slider::trackColourId, colors.accent);
        volEnvLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        volEnvVals[idx].setColour(juce::Label::textColourId, colors.accent);
        fltEnvSliders[idx].setColour(juce::Slider::trackColourId, colors.audio);
        fltEnvLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        fltEnvVals[idx].setColour(juce::Label::textColourId, colors.audio);
    }

    const std::array<juce::Slider*, 10> fxSliders {
        &fxSatDrive, &fxSatTone, &fxChorusRate, &fxChorusMix,
        &fxDelayTime, &fxDelayFeedback, &fxDelayMix, &fxReverbMix,
        &fxLimiterThresh, &fxMasterGain
    };
    for (int i = 0; i < 10; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        fxSliders[idx]->setColour(juce::Slider::trackColourId, (i % 2 == 0) ? colors.accent : colors.audio);
        fxLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        fxVals[idx].setColour(juce::Label::textColourId, colors.audio);
    }

    // Text editors
    const auto styleSearchEditor = [&](juce::TextEditor& ed, const juce::String& placeholder)
    {
        ed.setColour(juce::TextEditor::backgroundColourId, colors.canvas);
        ed.setColour(juce::TextEditor::textColourId, colors.ink);
        ed.setColour(juce::TextEditor::outlineColourId, colors.borderStrong);
        ed.setColour(juce::TextEditor::focusedOutlineColourId, colors.accentBorder);
        ed.setTextToShowWhenEmpty(placeholder, colors.textMuted);
        ed.applyColourToAllText(colors.ink);
    };
    styleSearchEditor(quickSearch, "Search 148 presets...");
    styleSearchEditor(gmSearch, "Filter GM1 programs...");

    specCodeBox.setColour(juce::TextEditor::backgroundColourId, colors.lcdBg);
    specCodeBox.setColour(juce::TextEditor::textColourId, colors.lcdText);
    specCodeBox.setColour(juce::TextEditor::outlineColourId, colors.borderStrong);
    specCodeBox.setColour(juce::TextEditor::focusedOutlineColourId, colors.accentBorder);
    specCodeBox.applyColourToAllText(colors.lcdText);

    // GM1 inspector
    gmInsProg.setColour(juce::Label::textColourId, colors.accent);
    gmInsName.setColour(juce::Label::textColourId, colors.ink);
    gmInsModel.setColour(juce::Label::textColourId, colors.audio);
    gmInsExc.setColour(juce::Label::textColourId, colors.textSec);
    gmInsRes.setColour(juce::Label::textColourId, colors.textSec);
    gmInsHarm.setColour(juce::Label::textColourId, colors.textSec);
    gmInsMacros.setColour(juce::Label::textColourId, colors.accent);

    // Drums
    drumRoomSlider.setColour(juce::Slider::trackColourId, colors.audio);
    drumWidthSlider.setColour(juce::Slider::trackColourId, colors.audio);
    drumGlueSlider.setColour(juce::Slider::trackColourId, colors.audio);
    drumRoomLabel.setColour(juce::Label::textColourId, colors.textSec);
    drumWidthLabel.setColour(juce::Label::textColourId, colors.textSec);
    drumGlueLabel.setColour(juce::Label::textColourId, colors.textSec);
    drumRoomVal.setColour(juce::Label::textColourId, colors.audio);
    drumWidthVal.setColour(juce::Label::textColourId, colors.audio);
    drumGlueVal.setColour(juce::Label::textColourId, colors.audio);
    drumBpmSlider.setColour(juce::Slider::trackColourId, colors.accent);
    drumBpmLabel.setColour(juce::Label::textColourId, colors.accent);
    drumSwingSlider.setColour(juce::Slider::trackColourId, colors.audio);
    drumSwingLabel.setColour(juce::Label::textColourId, colors.audio);
    map47ChokeReadout.setColour(juce::Label::textColourId, colors.audio);

    // 808 Sub Lab
    subHzReadout.setColour(juce::Label::textColourId, colors.accent);
    for (int i = 0; i < 8; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        subSculptSliders[idx].setColour(juce::Slider::trackColourId, (i % 2 == 0) ? colors.accent : colors.audio);
        subSculptLabels[idx].setColour(juce::Label::textColourId, colors.textSec);
        subSculptVals[idx].setColour(juce::Label::textColourId, colors.audio);
    }
    subBpmSlider.setColour(juce::Slider::trackColourId, colors.accent);
    subBpmLabel.setColour(juce::Label::textColourId, colors.accent);

    // Toggles
    for (auto* tb : { &wsCutoutToggle, &fxSatToggle, &fxChorusToggle, &fxDelayToggle,
                      &fxReverbToggle, &fxLimiterToggle, &subMonoToggle, &subXoverToggle,
                      &subBackingToggle })
    {
        tb->setColour(juce::ToggleButton::textColourId, colors.textSec);
        tb->setColour(juce::ToggleButton::tickColourId, colors.accent);
        tb->setColour(juce::ToggleButton::tickDisabledColourId, colors.textMuted);
    }
    for (auto& tb : specChecklist)
    {
        tb.setColour(juce::ToggleButton::textColourId, colors.textSec);
        tb.setColour(juce::ToggleButton::tickColourId, colors.accent);
        tb.setColour(juce::ToggleButton::tickDisabledColourId, colors.textMuted);
    }
}

int OctaformEditor::activeGlobalPresetIndex() const noexcept
{
    if (model.mode == PresetType::drum)
        return presetIndexForDrumKit(model.kitIndex);
    if (model.mode == PresetType::sub808)
        return presetIndexForSub808(model.subIndex);
    return presetIndexForMelodic(model.program);
}

void OctaformEditor::setPatch(std::shared_ptr<const Patch> patch)
{
    if (!patch)
        return;
    published = std::move(patch);
    model = *published;
    syncAllControlsFromModel();
    repaint();
}

void OctaformEditor::setView(View view)
{
    activeView = view;
    for (int i = 0; i < 5; ++i)
        navButtons[static_cast<std::size_t>(i)].setToggleState(i == static_cast<int>(view), juce::dontSendNotification);
    updateActiveViewVisibility();
    resized();
    repaint();
}

void OctaformEditor::setVizMode(VizMode mode)
{
    vizMode = mode;
    for (int i = 0; i < 4; ++i)
        vizButtons[static_cast<std::size_t>(i)].setToggleState(i == static_cast<int>(mode), juce::dontSendNotification);
    if (wsScope)
        wsScope->repaint();
}

void OctaformEditor::setWorkstationSubTab(int index)
{
    wsSubTab = std::clamp(index, 0, 2);
    for (int i = 0; i < 3; ++i)
        wsSubButtons[static_cast<std::size_t>(i)].setToggleState(i == wsSubTab, juce::dontSendNotification);
    updateActiveViewVisibility();
    resized();
}

void OctaformEditor::setDrumsSubTab(int index)
{
    drumsSubTab = std::clamp(index, 0, 1);
    for (int i = 0; i < 2; ++i)
        drumsSubBtns[static_cast<std::size_t>(i)].setToggleState(i == drumsSubTab, juce::dontSendNotification);
    updateActiveViewVisibility();
    resized();
}

void OctaformEditor::setSpecSubTab(int index)
{
    specSubTab = std::clamp(index, 0, 3);
    for (int i = 0; i < 4; ++i)
        specSubBtns[static_cast<std::size_t>(i)].setToggleState(i == specSubTab, juce::dontSendNotification);
    updateActiveViewVisibility();
    resized();
}

void OctaformEditor::updateActiveViewVisibility()
{
    wsView.setVisible(activeView == View::workstation);
    gmView.setVisible(activeView == View::gm1Bank);
    drumsView.setVisible(activeView == View::drums);
    subView.setVisible(activeView == View::sub808);
    specView.setVisible(activeView == View::spec);

    wsEnvPane.setVisible(wsSubTab == 0);
    wsFxPane.setVisible(wsSubTab == 1);
    wsQuickPane.setVisible(wsSubTab == 2);

    drumsCorePane.setVisible(drumsSubTab == 0);
    drumsMapPane.setVisible(drumsSubTab == 1);

    specPipePane.setVisible(specSubTab == 0);
    specPhysPane.setVisible(specSubTab == 1);
    specMidiPane.setVisible(specSubTab == 2);
    specCppPane.setVisible(specSubTab == 3);
}

void OctaformEditor::loadPresetByGlobalIndex(int globalIndex, bool commit)
{
    const int idx = std::clamp(globalIndex, 0, totalPresetCount - 1);
    const bool keepCutout = model.cutout.enabled;
    const int keepOct = model.baseOctave;
    model = factoryPatch(idx);
    model.cutout.enabled = keepCutout;
    model.baseOctave = keepOct;
    if (model.mode == PresetType::melodic)
        gmSelectedProgram = model.program;
    syncAllControlsFromModel();
    emitPatch(commit);
    repaint();
}

void OctaformEditor::beginGesture()
{
    dragging = true;
}

void OctaformEditor::finishGesture()
{
    if (!dragging && !pendingCommit)
        return;
    dragging = false;
    pendingCommit = false;
    emitPatch(true);
}

void OctaformEditor::emitPatch(bool commit)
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

void OctaformEditor::syncAllControlsFromModel()
{
    syncPresetMeta();
    syncMacroLabels();

    wsCutoutToggle.setToggleState(model.cutout.enabled, juce::dontSendNotification);
    wsSustainBtn.setToggleState(model.sustainPedal, juce::dontSendNotification);
    wsSustainBtn.setButtonText(model.sustainPedal ? "Sustain: ON" : "Sustain: OFF");
    wsOctaveLabel.setText("Oct " + juce::String(model.baseOctave), juce::dontSendNotification);

    for (int i = 0; i < macroCount; ++i)
    {
        const float val = model.macros[static_cast<std::size_t>(i)];
        macroSliders[static_cast<std::size_t>(i)].setValue(val, juce::dontSendNotification);
        macroValues[static_cast<std::size_t>(i)].setText(
            juce::String(juce::roundToInt(val * 100.0f)) + "%", juce::dontSendNotification);
    }

    auto syncEnv = [](const AhdsrParams& env, std::array<juce::Slider, 5>& sls, std::array<juce::Label, 5>& vals)
    {
        const std::array<float, 5> arr { env.attackSec, env.holdSec, env.decaySec, env.sustain, env.releaseSec };
        for (int i = 0; i < 5; ++i)
        {
            sls[static_cast<std::size_t>(i)].setValue(arr[static_cast<std::size_t>(i)], juce::dontSendNotification);
            vals[static_cast<std::size_t>(i)].setText(
                i == 3 ? (juce::String(juce::roundToInt(arr[static_cast<std::size_t>(i)] * 100.0f)) + "%")
                       : formatEnvTime(arr[static_cast<std::size_t>(i)]),
                juce::dontSendNotification);
        }
    };
    syncEnv(model.volEnv, volEnvSliders, volEnvVals);
    syncEnv(model.fltEnv, fltEnvSliders, fltEnvVals);
    if (volEnvCanvas) volEnvCanvas->repaint();
    if (fltEnvCanvas) fltEnvCanvas->repaint();

    // FX
    fxSatToggle.setToggleState(model.fx.satEnabled, juce::dontSendNotification);
    fxChorusToggle.setToggleState(model.fx.chorusEnabled, juce::dontSendNotification);
    fxDelayToggle.setToggleState(model.fx.delayEnabled, juce::dontSendNotification);
    fxReverbToggle.setToggleState(model.fx.reverbEnabled, juce::dontSendNotification);
    fxLimiterToggle.setToggleState(model.fx.limiterEnabled, juce::dontSendNotification);

    const auto pct = [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; };
    const auto hz = [](float v) { return v >= 1000.0f ? (juce::String(v / 1000.0f, 1) + " kHz") : (juce::String(juce::roundToInt(v)) + " Hz"); };
    const std::array<std::pair<juce::Slider*, float>, 10> fxPairs {{
        { &fxSatDrive, model.fx.satDrive }, { &fxSatTone, model.fx.satToneHz },
        { &fxChorusRate, model.fx.chorusRateHz }, { &fxChorusMix, model.fx.chorusMix },
        { &fxDelayTime, model.fx.delayTimeSec }, { &fxDelayFeedback, model.fx.delayFeedback },
        { &fxDelayMix, model.fx.delayMix }, { &fxReverbMix, model.fx.reverbMix },
        { &fxLimiterThresh, model.fx.limiterThresholdDb }, { &fxMasterGain, model.fx.masterGain }
    }};
    const std::array<juce::String, 10> fxTexts {
        pct(model.fx.satDrive), hz(model.fx.satToneHz),
        juce::String(model.fx.chorusRateHz, 2) + " Hz", pct(model.fx.chorusMix),
        formatEnvTime(model.fx.delayTimeSec), pct(model.fx.delayFeedback),
        pct(model.fx.delayMix), pct(model.fx.reverbMix),
        juce::String(model.fx.limiterThresholdDb, 1) + " dB", pct(model.fx.masterGain)
    };
    for (std::size_t i = 0; i < 10; ++i)
    {
        fxPairs[i].first->setValue(fxPairs[i].second, juce::dontSendNotification);
        fxVals[i].setText(fxTexts[i], juce::dontSendNotification);
    }

    syncDrumControls();
    syncSub808Controls();
    syncGmInspector();
    syncKeyboardState();
}

void OctaformEditor::syncMacroLabels()
{
    const auto& entry = presetAt(activeGlobalPresetIndex());
    for (int i = 0; i < macroCount; ++i)
        macroLabels[static_cast<std::size_t>(i)].setText(entry.macroLabels[static_cast<std::size_t>(i)], juce::dontSendNotification);
}

void OctaformEditor::syncPresetMeta()
{
    const int idx = activeGlobalPresetIndex();
    const auto& entry = presetAt(idx);
    wsProgTag.setText(formatProgTag(model), juce::dontSendNotification);
    wsPresetTitle.setText(entry.name, juce::dontSendNotification);
    activePresetPill.setText(entry.name, juce::dontSendNotification);
    wsPresetBox.setSelectedId(idx + 1, juce::dontSendNotification);
}

void OctaformEditor::syncKeyboardState()
{
    wsOctaveLabel.setText("Oct " + juce::String(model.baseOctave), juce::dontSendNotification);
    if (lastPlayedMidi >= 0)
    {
        const float hz = Engine::midiToHz(static_cast<float>(lastPlayedMidi));
        wsMidiReadout.setText("Last: " + formatMidiNote(lastPlayedMidi) + " (MIDI " + juce::String(lastPlayedMidi)
                              + " · " + juce::String(hz, 1) + " Hz)", juce::dontSendNotification);
    }
    if (keyboard)
        keyboard->repaint();
}

void OctaformEditor::syncGmInspector()
{
    const auto& prog = gmProgram(gmSelectedProgram);
    const auto& fam = gmFamily(prog.familyIndex);
    gmInsProg.setText("PROG " + juce::String(prog.program).paddedLeft('0', 3) + " · WIRE " + juce::String(prog.wire), juce::dontSendNotification);
    gmInsName.setText(prog.name, juce::dontSendNotification);
    gmInsModel.setText(juce::String(fam.name) + " · " + synthModelName(prog.model), juce::dontSendNotification);
    gmInsExc.setText(juce::String("Excitation: ") + fam.excitation, juce::dontSendNotification);
    gmInsRes.setText(juce::String("Resonator: ") + fam.resonator, juce::dontSendNotification);
    gmInsHarm.setText(juce::String("Harmonics: ") + fam.harmonics, juce::dontSendNotification);
    juce::String macros = "Macro Targets: ";
    for (int i = 0; i < macroCount; ++i)
    {
        if (i > 0) macros += " · ";
        macros += fam.macroLabels[static_cast<std::size_t>(i)];
    }
    gmInsMacros.setText(macros, juce::dontSendNotification);
}

void OctaformEditor::syncDrumControls()
{
    for (int k = 0; k < drumKitCount; ++k)
        drumKitBtns[static_cast<std::size_t>(k)].setToggleState(
            model.mode == PresetType::drum && model.kitIndex == k, juce::dontSendNotification);
    drumRoomSlider.setValue(model.drum.roomMix, juce::dontSendNotification);
    drumWidthSlider.setValue(model.drum.overheadWidth, juce::dontSendNotification);
    drumGlueSlider.setValue(model.drum.tapeGlue, juce::dontSendNotification);
    drumRoomVal.setText(juce::String(juce::roundToInt(model.drum.roomMix * 100.0f)) + "%", juce::dontSendNotification);
    drumWidthVal.setText(juce::String(juce::roundToInt(model.drum.overheadWidth * 100.0f)) + "%", juce::dontSendNotification);
    drumGlueVal.setText(juce::String(juce::roundToInt(model.drum.tapeGlue * 100.0f)) + "%", juce::dontSendNotification);
}

void OctaformEditor::syncSub808Controls()
{
    for (int i = 0; i < sub808PresetCount; ++i)
        subPresetBtns[static_cast<std::size_t>(i)].setToggleState(
            model.mode == PresetType::sub808 && model.subIndex == i, juce::dontSendNotification);
    subMonoToggle.setToggleState(model.sub808.monoCut4ms, juce::dontSendNotification);
    subXoverToggle.setToggleState(model.sub808.subSafeXover90Hz, juce::dontSendNotification);
    for (int m = 0; m < 5; ++m)
        subSatBtns[static_cast<std::size_t>(m)].setToggleState(
            static_cast<int>(model.sub808.satMode) == m, juce::dontSendNotification);

    const auto& s = model.sub808;
    const std::array<float, 8> vals { s.pitchDropSt, s.punchMs, s.click, s.decaySec, s.drive, s.toneHz, s.glideMs, s.fmGrit };
    const std::array<juce::String, 8> texts {
        juce::String(s.pitchDropSt, 1) + " st",
        juce::String(juce::roundToInt(s.punchMs)) + " ms",
        juce::String(juce::roundToInt(s.click * 100.0f)) + "%",
        juce::String(s.decaySec, 2) + " s",
        juce::String(juce::roundToInt(s.drive * 100.0f)) + "%",
        s.toneHz >= 1000.0f ? (juce::String(s.toneHz / 1000.0f, 1) + " kHz") : (juce::String(juce::roundToInt(s.toneHz)) + " Hz"),
        juce::String(juce::roundToInt(s.glideMs)) + " ms",
        juce::String(juce::roundToInt(s.fmGrit * 100.0f)) + "%"
    };
    for (std::size_t i = 0; i < 8; ++i)
    {
        subSculptSliders[i].setValue(vals[i], juce::dontSendNotification);
        subSculptVals[i].setText(texts[i], juce::dontSendNotification);
    }
}

void OctaformEditor::rebuildQuickList()
{
    for (int i = 0; i < 4; ++i)
        quickFilterBtns[static_cast<std::size_t>(i)].setToggleState(i == quickFilter, juce::dontSendNotification);
    const auto q = quickSearch.getText().trim().toLowerCase();
    quickFilteredIndices.clear();
    for (const auto& p : allPresets())
    {
        if (quickFilter == 1 && p.type != PresetType::melodic) continue;
        if (quickFilter == 2 && p.type != PresetType::drum) continue;
        if (quickFilter == 3 && p.type != PresetType::sub808) continue;
        if (q.isNotEmpty())
        {
            const bool match = juce::String(p.name).toLowerCase().contains(q)
                            || juce::String(p.familyName).toLowerCase().contains(q)
                            || juce::String(p.modelName).toLowerCase().contains(q);
            if (!match) continue;
        }
        quickFilteredIndices.push_back(p.globalIndex);
    }
    quickList.updateContent();
    quickList.repaint();
}

void OctaformEditor::rebuildGmList()
{
    for (int i = 0; i < gmFamilyCount + 1; ++i)
        gmFamilyBtns[static_cast<std::size_t>(i)].setToggleState(i - 1 == gmSelectedFamily, juce::dontSendNotification);
    const auto q = gmSearch.getText().trim().toLowerCase();
    gmFilteredPrograms.clear();
    for (int p = 1; p <= gmProgramCount; ++p)
    {
        const auto& info = gmProgram(p);
        if (gmSelectedFamily >= 0 && info.familyIndex != gmSelectedFamily) continue;
        if (q.isNotEmpty())
        {
            const bool match = juce::String(info.name).toLowerCase().contains(q)
                            || juce::String(synthModelName(info.model)).toLowerCase().contains(q)
                            || juce::String(info.program).contains(q);
            if (!match) continue;
        }
        gmFilteredPrograms.push_back(p);
    }
    gmList.updateContent();
    gmList.repaint();
}

void OctaformEditor::rebuildMap47List()
{
    for (int c = 0; c < 6; ++c)
        map47CatBtns[static_cast<std::size_t>(c)].setToggleState(c - 1 == map47Category, juce::dontSendNotification);
    map47FilteredNotes.clear();
    for (const auto& k : gm47DrumMap)
    {
        if (map47Category >= 0 && static_cast<int>(k.category) != map47Category)
            continue;
        map47FilteredNotes.push_back(k.note);
    }
    map47List.updateContent();
    map47List.repaint();
}

void OctaformEditor::loadDrumPatternPreset(int index)
{
    drumPatternIndex = std::clamp(index, 0, drumPatternCount - 1);
    const auto& pat = drumPatterns[static_cast<std::size_t>(drumPatternIndex)];
    drumSteps = pat.steps;
    drumSeqBpm = pat.defaultBpm;
    drumSeqSwing = pat.defaultSwing;
    drumBpmSlider.setValue(drumSeqBpm, juce::dontSendNotification);
    drumSwingSlider.setValue(drumSeqSwing, juce::dontSendNotification);
    drumBpmLabel.setText("BPM " + juce::String(juce::roundToInt(drumSeqBpm)), juce::dontSendNotification);
    drumSwingLabel.setText("Swing " + juce::String(juce::roundToInt(drumSeqSwing * 100.0f)) + "%", juce::dontSendNotification);
    for (int i = 0; i < drumPatternCount; ++i)
        drumPatternBtns[static_cast<std::size_t>(i)].setToggleState(i == drumPatternIndex, juce::dontSendNotification);
    if (drumGrid)
        drumGrid->repaint();
}

void OctaformEditor::loadSub808PatternPreset(int index)
{
    subPatternIndex = std::clamp(index, 0, sub808PatternCount - 1);
    const auto& pat = sub808Patterns[static_cast<std::size_t>(subPatternIndex)];
    subSteps = pat.steps;
    subSeqBpm = pat.defaultBpm;
    subBpmSlider.setValue(subSeqBpm, juce::dontSendNotification);
    subBpmLabel.setText("BPM " + juce::String(juce::roundToInt(subSeqBpm)), juce::dontSendNotification);
    for (int i = 0; i < sub808PatternCount; ++i)
        subPatternBtns[static_cast<std::size_t>(i)].setToggleState(i == subPatternIndex, juce::dontSendNotification);
    for (int s = 0; s < seqSteps; ++s)
    {
        const auto& st = subSteps[static_cast<std::size_t>(s)];
        subStepTrigBtns[static_cast<std::size_t>(s)].setToggleState(st.active, juce::dontSendNotification);
        subStepNoteBoxes[static_cast<std::size_t>(s)].setSelectedId(std::clamp(static_cast<int>(st.midiNote) - 23, 1, 25),
                                                                    juce::dontSendNotification);
        subStepSlideBtns[static_cast<std::size_t>(s)].setToggleState(st.slide, juce::dontSendNotification);
    }
}

void OctaformEditor::previewNoteOn(int pitch, int velocity, double autoOffMs)
{
    const int p = std::clamp(pitch, 0, 127);
    const int v = std::clamp(velocity, 1, 127);
    const bool noteChanged = (lastPlayedMidi != p) || !heldKeys.contains(p);
    lastPlayedMidi = p;
    heldKeys.insert(p);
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
    if (noteChanged && activeView == View::workstation)
        syncKeyboardState();
}

void OctaformEditor::previewNoteOff(int pitch)
{
    const int p = std::clamp(pitch, 0, 127);
    heldKeys.erase(p);
    if (onPreview)
        onPreview(p, 0);
    if (activeView == View::workstation && keyboard)
        keyboard->repaint();
}

void OctaformEditor::releaseKeys()
{
    const auto notesToRelease = heldKeys;
    heldKeys.clear();
    heldQwertyKeys.clear();
    autoOffNotes.clear();
    if (onPreview)
    {
        for (int p : notesToRelease)
            onPreview(p, 0);
    }
    if (keyboard)
        keyboard->repaint();
}

void OctaformEditor::stopAllPlayback()
{
    phraseEvents.clear();
    drumSeqPlaying = false;
    drumSeqStep = -1;
    drumPlayBtn.setToggleState(false, juce::dontSendNotification);
    drumPlayBtn.setButtonText("Play");

    subSeqPlaying = false;
    subSeqStep = -1;
    subPlayBtn.setToggleState(false, juce::dontSendNotification);
    subPlayBtn.setButtonText("Play");

    if (drumGrid)
        drumGrid->repaint();
}

void OctaformEditor::triggerPanic()
{
    stopAllPlayback();
    releaseKeys();
    if (onPanic)
        onPanic();
    audioActive = false;
    repaint(0, 0, getWidth(), kTopBarHeight);
}

void OctaformEditor::playDemoPhrase()
{
    phraseEvents.clear();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (model.mode == PresetType::drum)
    {
        playDrumGroove();
        return;
    }
    if (model.mode == PresetType::sub808)
    {
        constexpr std::array<std::pair<int, double>, 5> seq {{ { 36, 0.0 }, { 36, 340.0 }, { 48, 620.0 }, { 43, 920.0 }, { 39, 1220.0 } }};
        for (const auto& [m, t] : seq)
            phraseEvents.push_back({ m, 118, now + t, 260.0, false });
        return;
    }
    constexpr std::array<int, 8> notes { 60, 64, 67, 71, 72, 67, 64, 60 };
    for (std::size_t i = 0; i < notes.size(); ++i)
        phraseEvents.push_back({ notes[i], 92 + static_cast<int>(i % 3) * 10, now + static_cast<double>(i) * 190.0, 220.0, false });
}

void OctaformEditor::playDrumGroove()
{
    phraseEvents.clear();
    const double now = juce::Time::getMillisecondCounterHiRes();
    const std::array<std::vector<int>, 8> hits {{
        { 36, 42 }, { 42 }, { 38, 42 }, { 42 }, { 36, 42 }, { 36, 46 }, { 38, 42 }, { 45, 42 }
    }};
    for (std::size_t i = 0; i < hits.size(); ++i)
    {
        const int vel = (i % 2 == 0) ? 114 : 90;
        for (int n : hits[i])
            phraseEvents.push_back({ n, vel, now + static_cast<double>(i) * 175.0, 120.0, false });
    }
}

void OctaformEditor::sendDrumPatternToHost()
{
    if (!onSendNotesToPianoRoll)
        return;
    auto notes = drumPatternToMidiNotes(drumSteps, defaultDrumLaneNotes(), 0.70f, 0.96f, drumSeqSwing);
    onSendNotesToPianoRoll(std::move(notes), true);
}

void OctaformEditor::sendSub808PatternToHost()
{
    if (!onSendNotesToPianoRoll)
        return;
    auto notes = sub808PatternToMidiNotes(subSteps, 0.92f, 0);
    onSendNotesToPianoRoll(std::move(notes), false);
}

void OctaformEditor::stepOctave(int delta)
{
    const int next = std::clamp(model.baseOctave + delta, 1, 5);
    if (next == model.baseOctave)
        return;
    releaseKeys();
    model.baseOctave = next;
    syncKeyboardState();
    emitPatch(true);
}

bool OctaformEditor::handleQwertyNoteKey(int keyCode, bool down)
{
    const int offset = qwertyOffsetForKey(keyCode);
    if (offset < 0)
        return false;
    const auto upperCode = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(keyCode));
    const int pitch = (model.baseOctave + 1) * 12 + offset;
    if (down)
    {
        const bool alreadyHeld = std::any_of(heldQwertyKeys.begin(), heldQwertyKeys.end(),
            [upperCode, pitch](const auto& entry)
            {
                return juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(entry.first)) == upperCode
                    || entry.second == pitch;
            });
        if (!alreadyHeld)
        {
            heldQwertyKeys.emplace_back(keyCode, pitch);
            previewNoteOn(pitch, previewVelocity);
        }
    }
    else
    {
        for (auto it = heldQwertyKeys.begin(); it != heldQwertyKeys.end();)
        {
            if (it->first == keyCode
                || juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(it->first)) == upperCode)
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

bool OctaformEditor::keyPressed(const juce::KeyPress& key)
{
    if (dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent()) != nullptr)
        return false;
    if (key == juce::KeyPress::spaceKey)
    {
        wsSustainBtn.triggerClick();
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        triggerPanic();
        return true;
    }
    return handleQwertyNoteKey(key.getKeyCode(), true);
}

bool OctaformEditor::keyStateChanged(bool)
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

void OctaformEditor::advanceDrumStep(int step)
{
    for (int lane = 0; lane < drumSeqLanes; ++lane)
    {
        const auto cell = drumSteps[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
        if (cell > 0)
            previewNoteOn(drumSeqLanesInfo[static_cast<std::size_t>(lane)].note, cell == 2 ? 120 : 88, 95.0);
    }
    if (drumGrid)
        drumGrid->repaint();
}

void OctaformEditor::advanceSub808Step(int step)
{
    const auto& st = subSteps[static_cast<std::size_t>(step)];
    if (st.active)
    {
        last808HzSeen = Engine::midiToHz(static_cast<float>(st.midiNote));
        previewNoteOn(st.midiNote, 118, 280.0);
    }
    for (int s = 0; s < seqSteps; ++s)
        subStepTrigBtns[static_cast<std::size_t>(s)].setToggleState(
            subSteps[static_cast<std::size_t>(s)].active, juce::dontSendNotification);
}

void OctaformEditor::advanceSequencers(double nowMs)
{
    // Fire scheduled one-shot phrase notes
    bool anyPending = false;
    for (auto& ev : phraseEvents)
    {
        if (!ev.sent)
        {
            if (nowMs >= ev.triggerMs)
            {
                ev.sent = true;
                previewNoteOn(ev.pitch, ev.velocity, ev.durationMs);
            }
            else
            {
                anyPending = true;
            }
        }
    }
    if (!anyPending && !phraseEvents.empty())
        phraseEvents.clear();

    // Auto note-offs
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

    // 6-lane drum sequencer
    if (drumSeqPlaying && nowMs >= drumSeqNextMs)
    {
        drumSeqStep = (drumSeqStep + 1) % seqSteps;
        advanceDrumStep(drumSeqStep);
        const double stepMs = 60000.0 / (std::max(40.0, drumSeqBpm) * 4.0);
        const double swingMs = (drumSeqStep % 2 == 0) ? (stepMs * drumSeqSwing * 0.45) : (-stepMs * drumSeqSwing * 0.45);
        const double intervalMs = std::max(25.0, stepMs + swingMs);
        drumSeqNextMs += intervalMs;
        if (nowMs - drumSeqNextMs > intervalMs * 4.0)
            drumSeqNextMs = nowMs + intervalMs;
    }

    // 16-step 808 sequencer
    if (subSeqPlaying && nowMs >= subSeqNextMs)
    {
        subSeqStep = (subSeqStep + 1) % seqSteps;
        advanceSub808Step(subSeqStep);
        const double stepMs = std::max(25.0, 60000.0 / (std::max(40.0, subSeqBpm) * 4.0));
        subSeqNextMs += stepMs;
        if (nowMs - subSeqNextMs > stepMs * 4.0)
            subSeqNextMs = nowMs + stepMs;
    }
}

void OctaformEditor::updateActivityDot(const EngineTelemetry* telemetry)
{
    bool active = false;
    int voices = 0;
    if (telemetry != nullptr)
    {
        const int mv = telemetry->activeMelodicVoices.load(std::memory_order_relaxed);
        const int dv = telemetry->activeDrumVoices.load(std::memory_order_relaxed);
        const bool s8 = telemetry->active808.load(std::memory_order_relaxed);
        voices = mv + dv + (s8 ? 1 : 0);
        const float pL = telemetry->peakLeft.load(std::memory_order_relaxed);
        const float pR = telemetry->peakRight.load(std::memory_order_relaxed);
        const float peak = std::max(pL, pR);
        lastPeakDb = peak > 1.0e-4f ? (20.0f * std::log10(peak)) : -60.0f;
        active = (voices > 0 || peak > 0.002f);
        last808HzSeen = telemetry->last808Hz.load(std::memory_order_relaxed);
        const auto cg = telemetry->lastChokeGroup.load(std::memory_order_relaxed);
        if (cg != lastChokeSeen)
        {
            lastChokeSeen = cg;
            map47ChokeReadout.setText("Active Choke: " + chokeBadge(static_cast<ChokeGroup>(cg)),
                                      juce::dontSendNotification);
        }
    }
    lastActiveVoices = voices;
    if (active != audioActive)
    {
        audioActive = active;
        repaint(activePresetPill.getBounds().expanded(16, 8));
    }
    if (activeView == View::sub808 && std::abs(last808HzSeen - lastDisplayed808Hz) > 0.05f)
    {
        lastDisplayed808Hz = last808HzSeen;
        const int nearestMidi = std::clamp(juce::roundToInt(69.0f + 12.0f * std::log2(std::max(10.0f, last808HzSeen) / 440.0f)), 0, 127);
        subHzReadout.setText("Fundamental: " + juce::String(last808HzSeen, 1) + " Hz (" + formatMidiNote(nearestMidi) + ")",
                             juce::dontSendNotification);
    }
}

void OctaformEditor::updatePerformanceReadout()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (lastPerformanceRead != 0 && now - lastPerformanceRead < 500)
        return;
    lastPerformanceRead = now;

    if (readPerformance)
    {
        const auto perf = readPerformance();
        lastAudioLoad = perf.audioLoad;
        lastResidentBytes = perf.residentBytes;
    }

    juce::StringArray parts;
    if (lastAudioLoad.has_value())
        parts.add("CPU " + juce::String(juce::roundToInt(*lastAudioLoad * 100.0)) + "%");
    if (lastResidentBytes.has_value())
        parts.add("RAM " + juce::String(static_cast<double>(*lastResidentBytes) / (1024.0 * 1024.0), 0) + " MB");
    parts.add(juce::String(lastActiveVoices) + "v");

    const juce::String text = parts.joinIntoString(juce::String(L" \u00b7 "));
    const int tier = (lastAudioLoad.has_value() && *lastAudioLoad >= 0.90) ? 2
                   : ((lastAudioLoad.has_value() && *lastAudioLoad >= 0.70) || lastActiveVoices >= 24) ? 1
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
}

void OctaformEditor::timerCallback()
{
    advanceSequencers(juce::Time::getMillisecondCounterHiRes());

    const auto* telemetry = readTelemetry ? readTelemetry() : nullptr;
    updateActivityDot(telemetry);
    updatePerformanceReadout();

    // Skip scope pulls and FFT repaints when audio has stayed silent
    if (audioActive || hadAudioLastTick)
    {
        if (readScope)
            scopeValidCount = readScope(scopeL.data(), scopeR.data(), static_cast<std::size_t>(scopeSamples));
        else
            scopeValidCount = 0;

        if (activeView == View::workstation && wsScope)
            wsScope->repaint();
        else if (activeView == View::sub808 && subScope)
            subScope->repaint();
    }
    hadAudioLastTick = audioActive;
}

// ============================================================================
// Paint & Responsive Layout
// ============================================================================
void OctaformEditor::paint(juce::Graphics& g)
{
    g.fillAll(colors.bg);

    // Sticky 56px top bar
    g.setColour(colors.bg.withAlpha(0.92f));
    g.fillRect(0, 0, getWidth(), kTopBarHeight);
    g.setColour(colors.border);
    g.drawHorizontalLine(kTopBarHeight - 1, 0.0f, static_cast<float>(getWidth()));

    // OF brand mark
    const juce::Rectangle<float> mark(16.0f, 14.0f, 28.0f, 28.0f);
    g.setColour(colors.accent);
    g.fillRoundedRectangle(mark, std::clamp(cornerRadius, 0.0f, 8.0f));
    g.setColour(colors.onAccent);
    g.setFont(makeMono(12.0f, juce::Font::bold));
    g.drawText("OF", mark, juce::Justification::centred);

    g.setColour(colors.ink);
    g.setFont(makeFont(13.5f, juce::Font::bold));
    g.drawText("OCTAFORM", 52, 14, 96, 28, juce::Justification::centredLeft);

    // Active preset pill background + live audio dot
    if (activePresetPill.isVisible() && activePresetPill.getWidth() > 24)
    {
        const auto pillR = activePresetPill.getBounds().expanded(10, 4).withTrimmedLeft(-12).toFloat();
        g.setColour(colors.surface);
        g.fillRoundedRectangle(pillR, 12.0f);
        g.setColour(colors.border);
        g.drawRoundedRectangle(pillR, 12.0f, 1.0f);
        g.setColour(audioActive ? colors.accent : (audioReady ? colors.audio : colors.textMuted));
        g.fillEllipse(pillR.getX() + 9.0f, pillR.getCentreY() - 3.5f, 7.0f, 7.0f);
    }

    // Performance / memory monitor pill
    if (perfLabel.isVisible() && perfLabel.getWidth() >= 60)
    {
        const auto perfR = perfLabel.getBounds().expanded(6, 4).toFloat();
        g.setColour(colors.surface);
        g.fillRoundedRectangle(perfR, 12.0f);
        g.setColour(lastPerfTier == 2 ? colors.critBorder : (lastPerfTier == 1 ? colors.warnBorder : colors.border));
        g.drawRoundedRectangle(perfR, 12.0f, 1.0f);
    }

    // Card backgrounds for active view panels (convert child-local bounds to editor coordinates)
    const auto body = getLocalBounds().withTrimmedTop(kTopBarHeight);
    if (body.getWidth() < 200 || body.getHeight() < 200)
        return;

    const float cardRadius = std::clamp(cornerRadius, 0.0f, 10.0f);
    if (activeView == View::workstation)
    {
        const auto wsOff = wsView.getPosition();
        if (wsScope && wsScope->isVisible())
        {
            const auto sr = wsScope->getBounds().translated(wsOff.x, wsOff.y).expanded(8, 30).withTrimmedBottom(-6);
            drawCard(g, sr, cardRadius, colors.surface, colors.border);
            const auto mr = macroSliders[0].getBounds().getUnion(macroValues[7].getBounds())
                                .translated(wsOff.x, wsOff.y).expanded(8, 22).withTop(sr.getY()).withBottom(sr.getBottom());
            drawCard(g, mr, cardRadius, colors.surface, colors.border);
        }
        if (wsSubTab == 0 && volEnvCanvas && fltEnvCanvas)
        {
            const auto eo = wsOff + wsEnvPane.getPosition();
            drawCard(g, volEnvCanvas->getBounds().translated(eo.x, eo.y).expanded(10, 8)
                            .withBottom(eo.y + volEnvSliders[4].getBottom() + 10), cardRadius, colors.surface, colors.border);
            drawCard(g, fltEnvCanvas->getBounds().translated(eo.x, eo.y).expanded(10, 8)
                            .withBottom(eo.y + fltEnvSliders[4].getBottom() + 10), cardRadius, colors.surface, colors.border);
        }
    }
    else if (activeView == View::gm1Bank)
    {
        const auto go = gmView.getPosition();
        drawCard(g, gmInsProg.getBounds().translated(go.x, go.y).expanded(12, 10)
                        .withBottom(go.y + gmLoadBtn.getBottom() + 12), cardRadius, colors.surface, colors.border);
    }
}

void OctaformEditor::resized()
{
    const int w = getWidth();
    const int h = getHeight();
    if (w < 100 || h < 100)
        return;

    // Top bar layout
    int tx = 150;
    const int panicW = 86;
    const int perfW = 166;
    const int rightReserve = panicW + perfW + 148;
    const int navAvail = std::max(100, w - tx - rightReserve);
    constexpr std::array<int, 5> navWeights { 88, 108, 130, 92, 132 };
    int totalNavW = 0;
    for (int nw : navWeights) totalNavW += nw;
    const float scale = std::min(1.0f, static_cast<float>(navAvail) / static_cast<float>(std::max(1, totalNavW)));
    for (int i = 0; i < 5; ++i)
    {
        const int bw = std::max(44, juce::roundToInt(static_cast<float>(navWeights[static_cast<std::size_t>(i)]) * scale));
        navButtons[static_cast<std::size_t>(i)].setBounds(tx, 12, bw, 32);
        tx += bw + 4;
    }

    panicButton.setBounds(w - panicW - 12, 13, panicW, 30);
    perfLabel.setBounds(panicButton.getX() - perfW - 12, 17, perfW - 8, 22);
    const int pillAvail = perfLabel.getX() - tx - 30;
    const int pillW = std::min(175, pillAvail);
    activePresetPill.setVisible(pillW >= 54);
    if (pillW >= 54)
        activePresetPill.setBounds(perfLabel.getX() - pillW - 16, 17, pillW - 14, 22);

    const auto content = juce::Rectangle<int>(0, kTopBarHeight, w, std::max(1, h - kTopBarHeight)).reduced(kPad);
    wsView.setBounds(content);
    gmView.setBounds(content);
    drumsView.setBounds(content);
    subView.setBounds(content);
    specView.setBounds(content);

    const auto local = juce::Rectangle<int>(0, 0, content.getWidth(), content.getHeight());
    layoutWorkstation(local);
    layoutGm1Bank(local);
    layoutDrums(local);
    layoutSub808(local);
    layoutSpec(local);
}

void OctaformEditor::layoutWorkstation(juce::Rectangle<int> a)
{
    if (a.getWidth() < 200 || a.getHeight() < 200)
        return;

    // Preset bar
    auto presetBar = a.removeFromTop(52);
    auto meta = presetBar.removeFromLeft(std::max(160, a.getWidth() / 4));
    wsProgTag.setBounds(meta.removeFromTop(18));
    wsPresetTitle.setBounds(meta);
    presetBar.removeFromLeft(kGap);

    wsVelLabel.setBounds(presetBar.removeFromRight(48).withSizeKeepingCentre(48, 26));
    wsVelSlider.setBounds(presetBar.removeFromRight(92).withSizeKeepingCentre(92, 26));
    presetBar.removeFromRight(kGap);
    wsSustainBtn.setBounds(presetBar.removeFromRight(96).withSizeKeepingCentre(96, 30));
    presetBar.removeFromRight(6);
    wsDemoBtn.setBounds(presetBar.removeFromRight(96).withSizeKeepingCentre(96, 30));
    presetBar.removeFromRight(8);
    wsNextBtn.setBounds(presetBar.removeFromRight(28).withSizeKeepingCentre(28, 30));
    presetBar.removeFromRight(3);
    wsPrevBtn.setBounds(presetBar.removeFromRight(28).withSizeKeepingCentre(28, 30));
    presetBar.removeFromRight(6);
    wsPresetBox.setBounds(presetBar.withSizeKeepingCentre(std::max(80, presetBar.getWidth()), 30));

    a.removeFromTop(kGap);

    // Bottom keyboard strip
    auto kbArea = a.removeFromBottom(std::clamp(a.getHeight() / 5, 96, 132));
    auto kbBar = kbArea.removeFromTop(24);
    octDownBtn.setBounds(kbBar.removeFromLeft(28));
    kbBar.removeFromLeft(4);
    wsOctaveLabel.setBounds(kbBar.removeFromLeft(46));
    kbBar.removeFromLeft(4);
    octUpBtn.setBounds(kbBar.removeFromLeft(28));
    wsMidiReadout.setBounds(kbBar);
    kbArea.removeFromTop(4);
    if (keyboard)
        keyboard->setBounds(kbArea);

    a.removeFromBottom(kGap);

    // Top split row: Analyzer (54%) | 8 Macros (46%)
    const int topRowH = std::max(160, std::min(245, (a.getHeight() * 44) / 100));
    auto topRow = a.removeFromTop(topRowH);
    const int scopeCardW = std::max(260, (topRow.getWidth() * 54) / 100);
    auto scopeCard = topRow.removeFromLeft(scopeCardW).reduced(8, 6);
    auto scopeHead = scopeCard.removeFromTop(26);
    for (int i = 0; i < 4; ++i)
    {
        vizButtons[static_cast<std::size_t>(i)].setBounds(scopeHead.removeFromLeft(66));
        scopeHead.removeFromLeft(3);
    }
    wsCutoutToggle.setBounds(scopeHead.removeFromRight(std::min(150, scopeHead.getWidth())));
    scopeCard.removeFromTop(6);
    if (wsScope)
        wsScope->setBounds(scopeCard);

    topRow.removeFromLeft(kGap);
    auto macroCard = topRow.reduced(8, 12);
    const int colW = std::max(28, macroCard.getWidth() / macroCount);
    for (int i = 0; i < macroCount; ++i)
    {
        auto col = macroCard.removeFromLeft(colW).reduced(2, 0);
        macroLabels[static_cast<std::size_t>(i)].setBounds(col.removeFromTop(22));
        macroValues[static_cast<std::size_t>(i)].setBounds(col.removeFromBottom(18));
        macroSliders[static_cast<std::size_t>(i)].setBounds(col);
    }

    a.removeFromTop(kGap);

    // Sub-tab bar
    auto subBar = a.removeFromTop(30);
    for (int i = 0; i < 3; ++i)
    {
        wsSubButtons[static_cast<std::size_t>(i)].setBounds(subBar.removeFromLeft(i == 2 ? 190 : 140));
        subBar.removeFromLeft(4);
    }
    a.removeFromTop(6);

    wsEnvPane.setBounds(a);
    wsFxPane.setBounds(a);
    wsQuickPane.setBounds(a);

    // Sub-tab 0: AHDSR
    {
        auto ea = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
        const int halfW = (ea.getWidth() - kGap) / 2;
        auto layoutEnv = [&](juce::Rectangle<int> box, EnvelopeCanvas* canvas,
                             std::array<juce::Slider, 5>& sls, std::array<juce::Label, 5>& lbs,
                             std::array<juce::Label, 5>& vals)
        {
            box = box.reduced(10, 8);
            const int ch = std::clamp(box.getHeight() * 44 / 100, 48, 120);
            if (canvas) canvas->setBounds(box.removeFromTop(ch));
            box.removeFromTop(6);
            const int rowH = std::max(18, box.getHeight() / 5);
            for (int i = 0; i < 5; ++i)
            {
                auto r = box.removeFromTop(rowH);
                lbs[static_cast<std::size_t>(i)].setBounds(r.removeFromLeft(56));
                vals[static_cast<std::size_t>(i)].setBounds(r.removeFromRight(58));
                sls[static_cast<std::size_t>(i)].setBounds(r);
            }
        };
        layoutEnv(ea.removeFromLeft(halfW), volEnvCanvas.get(), volEnvSliders, volEnvLabels, volEnvVals);
        ea.removeFromLeft(kGap);
        layoutEnv(ea, fltEnvCanvas.get(), fltEnvSliders, fltEnvLabels, fltEnvVals);
    }

    // Sub-tab 1: Master FX
    {
        auto fa = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
        const int colWidth = std::max(120, (fa.getWidth() - kGap * 3) / 4);
        auto placeFx = [&](juce::Rectangle<int> c, juce::ToggleButton& tb,
                           std::initializer_list<std::pair<int, juce::Slider*>> items)
        {
            c = c.reduced(6, 4);
            tb.setBounds(c.removeFromTop(24));
            c.removeFromTop(6);
            for (auto& [idx, sl] : items)
            {
                auto row = c.removeFromTop(30);
                fxLabels[static_cast<std::size_t>(idx)].setBounds(row.removeFromLeft(78));
                fxVals[static_cast<std::size_t>(idx)].setBounds(row.removeFromRight(58));
                sl->setBounds(row);
                c.removeFromTop(4);
            }
        };
        placeFx(fa.removeFromLeft(colWidth), fxSatToggle, { { 0, &fxSatDrive }, { 1, &fxSatTone } });
        fa.removeFromLeft(kGap);
        placeFx(fa.removeFromLeft(colWidth), fxChorusToggle, { { 2, &fxChorusRate }, { 3, &fxChorusMix } });
        fa.removeFromLeft(kGap);
        placeFx(fa.removeFromLeft(colWidth), fxDelayToggle, { { 4, &fxDelayTime }, { 5, &fxDelayFeedback }, { 6, &fxDelayMix } });
        fa.removeFromLeft(kGap);
        auto col4 = fa.reduced(6, 4);
        fxReverbToggle.setBounds(col4.removeFromTop(24));
        auto rRow = col4.removeFromTop(28);
        fxLabels[7].setBounds(rRow.removeFromLeft(78));
        fxVals[7].setBounds(rRow.removeFromRight(58));
        fxReverbMix.setBounds(rRow);
        col4.removeFromTop(6);
        fxLimiterToggle.setBounds(col4.removeFromTop(24));
        auto lRow = col4.removeFromTop(28);
        fxLabels[8].setBounds(lRow.removeFromLeft(78));
        fxVals[8].setBounds(lRow.removeFromRight(58));
        fxLimiterThresh.setBounds(lRow);
        auto mRow = col4.removeFromTop(28);
        fxLabels[9].setBounds(mRow.removeFromLeft(78));
        fxVals[9].setBounds(mRow.removeFromRight(58));
        fxMasterGain.setBounds(mRow);
    }

    // Sub-tab 2: Quick Preset Browser
    {
        auto qa = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
        auto bar = qa.removeFromTop(28);
        for (int i = 0; i < 4; ++i)
        {
            quickFilterBtns[static_cast<std::size_t>(i)].setBounds(bar.removeFromLeft(96));
            bar.removeFromLeft(4);
        }
        quickLoadBtn.setBounds(bar.removeFromRight(106));
        bar.removeFromRight(4);
        quickAuditionBtn.setBounds(bar.removeFromRight(80));
        bar.removeFromRight(8);
        quickSearch.setBounds(bar);
        qa.removeFromTop(6);
        quickList.setBounds(qa);
    }
}

void OctaformEditor::layoutGm1Bank(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 200)
        return;

    // Left: search + 17 family buttons
    auto left = a.removeFromLeft(206);
    gmSearch.setBounds(left.removeFromTop(28));
    left.removeFromTop(6);
    const int btnH = std::max(18, std::min(32, (left.getHeight() - 16 * 3) / 17));
    for (int i = 0; i < gmFamilyCount + 1; ++i)
    {
        gmFamilyBtns[static_cast<std::size_t>(i)].setBounds(left.removeFromTop(btnH));
        left.removeFromTop(3);
    }

    a.removeFromLeft(kGap);

    // Right: Acoustic Physics Inspector
    auto right = a.removeFromRight(320).reduced(12, 10);
    gmInsProg.setBounds(right.removeFromTop(18));
    right.removeFromTop(4);
    gmInsName.setBounds(right.removeFromTop(26));
    gmInsModel.setBounds(right.removeFromTop(20));
    right.removeFromTop(10);
    gmInsExc.setBounds(right.removeFromTop(42));
    gmInsRes.setBounds(right.removeFromTop(42));
    gmInsHarm.setBounds(right.removeFromTop(42));
    right.removeFromTop(8);
    gmInsMacros.setBounds(right.removeFromTop(52));
    right.removeFromTop(10);
    gmAuditionBtn.setBounds(right.removeFromTop(30));
    right.removeFromTop(6);
    gmPhraseBtn.setBounds(right.removeFromTop(30));
    right.removeFromTop(6);
    gmLoadBtn.setBounds(right.removeFromTop(34));

    a.removeFromRight(kGap);
    gmList.setBounds(a);
}

void OctaformEditor::layoutDrums(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 200)
        return;

    // 8 kit buttons row
    auto kitRow = a.removeFromTop(32);
    const int kw = std::max(56, (kitRow.getWidth() - (drumKitCount - 1) * 4) / drumKitCount);
    for (int k = 0; k < drumKitCount; ++k)
    {
        drumKitBtns[static_cast<std::size_t>(k)].setBounds(kitRow.removeFromLeft(kw));
        kitRow.removeFromLeft(4);
    }
    a.removeFromTop(kGap);

    // Inline bus sliders + groove button
    auto busRow = a.removeFromTop(28);
    drumGrooveBtn.setBounds(busRow.removeFromRight(124));
    busRow.removeFromRight(12);
    const int sw = std::max(110, busRow.getWidth() / 3);
    auto placeBus = [&](juce::Rectangle<int> r, juce::Label& l, juce::Slider& s, juce::Label& v)
    {
        l.setBounds(r.removeFromLeft(78));
        v.setBounds(r.removeFromRight(42));
        s.setBounds(r);
    };
    placeBus(busRow.removeFromLeft(sw).reduced(0, 0), drumRoomLabel, drumRoomSlider, drumRoomVal);
    busRow.removeFromLeft(8);
    placeBus(busRow.removeFromLeft(sw).reduced(0, 0), drumWidthLabel, drumWidthSlider, drumWidthVal);
    busRow.removeFromLeft(8);
    placeBus(busRow, drumGlueLabel, drumGlueSlider, drumGlueVal);

    a.removeFromTop(kGap);

    // Sub-tabs
    auto subBar = a.removeFromTop(30);
    drumsSubBtns[0].setBounds(subBar.removeFromLeft(275));
    subBar.removeFromLeft(6);
    drumsSubBtns[1].setBounds(subBar.removeFromLeft(290));
    a.removeFromTop(8);

    drumsCorePane.setBounds(a);
    drumsMapPane.setBounds(a);

    // Core 12 + 6-lane grid
    {
        auto ca = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
        auto pads = ca.removeFromTop(120);
        const int pw = std::max(60, (pads.getWidth() - 5 * 6) / 6);
        const int ph = 56;
        for (int r = 0; r < 2; ++r)
        {
            auto row = pads.removeFromTop(ph);
            for (int c = 0; c < 6; ++c)
            {
                drumPadBtns[static_cast<std::size_t>(r * 6 + c)].setBounds(row.removeFromLeft(pw));
                row.removeFromLeft(6);
            }
            pads.removeFromTop(6);
        }
        ca.removeFromTop(kGap);

        auto transport = ca.removeFromTop(30);
        drumPlayBtn.setBounds(transport.removeFromLeft(64));
        transport.removeFromLeft(6);
        drumClearBtn.setBounds(transport.removeFromLeft(60));
        transport.removeFromLeft(12);
        drumBpmLabel.setBounds(transport.removeFromLeft(64));
        drumBpmSlider.setBounds(transport.removeFromLeft(90));
        transport.removeFromLeft(10);
        drumSwingLabel.setBounds(transport.removeFromLeft(74));
        drumSwingSlider.setBounds(transport.removeFromLeft(84));
        drumSendBtn.setBounds(transport.removeFromRight(142));
        ca.removeFromTop(6);

        auto patRow = ca.removeFromTop(26);
        for (int p = 0; p < drumPatternCount; ++p)
        {
            drumPatternBtns[static_cast<std::size_t>(p)].setBounds(patRow.removeFromLeft(96));
            patRow.removeFromLeft(4);
        }
        ca.removeFromTop(8);
        if (drumGrid)
            drumGrid->setBounds(ca);
    }

    // 47-key Map
    {
        auto ma = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
        auto bar = ma.removeFromTop(28);
        for (int c = 0; c < 6; ++c)
        {
            map47CatBtns[static_cast<std::size_t>(c)].setBounds(bar.removeFromLeft(88));
            bar.removeFromLeft(4);
        }
        map47ChokeReadout.setBounds(bar);
        ma.removeFromTop(6);
        map47List.setBounds(ma);
    }
}

void OctaformEditor::layoutSub808(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 200)
        return;

    // Left: 12 Studio 808 presets
    auto left = a.removeFromLeft(210);
    const int bh = std::max(24, std::min(44, (left.getHeight() - 11 * 4) / 12));
    for (int i = 0; i < sub808PresetCount; ++i)
    {
        subPresetBtns[static_cast<std::size_t>(i)].setBounds(left.removeFromTop(bh));
        left.removeFromTop(4);
    }
    a.removeFromLeft(kGap);

    // Scope + controls
    const int scopeH = std::max(120, std::min(195, a.getHeight() / 4 + 20));
    auto scopeRow = a.removeFromTop(scopeH);
    auto rightCtrl = scopeRow.removeFromRight(230);
    scopeRow.removeFromRight(kGap);
    if (subScope)
        subScope->setBounds(scopeRow);
    subHzReadout.setBounds(rightCtrl.removeFromTop(22));
    rightCtrl.removeFromTop(4);
    subMonoToggle.setBounds(rightCtrl.removeFromTop(24));
    subXoverToggle.setBounds(rightCtrl.removeFromTop(24));
    rightCtrl.removeFromTop(8);
    auto satRow = rightCtrl.removeFromTop(28);
    const int smw = std::max(36, (satRow.getWidth() - 12) / 5);
    for (int m = 0; m < 5; ++m)
    {
        subSatBtns[static_cast<std::size_t>(m)].setBounds(satRow.removeFromLeft(smw));
        satRow.removeFromLeft(3);
    }

    a.removeFromTop(kGap);

    // 2x4 Sculptor sliders
    auto sculpt = a.removeFromTop(126);
    const int scw = (sculpt.getWidth() - kGap) / 2;
    for (int r = 0; r < 4; ++r)
    {
        auto row = sculpt.removeFromTop(28);
        auto place = [&](juce::Rectangle<int> box, int idx)
        {
            subSculptLabels[static_cast<std::size_t>(idx)].setBounds(box.removeFromLeft(84));
            subSculptVals[static_cast<std::size_t>(idx)].setBounds(box.removeFromRight(64));
            subSculptSliders[static_cast<std::size_t>(idx)].setBounds(box);
        };
        place(row.removeFromLeft(scw), r);
        row.removeFromLeft(kGap);
        place(row, r + 4);
        sculpt.removeFromTop(3);
    }

    a.removeFromTop(kGap);

    // C1-C2 Sub Pads (13)
    auto padRow = a.removeFromTop(44);
    const int pw = std::max(30, (padRow.getWidth() - 12 * 4) / 13);
    for (int i = 0; i < 13; ++i)
    {
        subPadBtns[static_cast<std::size_t>(i)].setBounds(padRow.removeFromLeft(pw));
        padRow.removeFromLeft(4);
    }
    a.removeFromTop(kGap);

    // Sequencer controls
    auto seqBar = a.removeFromTop(30);
    subPlayBtn.setBounds(seqBar.removeFromLeft(62));
    seqBar.removeFromLeft(6);
    subBackingToggle.setBounds(seqBar.removeFromLeft(118));
    subBpmLabel.setBounds(seqBar.removeFromLeft(62));
    subBpmSlider.setBounds(seqBar.removeFromLeft(88));
    seqBar.removeFromLeft(8);
    subSendBtn.setBounds(seqBar.removeFromRight(142));
    a.removeFromTop(6);

    auto patRow = a.removeFromTop(26);
    for (int p = 0; p < sub808PatternCount; ++p)
    {
        subPatternBtns[static_cast<std::size_t>(p)].setBounds(patRow.removeFromLeft(116));
        patRow.removeFromLeft(4);
    }
    a.removeFromTop(8);

    // 16-step columns
    const int stepW = std::max(28, (a.getWidth() - 15 * 3) / seqSteps);
    for (int s = 0; s < seqSteps; ++s)
    {
        auto col = a.removeFromLeft(stepW);
        subStepTrigBtns[static_cast<std::size_t>(s)].setBounds(col.removeFromTop(34));
        col.removeFromTop(4);
        subStepNoteBoxes[static_cast<std::size_t>(s)].setBounds(col.removeFromTop(24));
        col.removeFromTop(4);
        subStepSlideBtns[static_cast<std::size_t>(s)].setBounds(col.removeFromTop(24));
        a.removeFromLeft(3);
    }
}

void OctaformEditor::layoutSpec(juce::Rectangle<int> a)
{
    if (a.getWidth() < 300 || a.getHeight() < 200)
        return;

    auto subBar = a.removeFromTop(30);
    constexpr std::array<int, 4> ws { 130, 224, 150, 210 };
    for (int i = 0; i < 4; ++i)
    {
        specSubBtns[static_cast<std::size_t>(i)].setBounds(subBar.removeFromLeft(ws[static_cast<std::size_t>(i)]));
        subBar.removeFromLeft(6);
    }
    a.removeFromTop(kGap);

    specPipePane.setBounds(a);
    specPhysPane.setBounds(a);
    specMidiPane.setBounds(a);
    specCppPane.setBounds(a);

    if (specPipeDiagram)
        specPipeDiagram->setBounds(0, 0, a.getWidth(), std::min(220, a.getHeight()));
    if (specCutoutDiagram)
        specCutoutDiagram->setBounds(0, 0, a.getWidth(), std::min(260, a.getHeight()));
    if (specMidiDiagram)
        specMidiDiagram->setBounds(0, 0, a.getWidth(), std::min(210, a.getHeight()));

    auto ca = juce::Rectangle<int>(0, 0, a.getWidth(), a.getHeight());
    specCodeBox.setBounds(ca.removeFromTop(std::min(170, ca.getHeight() / 2)));
    ca.removeFromTop(10);
    const int hw = (ca.getWidth() - kGap) / 2;
    for (int i = 0; i < 10; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        specChecklist[static_cast<std::size_t>(i)].setBounds(col * (hw + kGap), ca.getY() + row * 28, hw, 24);
    }
}

// ============================================================================
// OctaformWindow
// ============================================================================
OctaformWindow::OctaformWindow(const juce::String& title,
                               std::unique_ptr<OctaformEditor> content,
                               PluginWindowHost* host,
                               const WorkspaceTheme* theme)
    : PluginWindowFrame(title, host, theme)
{
    setResizable(true, false);
    setResizeLimits(1060, 740, 1920, 1280);
    setContentOwned(content.release(), true);
    if (theme != nullptr)
        editor().applyTheme(*theme);
    placeAttachedInitial(getWidth(), getHeight());
}

OctaformWindow::~OctaformWindow()
{
    if (getContentComponent() != nullptr)
        editor().releaseKeys();
    clearContentComponent();
}

void OctaformWindow::onThemeChanged(const WorkspaceTheme& theme)
{
    if (getContentComponent() != nullptr)
        editor().applyTheme(theme);
}

OctaformEditor& OctaformWindow::editor()
{
    return *static_cast<OctaformEditor*>(getContentComponent());
}

void OctaformWindow::closeButtonPressed()
{
    editor().finishGesture();
    editor().releaseKeys();
    if (onDeactivate)
        onDeactivate();
    setVisible(false);
}

void OctaformWindow::activeWindowStatusChanged()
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

bool OctaformWindow::keyPressed(const juce::KeyPress& key)
{
    const auto shortcut = onShortcut;
    const auto safe = SafePointer(this);
    if (shortcut && shortcut(key))
        return true;
    return safe && PluginWindowFrame::keyPressed(key);
}
} // namespace musika::ui
