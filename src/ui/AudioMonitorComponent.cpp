// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "AudioMonitorComponent.h"
#include "WorkspaceTheme.h"
#include "../engine/AudioEngine.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{
namespace
{
constexpr float minDisplayDb = -48.0f;
constexpr float maxDisplayDb = 0.0f;
constexpr int peakHoldFrames = 36;
constexpr float peakDecay = 0.88f;
constexpr float rmsDecay = 0.82f;
constexpr float holdDecay = 0.94f;
constexpr juce::uint32 clipColourHex = 0xffff4d5a;

float linearToMeterNorm(float level) noexcept
{
    if (level <= 1.0e-5f)
        return 0.0f;
    const float db = juce::Decibels::gainToDecibels(level, minDisplayDb);
    return juce::jlimit(0.0f, 1.0f, (db - minDisplayDb) / (maxDisplayDb - minDisplayDb));
}

void updateBallistics(float rawPeak, float rawRms, float& peak, float& rms,
                      float& hold, int& holdFrames, bool& clipped) noexcept
{
    const float clampedPeak = juce::jlimit(0.0f, 2.0f, rawPeak);
    const float clampedRms = juce::jlimit(0.0f, 2.0f, rawRms);

    peak = (clampedPeak >= peak) ? clampedPeak : peak * peakDecay;
    rms = (clampedRms >= rms) ? clampedRms : rms * rmsDecay;

    if (clampedPeak >= hold)
    {
        hold = clampedPeak;
        holdFrames = peakHoldFrames;
    }
    else if (holdFrames > 0)
    {
        --holdFrames;
    }
    else
    {
        hold *= holdDecay;
    }

    if (clampedPeak >= AudioMonitorComponent::clipThreshold)
        clipped = true;
}

int findRisingZeroCrossing(const float* samples, int count) noexcept
{
    if (count < 8)
        return 0;

    const int searchLimit = count / 2;
    for (int i = 1; i < searchLimit; ++i)
    {
        if (samples[i - 1] < 0.0f && samples[i] >= 0.0f)
            return i;
    }
    return 0;
}

void drawSegmentedBar(juce::Graphics& g, juce::Rectangle<float> barArea,
                      float rmsNorm, float peakNorm, float holdNorm,
                      bool vertical, const workspace::Palette& pal)
{
    g.setColour(pal.background.withAlpha(0.75f));
    g.fillRoundedRectangle(barArea, 1.5f);

    const auto clipColour = juce::Colour(clipColourHex);
    const auto fillForNorm = [&](float norm, float alpha)
    {
        if (norm <= 0.002f)
            return;

        if (vertical)
        {
            const float h = barArea.getHeight() * norm;
            const auto fillRect = barArea.withTop(barArea.getBottom() - h);
            juce::ColourGradient grad(pal.signal.withAlpha(alpha), fillRect.getX(), barArea.getBottom(),
                                      clipColour.withAlpha(alpha), fillRect.getX(), barArea.getY(), false);
            grad.addColour(0.72, pal.accent.withAlpha(alpha));
            grad.addColour(0.92, clipColour.withAlpha(alpha));
            g.setGradientFill(grad);
            g.fillRoundedRectangle(fillRect, 1.5f);
        }
        else
        {
            const float w = barArea.getWidth() * norm;
            const auto fillRect = barArea.withWidth(w);
            juce::ColourGradient grad(pal.signal.withAlpha(alpha), barArea.getX(), fillRect.getY(),
                                      clipColour.withAlpha(alpha), barArea.getRight(), fillRect.getY(), false);
            grad.addColour(0.72, pal.accent.withAlpha(alpha));
            grad.addColour(0.92, clipColour.withAlpha(alpha));
            g.setGradientFill(grad);
            g.fillRoundedRectangle(fillRect, 1.5f);
        }
    };

    fillForNorm(peakNorm, 0.38f);
    fillForNorm(rmsNorm, 0.92f);

    if (holdNorm > 0.01f)
    {
        g.setColour(holdNorm > 0.92f ? clipColour : pal.text.withAlpha(0.88f));
        if (vertical)
        {
            const float y = barArea.getBottom() - barArea.getHeight() * holdNorm;
            g.fillRect(barArea.getX(), y - 1.0f, barArea.getWidth(), 1.5f);
        }
        else
        {
            const float x = barArea.getX() + barArea.getWidth() * holdNorm;
            g.fillRect(x - 1.0f, barArea.getY(), 1.5f, barArea.getHeight());
        }
    }
}
} // namespace

AudioMonitorComponent::AudioMonitorComponent(engine::AudioEngine& engine)
    : audioEngine(engine)
{
    setOpaque(true);
    setTooltip("Audio Monitor (Click to switch mode, Right-click for options)");
}

void AudioMonitorComponent::refresh()
{
    float rawPeakL = 0.0f;
    float rawPeakR = 0.0f;
    float rawRmsL = 0.0f;
    float rawRmsR = 0.0f;

    validSamples = audioEngine.copyMonitorSnapshot(waveform.data(), waveformSamples,
                                                   rawPeakL, rawPeakR, rawRmsL, rawRmsR);

    updateBallistics(rawPeakL, rawRmsL, peakL, rmsL, holdL, holdFramesL, clippedL);
    updateBallistics(rawPeakR, rawRmsR, peakR, rmsR, holdR, holdFramesR, clippedR);
    const bool silent = rawPeakL < 1.0e-4f && rawPeakR < 1.0e-4f
        && peakL < 1.0e-4f && peakR < 1.0e-4f
        && holdL < 1.0e-4f && holdR < 1.0e-4f
        && rmsL < 1.0e-4f && rmsR < 1.0e-4f;
    if (silent && wasSilent)
        return;
    wasSilent = silent;
    repaint();
}

void AudioMonitorComponent::clearClipIndicators() noexcept
{
    clippedL = false;
    clippedR = false;
    repaint();
}

void AudioMonitorComponent::setMode(Mode newMode)
{
    if (currentMode == newMode)
        return;

    currentMode = newMode;
    repaint();
}

void AudioMonitorComponent::paint(juce::Graphics& g)
{
    const auto& pal = workspace::colours(*this);
    g.fillAll(pal.panel);
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const float radius = juce::jmin(6.0f, workspace::cornerRadius(*this));

    g.setColour(pal.canvas);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(pal.line);
    g.drawRoundedRectangle(bounds, radius, 1.0f);

    const auto inner = bounds.reduced(4.0f, 3.0f);
    if (inner.getWidth() <= 8.0f || inner.getHeight() <= 8.0f)
        return;

    switch (currentMode)
    {
        case Mode::Combined:
        {
            const float waveWidth = inner.getWidth() * 0.65f;
            const auto waveArea = inner.withWidth(waveWidth - 3.0f);
            const auto meterArea = inner.withTrimmedLeft(waveWidth + 3.0f);

            g.setColour(pal.line.withAlpha(0.5f));
            g.fillRect(waveArea.getRight() + 2.5f, inner.getY() + 1.0f, 1.0f, inner.getHeight() - 2.0f);

            paintWaveform(g, waveArea, pal);
            paintVerticalMeters(g, meterArea, pal);
            break;
        }
        case Mode::Oscilloscope:
        {
            paintWaveform(g, inner, pal);
            break;
        }
        case Mode::StereoMeter:
        {
            paintHorizontalMeters(g, inner, pal);
            break;
        }
    }
}

void AudioMonitorComponent::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Combined", true, currentMode == Mode::Combined);
        menu.addItem(2, "Oscilloscope", true, currentMode == Mode::Oscilloscope);
        menu.addItem(3, "Stereo Meter", true, currentMode == Mode::StereoMeter);
        menu.addSeparator();
        menu.addItem(4, "Clear Clip Indicator", clippedL || clippedR);

        juce::Component::SafePointer<AudioMonitorComponent> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safeThis](int choice)
        {
            if (safeThis == nullptr || choice == 0)
                return;

            if (choice == 4)
            {
                safeThis->clearClipIndicators();
                return;
            }

            const Mode next = choice == 1 ? Mode::Combined
                            : choice == 2 ? Mode::Oscilloscope
                                          : Mode::StereoMeter;
            if (safeThis->currentMode != next)
            {
                safeThis->setMode(next);
                if (safeThis->onModeChanged)
                    safeThis->onModeChanged(next);
            }
        });
        return;
    }

    if (event.mods.isLeftButtonDown())
    {
        const Mode next = currentMode == Mode::Combined     ? Mode::Oscilloscope
                        : currentMode == Mode::Oscilloscope ? Mode::StereoMeter
                                                            : Mode::Combined;
        setMode(next);
        if (onModeChanged)
            onModeChanged(next);
    }
}

void AudioMonitorComponent::paintWaveform(juce::Graphics& g, juce::Rectangle<float> area,
                                          const workspace::Palette& pal) const
{
    const float midY = area.getCentreY();
    g.setColour(pal.line.withAlpha(0.6f));
    g.drawHorizontalLine(static_cast<int>(std::round(midY)), area.getX(), area.getRight());

    const int count = juce::jmin(validSamples, waveformSamples);
    if (count < 2)
        return;

    const int offset = waveformSamples - count;
    const float* samples = waveform.data() + offset;
    const int start = findRisingZeroCrossing(samples, count);
    const int drawCount = juce::jmax(2, count - start);
    const float halfH = area.getHeight() * 0.44f;

    juce::Path path;
    for (int i = 0; i < drawCount; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(drawCount - 1);
        const float x = area.getX() + t * area.getWidth();
        const float sample = juce::jlimit(-1.0f, 1.0f, samples[start + i]);
        const float y = midY - sample * halfH;
        if (i == 0)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
    }

    g.setColour(pal.audio.withAlpha(0.22f));
    g.strokePath(path, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(pal.audio);
    g.strokePath(path, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void AudioMonitorComponent::paintVerticalMeters(juce::Graphics& g, juce::Rectangle<float> area,
                                                const workspace::Palette& pal) const
{
    const float clipH = 4.0f;
    const float gap = 2.0f;
    const float barW = juce::jmax(3.0f, (area.getWidth() - gap) * 0.5f);

    const auto leftCol = area.withWidth(barW);
    const auto rightCol = area.withLeft(leftCol.getRight() + gap).withWidth(barW);

    const auto drawChannel = [&](juce::Rectangle<float> col, float peak, float rms, float hold, bool clipped)
    {
        const auto ledRect = col.removeFromTop(clipH);
        col.removeFromTop(2.0f);

        g.setColour(clipped ? juce::Colour(clipColourHex) : pal.line.withAlpha(0.45f));
        g.fillRoundedRectangle(ledRect, 1.0f);

        drawSegmentedBar(g, col, linearToMeterNorm(rms), linearToMeterNorm(peak),
                         linearToMeterNorm(hold), true, pal);
    };

    drawChannel(leftCol, peakL, rmsL, holdL, clippedL);
    drawChannel(rightCol, peakR, rmsR, holdR, clippedR);
}

void AudioMonitorComponent::paintHorizontalMeters(juce::Graphics& g, juce::Rectangle<float> area,
                                                  const workspace::Palette& pal) const
{
    const float scaleH = 9.0f;
    auto meterArea = area;
    const auto scaleArea = meterArea.removeFromBottom(scaleH);
    meterArea.removeFromBottom(1.0f);

    const float rowGap = 2.0f;
    const float rowH = juce::jmax(3.0f, (meterArea.getHeight() - rowGap) * 0.5f);
    const auto topRow = meterArea.removeFromTop(rowH);
    meterArea.removeFromTop(rowGap);
    const auto bottomRow = meterArea.removeFromTop(rowH);

    constexpr float labelW = 11.0f;
    constexpr float clipW = 5.0f;
    const auto drawChannel = [&](juce::Rectangle<float> row, const char* label,
                                 float peak, float rms, float hold, bool clipped)
    {
        auto labelRect = row.removeFromLeft(labelW);
        g.setColour(pal.muted);
        g.setFont(workspace::font(8.5f, juce::Font::bold));
        g.drawText(label, labelRect, juce::Justification::centredLeft, false);

        auto ledRect = row.removeFromRight(clipW);
        row.removeFromRight(2.0f);
        g.setColour(clipped ? juce::Colour(clipColourHex) : pal.line.withAlpha(0.45f));
        g.fillRoundedRectangle(ledRect, 1.0f);

        drawSegmentedBar(g, row, linearToMeterNorm(rms), linearToMeterNorm(peak),
                         linearToMeterNorm(hold), false, pal);
    };

    drawChannel(topRow, "L", peakL, rmsL, holdL, clippedL);
    drawChannel(bottomRow, "R", peakR, rmsR, holdR, clippedR);

    const float trackLeft = scaleArea.getX() + labelW;
    const float trackRight = scaleArea.getRight() - clipW - 2.0f;
    const float trackW = juce::jmax(1.0f, trackRight - trackLeft);

    g.setFont(workspace::font(7.5f));
    for (const float db : { -48.0f, -24.0f, -12.0f, -6.0f, 0.0f })
    {
        const float norm = (db - minDisplayDb) / (maxDisplayDb - minDisplayDb);
        const float x = trackLeft + norm * trackW;
        g.setColour(pal.line.withAlpha(0.8f));
        g.drawVerticalLine(static_cast<int>(std::round(x)), scaleArea.getY(), scaleArea.getY() + 2.5f);

        const juce::String text = db == 0.0f ? "0" : juce::String(static_cast<int>(db));
        g.setColour(pal.muted.withAlpha(0.85f));
        g.drawText(text, static_cast<int>(x - 10.0f), static_cast<int>(scaleArea.getY() + 1.0f),
                   20, static_cast<int>(scaleH), juce::Justification::centred, false);
    }
}
}
