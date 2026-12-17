// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

namespace musika::engine
{
class AudioEngine;
}

namespace musika::ui
{
namespace workspace
{
struct Palette;
}

class AudioMonitorComponent final : public juce::Component,
                                    public juce::SettableTooltipClient
{
public:
    enum class Mode
    {
        Combined,
        Oscilloscope,
        StereoMeter
    };

    static constexpr int waveformSamples = 512;
    static constexpr float clipThreshold = 0.99f;

    explicit AudioMonitorComponent(engine::AudioEngine& engine);

    void refresh();
    void clearClipIndicators() noexcept;

    Mode mode() const noexcept { return currentMode; }
    void setMode(Mode newMode);

    std::function<void(Mode)> onModeChanged;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> area, const workspace::Palette& pal) const;
    void paintVerticalMeters(juce::Graphics& g, juce::Rectangle<float> area, const workspace::Palette& pal) const;
    void paintHorizontalMeters(juce::Graphics& g, juce::Rectangle<float> area, const workspace::Palette& pal) const;

    engine::AudioEngine& audioEngine;
    Mode currentMode { Mode::Combined };
    std::array<float, waveformSamples> waveform {};
    int validSamples { 0 };

    float peakL { 0.0f };
    float peakR { 0.0f };
    float rmsL { 0.0f };
    float rmsR { 0.0f };
    float holdL { 0.0f };
    float holdR { 0.0f };
    int holdFramesL { 0 };
    int holdFramesR { 0 };
    bool clippedL { false };
    bool clippedR { false };
    bool wasSilent { false };
};
}
