// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "WorkspaceTheme.h"

namespace musika::ui
{
class WorkspaceIconButton final : public juce::TextButton
{
public:
    enum class Icon
    {
        piano, inputSettings, record, midiLink, effects, track, routing,
        play, pause, stop, loop, autoScroll, patternMode, songMode, metronome, precount, tapTempo, audioSettings, settings
    };

    WorkspaceIconButton(const juce::String& name, Icon symbol) : TextButton(name), icon(symbol)
    {
        setTitle(name);
        setTooltip(name);
    }

    void setPresentation(Icon symbol, const char* name)
    {
        if (icon == symbol && getButtonText() == name)
            return;
        icon = symbol;
        setButtonText(name);
        setTitle(name);
        setTooltip(name);
        repaint();
    }

    void setIconScale(float scale) noexcept
    {
        const float clamped = juce::jlimit(0.65f, 1.5f, scale);
        if (std::abs(iconScale - clamped) < 0.001f)
            return;
        iconScale = clamped;
        repaint();
    }

    float getIconScale() const noexcept { return iconScale; }

private:
    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        getLookAndFeel().drawButtonBackground(g, *this, findColour(buttonColourId), hovered, pressed);
        const auto& palette = workspace::colours(*this);
        const auto colour = getComponentID() == "primary" ? palette.accent.contrasting()
            : getToggleState() ? palette.accent : palette.text;
        g.setColour(colour.withMultipliedAlpha(isEnabled() ? 1.0f : 0.45f));

        const juce::Graphics::ScopedSaveState saved(g);
        const auto centre = getLocalBounds().toFloat().getCentre();
        g.addTransform(juce::AffineTransform::translation(centre.x - 10.0f, centre.y - 10.0f)
                           .followedBy(juce::AffineTransform::scale(iconScale, iconScale, centre.x, centre.y)));
        constexpr float weight = 1.5f;
        const juce::PathStrokeType stroke(weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        switch (icon)
        {
            case Icon::piano:
                g.drawRoundedRectangle(1.5f, 4.0f, 17.0f, 12.0f, 2.0f, weight);
                for (const auto x : { 6.0f, 10.0f, 14.0f })
                    g.drawLine(x, 4.5f, x, 15.5f, 1.0f);
                for (const auto x : { 6.0f, 14.0f })
                    g.fillRoundedRectangle(x - 1.2f, 4.5f, 2.4f, 6.6f, 0.7f);
                break;

            case Icon::inputSettings:
                g.drawLine(2.5f, 6.0f, 17.5f, 6.0f, weight);
                g.drawLine(2.5f, 14.0f, 17.5f, 14.0f, weight);
                g.fillRoundedRectangle(5.0f, 3.5f, 3.0f, 5.0f, 0.8f);
                g.fillRoundedRectangle(12.0f, 11.5f, 3.0f, 5.0f, 0.8f);
                break;

            case Icon::record:
                g.drawEllipse(2.5f, 2.5f, 15.0f, 15.0f, weight);
                g.fillEllipse(6.3f, 6.3f, 7.4f, 7.4f);
                break;

            case Icon::midiLink:
            {
                juce::Path link;
                link.startNewSubPath(9.0f, 7.0f);
                link.lineTo(12.6f, 3.4f);
                link.cubicTo(15.6f, 0.4f, 19.6f, 4.4f, 16.6f, 7.4f);
                link.lineTo(13.0f, 11.0f);
                g.strokePath(link, stroke);
                g.strokePath(link, stroke, juce::AffineTransform::rotation(juce::MathConstants<float>::pi, 10.0f, 10.0f));
                g.drawLine(7.4f, 12.6f, 12.6f, 7.4f, weight);
                break;
            }

            case Icon::effects:
            {
                g.drawRoundedRectangle(1.5f, 3.0f, 17.0f, 14.0f, 2.4f, weight);
                juce::Path wave;
                wave.startNewSubPath(3.9f, 10.0f);
                wave.lineTo(6.1f, 10.0f);
                wave.lineTo(8.1f, 6.4f);
                wave.lineTo(11.5f, 13.6f);
                wave.lineTo(13.8f, 10.0f);
                wave.lineTo(16.1f, 10.0f);
                g.strokePath(wave, stroke);
                break;
            }

            case Icon::track:
                g.drawLine(7.0f, 2.5f, 7.0f, 17.5f, weight);
                g.fillRoundedRectangle(3.4f, 7.7f, 7.2f, 4.0f, 1.0f);
                g.drawLine(13.5f, 8.0f, 13.5f, 17.5f, weight);
                g.drawLine(16.5f, 5.0f, 16.5f, 17.5f, weight);
                break;

            case Icon::routing:
            {
                juce::Path branches;
                branches.startNewSubPath(5.8f, 10.0f);
                branches.lineTo(10.0f, 10.0f);
                branches.lineTo(10.0f, 4.6f);
                branches.lineTo(14.2f, 4.6f);
                branches.startNewSubPath(10.0f, 10.0f);
                branches.lineTo(10.0f, 15.4f);
                branches.lineTo(14.2f, 15.4f);
                g.strokePath(branches, stroke);
                g.drawEllipse(1.5f, 7.9f, 4.2f, 4.2f, weight);
                g.drawEllipse(14.3f, 2.5f, 4.2f, 4.2f, weight);
                g.drawEllipse(14.3f, 13.3f, 4.2f, 4.2f, weight);
                break;
            }

            case Icon::play:
            {
                juce::Path triangle;
                triangle.addTriangle(5.5f, 2.5f, 5.5f, 17.5f, 17.0f, 10.0f);
                g.fillPath(triangle);
                break;
            }

            case Icon::pause:
                g.fillRoundedRectangle(4.5f, 3.0f, 3.5f, 14.0f, 0.8f);
                g.fillRoundedRectangle(12.0f, 3.0f, 3.5f, 14.0f, 0.8f);
                break;

            case Icon::stop:
                g.fillRoundedRectangle(4.0f, 4.0f, 12.0f, 12.0f, 1.3f);
                break;

            case Icon::loop:
            {
                juce::Path half;
                half.startNewSubPath(3.2f, 9.8f);
                half.lineTo(3.2f, 7.8f);
                half.quadraticTo(3.2f, 5.5f, 5.5f, 5.5f);
                half.lineTo(14.8f, 5.5f);
                half.startNewSubPath(12.6f, 3.3f);
                half.lineTo(15.3f, 5.5f);
                half.lineTo(12.6f, 7.7f);
                g.strokePath(half, stroke);
                g.strokePath(half, stroke, juce::AffineTransform::rotation(juce::MathConstants<float>::pi, 10.0f, 10.0f));
                break;
            }

            case Icon::autoScroll:
            {
                g.drawLine(5.5f, 3.5f, 5.5f, 16.5f, weight);
                juce::Path chevron;
                chevron.startNewSubPath(10.0f, 5.5f);
                chevron.lineTo(14.8f, 10.0f);
                chevron.lineTo(10.0f, 14.5f);
                g.strokePath(chevron, stroke);
                break;
            }

            case Icon::patternMode:
                for (int row = 0; row < 2; ++row)
                    for (int column = 0; column < 3; ++column)
                    {
                        const juce::Rectangle<float> step {
                            2.0f + column * 6.0f, 4.5f + row * 7.0f, 4.0f, 4.0f
                        };
                        if (row == column)
                            g.fillRoundedRectangle(step, 0.7f);
                        else
                            g.drawRoundedRectangle(step, 0.7f, 1.15f);
                    }
                break;

            case Icon::songMode:
                g.drawLine(2.5f, 2.5f, 2.5f, 17.5f, weight);
                g.fillRoundedRectangle(5.2f, 3.6f, 8.5f, 3.0f, 0.7f);
                g.fillRoundedRectangle(9.1f, 8.5f, 8.8f, 3.0f, 0.7f);
                g.fillRoundedRectangle(6.7f, 13.4f, 7.4f, 3.0f, 0.7f);
                break;

            case Icon::metronome:
            {
                juce::Path body;
                body.startNewSubPath(4.5f, 17.0f);
                body.lineTo(7.8f, 3.0f);
                body.lineTo(12.2f, 3.0f);
                body.lineTo(15.5f, 17.0f);
                body.closeSubPath();
                g.strokePath(body, stroke);
                g.drawLine(10.0f, 14.5f, 15.2f, 5.2f, weight);
                g.fillEllipse(12.6f, 7.0f, 3.4f, 3.4f);
                break;
            }

            case Icon::precount:
            {
                g.drawRoundedRectangle(1.8f, 3.0f, 16.4f, 14.0f, 2.4f, weight);
                g.setFont(workspace::font(8.0f, juce::Font::bold));
                g.drawText("321", 2, 3, 16, 14, juce::Justification::centred, false);
                break;
            }

            case Icon::tapTempo:
            {
                g.drawEllipse(2.5f, 2.5f, 15.0f, 15.0f, weight);
                g.drawEllipse(6.0f, 6.0f, 8.0f, 8.0f, 1.2f);
                g.fillEllipse(8.5f, 8.5f, 3.0f, 3.0f);
                break;
            }

            case Icon::audioSettings:
            {
                juce::Path speaker;
                speaker.startNewSubPath(2.0f, 7.5f);
                speaker.lineTo(5.0f, 7.5f);
                speaker.lineTo(9.5f, 3.8f);
                speaker.lineTo(9.5f, 16.2f);
                speaker.lineTo(5.0f, 12.5f);
                speaker.lineTo(2.0f, 12.5f);
                speaker.closeSubPath();
                g.strokePath(speaker, stroke);
                juce::Path waves;
                waves.startNewSubPath(12.5f, 6.7f);
                waves.quadraticTo(16.0f, 10.0f, 12.5f, 13.3f);
                waves.startNewSubPath(15.1f, 4.2f);
                waves.quadraticTo(20.8f, 10.0f, 15.1f, 15.8f);
                g.strokePath(waves, stroke);
                break;
            }

            case Icon::settings:
            {
                juce::Path gear;
                const juce::Point<float> hub { 10.0f, 10.0f };
                constexpr float toothStep = juce::MathConstants<float>::twoPi / 8.0f;
                gear.startNewSubPath(hub.getPointOnCircumference(6.6f, -0.5f * toothStep));
                for (int tooth = 0; tooth < 8; ++tooth)
                {
                    const auto angle = tooth * toothStep;
                    gear.lineTo(hub.getPointOnCircumference(6.6f, angle - 0.28f * toothStep));
                    gear.lineTo(hub.getPointOnCircumference(8.5f, angle - 0.20f * toothStep));
                    gear.lineTo(hub.getPointOnCircumference(8.5f, angle + 0.20f * toothStep));
                    gear.lineTo(hub.getPointOnCircumference(6.6f, angle + 0.28f * toothStep));
                }
                gear.closeSubPath();
                g.strokePath(gear, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved));
                g.drawEllipse(7.2f, 7.2f, 5.6f, 5.6f, weight);
                break;
            }
        }
    }

    Icon icon;
    float iconScale { 1.0f };
};
}
