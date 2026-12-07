#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace musika::ui
{
namespace workspace
{
inline const juce::Colour background { 0xff101218 };
inline const juce::Colour panel { 0xff1a1e27 };
inline const juce::Colour canvas { 0xff141720 };
inline const juce::Colour raised { 0xff242a36 };
inline const juce::Colour line { 0xff343b49 };
inline const juce::Colour text { 0xffedf0f6 };
inline const juce::Colour muted { 0xffa7b0c1 };
inline const juce::Colour accent { 0xfff3ba73 };
inline const juce::Colour audio { 0xff8ebdf7 };
inline const juce::Colour signal { 0xffa9d78e };

inline juce::Font font(float size, int style = juce::Font::plain)
{
    return juce::Font(juce::FontOptions("Segoe UI", size, style));
}
}

class WorkspaceTheme final : public juce::LookAndFeel_V4
{
public:
    WorkspaceTheme()
    {
        using namespace workspace;
        auto scheme = getDarkColourScheme();
        scheme.setUIColour(ColourScheme::windowBackground, background);
        scheme.setUIColour(ColourScheme::widgetBackground, raised);
        scheme.setUIColour(ColourScheme::menuBackground, panel);
        scheme.setUIColour(ColourScheme::defaultText, text);
        scheme.setUIColour(ColourScheme::highlightedFill, accent);
        scheme.setUIColour(ColourScheme::highlightedText, background);
        setColourScheme(scheme);
        setColour(juce::Label::textColourId, text);
        setColour(juce::ComboBox::backgroundColourId, canvas);
        setColour(juce::ComboBox::outlineColourId, line);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::TextEditor::backgroundColourId, canvas);
        setColour(juce::TextEditor::outlineColourId, line);
        setColour(juce::TextEditor::focusedOutlineColourId, accent);
        setColour(juce::Slider::backgroundColourId, canvas);
        setColour(juce::Slider::thumbColourId, accent);
        setColour(juce::Slider::trackColourId, accent.withAlpha(0.5f));
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::Slider::textBoxBackgroundColourId, canvas);
        setColour(juce::Slider::textBoxOutlineColourId, line);
        setColour(juce::ScrollBar::thumbColourId, muted.withAlpha(0.42f));
    }

    juce::Font getComboBoxFont(juce::ComboBox&) override { return workspace::font(13.0f); }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                              bool hovered, bool pressed) override
    {
        using namespace workspace;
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
        using namespace workspace;
        const auto role = button.getComponentID();
        const bool primary = role == "primary";
        const bool nav = role == "navigation";
        const auto colour = primary ? background : button.getToggleState() ? accent : text;
        g.setColour(colour.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
        g.setFont(font(nav ? 14.0f : 13.0f, primary || nav ? juce::Font::bold : juce::Font::plain));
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
        g.drawFittedText(button.getButtonText(), area, nav ? juce::Justification::centredLeft : juce::Justification::centred, 1);
    }
};
}
