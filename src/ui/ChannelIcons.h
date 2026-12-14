// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include <array>
#include <cstdint>

namespace musika::ui
{
enum class ChannelIcon : std::uint16_t
{
    autoDefault = 0,
    piano = 1,
    synth = 2,
    waveform = 3,
    kick = 4,
    snare = 5,
    hihat = 6,
    bass808 = 7,
    guitar = 8,
    strings = 9,
    brass = 10,
    vocal = 11,
    fx = 12,
    bell = 13,
    drumKit = 14,
    automation = 15,
    plugin = 16,
    lead = 17,
    musicNote = 18,
    speaker = 19,
    count = 20
};

inline constexpr std::array<std::uint32_t, 18> channelColourSwatches {
    0xffe06c75, // Coral Red
    0xfff07178, // Rose
    0xffe59866, // Tangerine
    0xfff6b95f, // Amber Gold
    0xffe5c07b, // Warm Yellow
    0xffa9dc76, // Lime
    0xff73d085, // Emerald
    0xff56c8a8, // Mint Teal
    0xff4ec9d6, // Cyan
    0xff5cb8e6, // Sky Blue
    0xff6c9ef8, // Cobalt
    0xff7f8ce8, // Indigo
    0xff9d86f2, // Violet
    0xffc678dd, // Orchid
    0xffe07bb5, // Magenta
    0xffa8b2c1, // Silver Slate
    0xff7b8798, // Steel Grey
    0xffd9a773  // Sand
};

inline const char* channelIconName(ChannelIcon icon) noexcept
{
    switch (icon)
    {
        case ChannelIcon::autoDefault: return "Auto";
        case ChannelIcon::piano:       return "Piano / Keys";
        case ChannelIcon::synth:       return "Synth";
        case ChannelIcon::waveform:    return "Audio / Sample";
        case ChannelIcon::kick:        return "Kick";
        case ChannelIcon::snare:       return "Snare";
        case ChannelIcon::hihat:       return "Hi-Hat / Cymbal";
        case ChannelIcon::bass808:     return "808 / Bass";
        case ChannelIcon::guitar:      return "Guitar";
        case ChannelIcon::strings:     return "Strings";
        case ChannelIcon::brass:       return "Brass";
        case ChannelIcon::vocal:       return "Vocal / Mic";
        case ChannelIcon::fx:          return "FX / Spark";
        case ChannelIcon::bell:        return "Bell / Pluck";
        case ChannelIcon::drumKit:     return "Percussion";
        case ChannelIcon::automation:  return "Automation";
        case ChannelIcon::plugin:      return "VST3 / Plugin";
        case ChannelIcon::lead:        return "Lead / Saw";
        case ChannelIcon::musicNote:   return "Melody";
        case ChannelIcon::speaker:     return "Sub / Speaker";
        case ChannelIcon::count:       break;
    }
    return "Auto";
}

inline ChannelIcon resolveChannelIcon(const engine::SamplerChannel& channel) noexcept
{
    if (channel.iconId > 0 && channel.iconId < static_cast<std::uint16_t>(ChannelIcon::count))
        return static_cast<ChannelIcon>(channel.iconId);
    if (channel.isAutomation())
        return ChannelIcon::automation;
    if (channel.isAudioSampler())
        return ChannelIcon::waveform;
    if (channel.instrument.kind == engine::ProcessorKind::vst3)
        return ChannelIcon::plugin;
    return ChannelIcon::synth;
}

inline void drawChannelIcon(juce::Graphics& g, ChannelIcon icon, juce::Rectangle<float> bounds, juce::Colour colour)
{
    const float side = std::min(bounds.getWidth(), bounds.getHeight());
    if (side <= 2.0f)
        return;

    const juce::Graphics::ScopedSaveState saved(g);
    const auto centre = bounds.getCentre();
    const float scale = side / 20.0f;
    g.addTransform(juce::AffineTransform::translation(-10.0f, -10.0f)
                       .scaled(scale)
                       .translated(centre.x, centre.y));
    g.setColour(colour);

    constexpr float w = 1.5f;
    const juce::PathStrokeType stroke(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    switch (icon)
    {
        case ChannelIcon::autoDefault:
        case ChannelIcon::musicNote:
        {
            g.fillEllipse(4.0f, 12.2f, 4.4f, 3.6f);
            g.fillEllipse(11.4f, 10.7f, 4.4f, 3.6f);
            juce::Path stem;
            stem.startNewSubPath(7.8f, 13.8f);
            stem.lineTo(7.8f, 4.6f);
            stem.lineTo(15.2f, 3.2f);
            stem.lineTo(15.2f, 12.3f);
            g.strokePath(stem, stroke);
            break;
        }
        case ChannelIcon::piano:
        {
            g.drawRoundedRectangle(2.0f, 4.2f, 16.0f, 11.6f, 2.0f, w);
            for (const float x : { 6.0f, 10.0f, 14.0f })
                g.drawLine(x, 4.5f, x, 15.5f, 1.0f);
            for (const float x : { 6.0f, 14.0f })
                g.fillRoundedRectangle(x - 1.2f, 4.5f, 2.4f, 6.2f, 0.6f);
            break;
        }
        case ChannelIcon::synth:
        {
            g.drawRoundedRectangle(2.0f, 3.5f, 16.0f, 13.0f, 2.2f, w);
            juce::Path wave;
            wave.startNewSubPath(4.2f, 10.0f);
            wave.cubicTo(6.2f, 5.2f, 8.2f, 5.2f, 10.0f, 10.0f);
            wave.cubicTo(11.8f, 14.8f, 13.8f, 14.8f, 15.8f, 10.0f);
            g.strokePath(wave, stroke);
            break;
        }
        case ChannelIcon::waveform:
        {
            constexpr std::array heights { 4.0f, 9.0f, 14.0f, 7.0f, 12.0f, 5.0f };
            for (std::size_t i = 0; i < heights.size(); ++i)
            {
                const float x = 3.2f + static_cast<float>(i) * 2.65f;
                const float h = heights[i];
                g.fillRoundedRectangle(x, 10.0f - h * 0.5f, 1.7f, h, 0.8f);
            }
            break;
        }
        case ChannelIcon::kick:
        {
            g.drawEllipse(3.0f, 3.0f, 14.0f, 14.0f, w);
            g.drawEllipse(6.5f, 6.5f, 7.0f, 7.0f, 1.2f);
            g.fillEllipse(8.7f, 8.7f, 2.6f, 2.6f);
            g.drawLine(4.5f, 17.5f, 6.5f, 15.2f, w);
            g.drawLine(15.5f, 17.5f, 13.5f, 15.2f, w);
            break;
        }
        case ChannelIcon::snare:
        {
            g.drawEllipse(2.5f, 4.5f, 15.0f, 4.8f, w);
            g.drawLine(2.5f, 6.9f, 2.5f, 13.2f, w);
            g.drawLine(17.5f, 6.9f, 17.5f, 13.2f, w);
            juce::Path bottom;
            bottom.addArc(2.5f, 10.8f, 15.0f, 4.8f, juce::MathConstants<float>::halfPi,
                          juce::MathConstants<float>::pi * 1.5f, true);
            g.strokePath(bottom, stroke);
            g.drawLine(6.5f, 9.3f, 6.5f, 14.8f, 1.1f);
            g.drawLine(13.5f, 9.3f, 13.5f, 14.8f, 1.1f);
            break;
        }
        case ChannelIcon::hihat:
        {
            g.drawLine(10.0f, 3.0f, 10.0f, 17.5f, 1.3f);
            g.drawLine(7.0f, 17.5f, 13.0f, 17.5f, w);
            g.drawEllipse(3.0f, 6.8f, 14.0f, 3.0f, w);
            g.drawEllipse(3.5f, 10.4f, 13.0f, 2.6f, 1.2f);
            break;
        }
        case ChannelIcon::bass808:
        {
            juce::Path sub;
            sub.startNewSubPath(2.5f, 13.5f);
            sub.lineTo(5.0f, 5.5f);
            sub.lineTo(8.5f, 14.5f);
            sub.lineTo(12.0f, 6.5f);
            sub.lineTo(14.8f, 12.0f);
            sub.lineTo(17.5f, 10.0f);
            g.strokePath(sub, stroke);
            break;
        }
        case ChannelIcon::guitar:
        {
            g.drawEllipse(3.2f, 9.2f, 8.2f, 8.0f, w);
            g.fillEllipse(6.3f, 12.2f, 2.0f, 2.0f);
            g.drawLine(9.8f, 10.6f, 15.5f, 4.8f, w);
            g.fillRoundedRectangle(14.6f, 2.6f, 3.2f, 3.2f, 0.8f);
            break;
        }
        case ChannelIcon::strings:
        {
            g.drawEllipse(4.0f, 4.0f, 12.0f, 12.0f, 1.2f);
            g.drawLine(7.0f, 3.2f, 7.0f, 16.8f, 1.1f);
            g.drawLine(10.0f, 3.0f, 10.0f, 17.0f, 1.1f);
            g.drawLine(13.0f, 3.2f, 13.0f, 16.8f, 1.1f);
            g.drawLine(2.8f, 12.5f, 17.2f, 7.5f, w);
            break;
        }
        case ChannelIcon::brass:
        {
            juce::Path horn;
            horn.startNewSubPath(3.0f, 11.2f);
            horn.lineTo(11.0f, 11.2f);
            horn.lineTo(16.8f, 5.2f);
            horn.lineTo(16.8f, 15.2f);
            horn.lineTo(11.0f, 9.2f);
            g.strokePath(horn, stroke);
            g.drawRoundedRectangle(5.5f, 7.2f, 4.5f, 4.0f, 1.2f, 1.2f);
            break;
        }
        case ChannelIcon::vocal:
        {
            g.drawRoundedRectangle(7.2f, 2.8f, 5.6f, 9.0f, 2.8f, w);
            juce::Path cradle;
            cradle.addArc(4.8f, 6.2f, 10.4f, 8.0f, juce::MathConstants<float>::halfPi,
                          juce::MathConstants<float>::pi * 1.5f, true);
            g.strokePath(cradle, stroke);
            g.drawLine(10.0f, 14.2f, 10.0f, 17.2f, w);
            g.drawLine(7.0f, 17.2f, 13.0f, 17.2f, w);
            break;
        }
        case ChannelIcon::fx:
        {
            juce::Path star;
            star.startNewSubPath(10.0f, 2.5f);
            star.lineTo(11.8f, 8.2f);
            star.lineTo(17.5f, 10.0f);
            star.lineTo(11.8f, 11.8f);
            star.lineTo(10.0f, 17.5f);
            star.lineTo(8.2f, 11.8f);
            star.lineTo(2.5f, 10.0f);
            star.lineTo(8.2f, 8.2f);
            star.closeSubPath();
            g.strokePath(star, stroke);
            break;
        }
        case ChannelIcon::bell:
        {
            juce::Path bell;
            bell.startNewSubPath(5.0f, 14.0f);
            bell.cubicTo(5.0f, 6.5f, 7.0f, 4.2f, 10.0f, 4.2f);
            bell.cubicTo(13.0f, 4.2f, 15.0f, 6.5f, 15.0f, 14.0f);
            bell.closeSubPath();
            g.strokePath(bell, stroke);
            g.drawLine(3.8f, 14.0f, 16.2f, 14.0f, w);
            g.fillEllipse(8.7f, 14.8f, 2.6f, 2.4f);
            break;
        }
        case ChannelIcon::drumKit:
        {
            g.drawRoundedRectangle(3.0f, 4.0f, 14.0f, 12.0f, 2.0f, w);
            g.drawLine(10.0f, 4.0f, 10.0f, 16.0f, 1.1f);
            g.drawLine(3.0f, 10.0f, 17.0f, 10.0f, 1.1f);
            g.fillEllipse(5.5f, 6.0f, 2.2f, 2.2f);
            g.fillEllipse(12.3f, 11.8f, 2.2f, 2.2f);
            break;
        }
        case ChannelIcon::automation:
        {
            juce::Path curve;
            curve.startNewSubPath(3.0f, 14.5f);
            curve.cubicTo(7.0f, 14.5f, 7.0f, 5.5f, 10.5f, 5.5f);
            curve.lineTo(17.0f, 9.5f);
            g.strokePath(curve, stroke);
            g.fillEllipse(1.8f, 13.3f, 3.0f, 3.0f);
            g.fillEllipse(9.0f, 4.0f, 3.0f, 3.0f);
            g.fillEllipse(15.2f, 8.0f, 3.0f, 3.0f);
            break;
        }
        case ChannelIcon::plugin:
        {
            g.drawRoundedRectangle(4.5f, 5.5f, 11.0f, 11.0f, 2.0f, w);
            g.drawLine(7.5f, 2.8f, 7.5f, 5.5f, w);
            g.drawLine(12.5f, 2.8f, 12.5f, 5.5f, w);
            g.fillEllipse(8.5f, 9.5f, 3.0f, 3.0f);
            break;
        }
        case ChannelIcon::lead:
        {
            juce::Path saw;
            saw.startNewSubPath(2.8f, 14.2f);
            saw.lineTo(8.5f, 5.5f);
            saw.lineTo(8.5f, 14.2f);
            saw.lineTo(14.2f, 5.5f);
            saw.lineTo(14.2f, 14.2f);
            saw.lineTo(17.5f, 9.8f);
            g.strokePath(saw, stroke);
            break;
        }
        case ChannelIcon::speaker:
        {
            g.drawRoundedRectangle(3.8f, 2.8f, 12.4f, 14.4f, 2.0f, w);
            g.fillEllipse(8.8f, 4.6f, 2.4f, 2.4f);
            g.drawEllipse(6.2f, 8.6f, 7.6f, 7.0f, w);
            g.fillEllipse(8.8f, 10.9f, 2.4f, 2.4f);
            break;
        }
        case ChannelIcon::count:
            break;
    }
}
} // namespace musika::ui
