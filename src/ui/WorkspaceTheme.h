#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <optional>

namespace musika::ui
{
namespace workspace
{
struct Palette
{
    juce::Colour background, panel, canvas, raised, line, text, muted, accent, audio, signal;
};

inline const std::array names { "Slate", "Midnight", "Warm Studio" };
inline const std::array palettes {
    Palette { juce::Colour(0xff101419), juce::Colour(0xff191f27), juce::Colour(0xff131920), juce::Colour(0xff222c36),
              juce::Colour(0xff35414e), juce::Colour(0xffedf3f8), juce::Colour(0xffa8b6c4), juce::Colour(0xff71e1c0),
              juce::Colour(0xff8ebdf7), juce::Colour(0xffb9e488) },
    Palette { juce::Colour(0xff15121e), juce::Colour(0xff201b31), juce::Colour(0xff191526), juce::Colour(0xff2c2542),
              juce::Colour(0xff433856), juce::Colour(0xfff2eef9), juce::Colour(0xffbdb1d1), juce::Colour(0xffcab0ff),
              juce::Colour(0xff92c7fb), juce::Colour(0xffa8e4c0) },
    Palette { juce::Colour(0xff181512), juce::Colour(0xff24201c), juce::Colour(0xff1d1916), juce::Colour(0xff312a24),
              juce::Colour(0xff493c31), juce::Colour(0xfff7efe6), juce::Colour(0xffc7b7a8), juce::Colour(0xfff3ba73),
              juce::Colour(0xff9ac9d2), juce::Colour(0xffc1d993) }
};

const Palette& colours(const juce::Component&);

inline juce::Font font(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}
}

class WorkspaceTheme final : public juce::LookAndFeel_V4
{
public:
    WorkspaceTheme() { apply(0, {}); }

    const workspace::Palette& colours() const noexcept { return palette; }

    void apply(int preset, std::optional<juce::Colour> customAccent)
    {
        palette = workspace::palettes[static_cast<std::size_t>(preset)];
        if (customAccent)
            palette.accent = *customAccent;
        const auto& [background, panel, canvas, raised, line, text, muted, accent, audio, signal] = palette;
        const auto onAccent = accent.contrasting();
        auto scheme = getDarkColourScheme();
        scheme.setUIColour(ColourScheme::windowBackground, background);
        scheme.setUIColour(ColourScheme::widgetBackground, raised);
        scheme.setUIColour(ColourScheme::menuBackground, panel);
        scheme.setUIColour(ColourScheme::defaultText, text);
        scheme.setUIColour(ColourScheme::highlightedFill, accent);
        scheme.setUIColour(ColourScheme::highlightedText, onAccent);
        setColourScheme(scheme);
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
        auto fill = primary ? accent : selected ? accent.withAlpha(0.16f) : nav ? panel : raised;
        if (pressed)
            fill = fill.darker(0.2f);
        else if (hovered)
            fill = fill.brighter(0.13f);
        g.setColour(fill.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.55f));
        g.fillRoundedRectangle(area, 6.0f);
        if (!nav || selected || button.hasKeyboardFocus(false))
        {
            g.setColour(button.hasKeyboardFocus(false) ? audio : selected ? accent.withAlpha(0.6f) : line);
            g.drawRoundedRectangle(area, 6.0f, 1.0f);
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
        auto area = button.getLocalBounds().reduced(nav ? 12 : 4, 2);
        if (primary && (button.getButtonText() == "Play" || button.getButtonText() == "Pause"))
        {
            const auto symbol = area.removeFromLeft(18).toFloat();
            const float x = symbol.getX() + 6.0f;
            const float y = symbol.getCentreY();
            if (button.getButtonText() == "Play")
            {
                juce::Path triangle;
                triangle.addTriangle(x, y - 5.0f, x, y + 5.0f, x + 8.0f, y);
                g.fillPath(triangle);
            }
            else
            {
                g.fillRect(x, y - 5.0f, 2.5f, 10.0f);
                g.fillRect(x + 5.0f, y - 5.0f, 2.5f, 10.0f);
            }
        }
        g.drawFittedText(button.getButtonText(), area, juce::Justification::centred, 1);
    }

private:
    workspace::Palette palette;
};

inline const workspace::Palette& workspace::colours(const juce::Component& component)
{
    if (const auto* theme = dynamic_cast<const WorkspaceTheme*>(&component.getLookAndFeel()))
        return theme->colours();
    return palettes.front();
}
}
