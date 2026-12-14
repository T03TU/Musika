// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "TempoTapperDialog.h"
#include <algorithm>
#include <cmath>

namespace musika::ui
{

struct TempoTapperComponent::TapPad final : public juce::Component, public juce::SettableTooltipClient
{
    std::function<void()> onTap;
    int tapCount { 0 };
    double timeoutProgress { 0.0 }; // [0..1]
    double msRemaining { 0.0 };
    double ripple { 1.0 };
    bool pressed { false };

    TapPad()
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle("Tap tempo pad");
        setTooltip("Click, tap, or press T / Enter to tap tempo");
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        pressed = true;
        ripple = 0.0;
        repaint();
        if (onTap)
            onTap();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        pressed = false;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);

        g.setGradientFill(juce::ColourGradient(
            pressed ? palette.accent.withAlpha(0.18f) : palette.raised,
            bounds.getCentreX(), bounds.getY(),
            palette.canvas, bounds.getCentreX(), bounds.getBottom(), false));
        g.fillRoundedRectangle(bounds, 10.0f);

        g.setColour(pressed ? palette.accent : palette.line);
        g.drawRoundedRectangle(bounds, 10.0f, pressed ? 2.0f : 1.2f);

        if (ripple < 1.0)
        {
            const float radius = 16.0f + static_cast<float>(ripple) * (std::min(bounds.getWidth(), bounds.getHeight()) * 0.45f);
            const float alpha = static_cast<float>(1.0 - ripple) * 0.55f;
            g.setColour(palette.accent.withAlpha(alpha));
            g.drawEllipse(bounds.getCentreX() - radius, bounds.getCentreY() - radius, radius * 2.0f, radius * 2.0f, 2.0f);
        }

        // 4-tap group accent dots
        const int activeDot = tapCount == 0 ? 0 : ((tapCount - 1) % 4) + 1;
        const float dotY = bounds.getY() + 18.0f;
        const float startX = bounds.getCentreX() - 21.0f;
        for (int i = 1; i <= 4; ++i)
        {
            const float x = startX + static_cast<float>(i - 1) * 14.0f;
            const bool active = (i == activeDot);
            const auto dotCol = active
                ? (i == 1 ? palette.accent : palette.audio)
                : palette.line;
            g.setColour(dotCol);
            const float r = active ? 4.5f : 3.2f;
            g.fillEllipse(x - r, dotY - r, r * 2.0f, r * 2.0f);
        }

        g.setColour(palette.text);
        g.setFont(workspace::font(17.0f, juce::Font::bold));
        g.drawText("TAP TEMPO PAD", bounds.toNearestInt().withTrimmedTop(24).withTrimmedBottom(42),
                   juce::Justification::centred, false);

        g.setColour(palette.muted);
        g.setFont(workspace::font(12.0f));
        g.drawText("Click or press [T] / [Enter]",
                   bounds.toNearestInt().withTrimmedTop(58).withTrimmedBottom(28),
                   juce::Justification::centred, false);

        // 2500 ms buffer timeout bar
        auto barArea = bounds.reduced(22.0f, 0.0f).removeFromBottom(22.0f);
        g.setColour(palette.muted);
        g.setFont(workspace::font(10.5f));
        const auto labelText = msRemaining > 0.0
            ? "WINDOW: " + juce::String(msRemaining / 1000.0, 1) + "s"
            : juce::String("WINDOW: READY");
        g.drawText(labelText, barArea.removeFromTop(12.0f).toNearestInt(), juce::Justification::centred, false);

        auto track = barArea.withHeight(4.0f).translated(0.0f, 2.0f);
        g.setColour(palette.background);
        g.fillRoundedRectangle(track, 2.0f);
        if (timeoutProgress > 0.0)
        {
            g.setColour(palette.accent);
            g.fillRoundedRectangle(track.withWidth(track.getWidth() * static_cast<float>(timeoutProgress)), 2.0f);
        }
    }
};

struct TempoTapperComponent::IntervalGraph final : public juce::Component
{
    std::vector<double> intervals;
    double meanMs { 0.0 };

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(palette.canvas);
        g.fillRoundedRectangle(bounds, 8.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(bounds, 8.0f, 1.0f);

        auto header = bounds.reduced(10.0f, 6.0f).removeFromTop(16.0f);
        g.setColour(palette.muted);
        g.setFont(workspace::font(10.5f, juce::Font::bold));
        g.drawText("INTER-TAP INTERVALS (LAST 10 SAMPLES)", header.toNearestInt(), juce::Justification::centredLeft, false);
        g.drawText("Window: " + juce::String(static_cast<int>(intervals.size())) + "/10",
                   header.toNearestInt(), juce::Justification::centredRight, false);

        const auto plot = bounds.reduced(10.0f, 6.0f).withTrimmedTop(22.0f);
        const float slotWidth = plot.getWidth() / static_cast<float>(engine::TempoTapper::maxIntervals);

        if (intervals.empty() || meanMs <= 0.0)
        {
            for (std::size_t i = 0; i < engine::TempoTapper::maxIntervals; ++i)
            {
                const float x = plot.getX() + static_cast<float>(i) * slotWidth + 3.0f;
                const float w = std::max(4.0f, slotWidth - 6.0f);
                g.setColour(palette.line.withAlpha(0.45f));
                g.fillRoundedRectangle(x, plot.getBottom() - 4.0f, w, 4.0f, 1.5f);
            }
            return;
        }

        const double minScale = std::max(80.0, meanMs * 0.65);
        const double maxScale = std::max(minScale + 100.0, meanMs * 1.35);
        const auto toY = [&](double val)
        {
            const double norm = std::clamp((val - minScale) / (maxScale - minScale), 0.05, 0.95);
            return plot.getBottom() - static_cast<float>(norm) * (plot.getHeight() - 14.0f);
        };

        for (std::size_t i = 0; i < engine::TempoTapper::maxIntervals; ++i)
        {
            const float x = plot.getX() + static_cast<float>(i) * slotWidth + 3.0f;
            const float w = std::max(4.0f, slotWidth - 6.0f);
            if (i < intervals.size())
            {
                const float y = toY(intervals[i]);
                const float h = std::max(4.0f, plot.getBottom() - y);
                const bool latest = (i + 1 == intervals.size());
                g.setColour((latest ? palette.accent : palette.audio).withAlpha(latest ? 0.85f : 0.55f));
                g.fillRoundedRectangle(x, y, w, h, 2.0f);
                g.setColour(palette.muted);
                g.setFont(workspace::font(9.5f));
                g.drawText(juce::String(std::llround(intervals[i])),
                           juce::Rectangle<float>(x - 2.0f, y - 13.0f, w + 4.0f, 12.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }
            else
            {
                g.setColour(palette.line.withAlpha(0.35f));
                g.fillRoundedRectangle(x, plot.getBottom() - 4.0f, w, 4.0f, 1.5f);
            }
        }

        const float meanY = toY(meanMs);
        g.setColour(palette.accent);
        const float dashes[] { 4.0f, 3.0f };
        g.drawDashedLine({ plot.getX(), meanY, plot.getRight(), meanY }, dashes, 2, 1.2f);
    }
};

struct TempoTapperComponent::NudgeButton final : public juce::TextButton
{
    std::function<void(bool active)> onHoldChanged;

    explicit NudgeButton(const juce::String& label) : TextButton(label) {}

    void mouseDown(const juce::MouseEvent& e) override
    {
        juce::TextButton::mouseDown(e);
        setToggleState(true, juce::dontSendNotification);
        if (onHoldChanged)
            onHoldChanged(true);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        juce::TextButton::mouseUp(e);
        setToggleState(false, juce::dontSendNotification);
        if (onHoldChanged)
            onHoldChanged(false);
    }
};

TempoTapperComponent::TempoTapperComponent(double initialBpm)
    : tapper(initialBpm),
      tapPad(std::make_unique<TapPad>()),
      intervalGraph(std::make_unique<IntervalGraph>()),
      nudgeDownButton(std::make_unique<NudgeButton>("- Nudge (-2%)")),
      nudgeUpButton(std::make_unique<NudgeButton>("Nudge + (+2%)"))
{
    setWantsKeyboardFocus(true);

    addAndMakeVisible(*tapPad);
    addAndMakeVisible(*intervalGraph);
    addAndMakeVisible(*nudgeDownButton);
    addAndMakeVisible(*nudgeUpButton);

    for (auto* control : std::initializer_list<juce::Component*> {
         &resetButton, &roundButton, &applyNowButton, &applyToggle, &muteToggle, &syncToggle,
         &detectedBpmLabel, &modeBadgeLabel, &hintLabel,
         &tapCountTitle, &lastDeltaTitle, &meanDeltaTitle, &jitterTitle,
         &tapCountValue, &lastDeltaValue, &meanDeltaValue, &jitterValue })
        addAndMakeVisible(*control);

    tapPad->onTap = [this] { triggerTap(); };

    nudgeDownButton->setTooltip("Hold to momentarily slow tempo by -2.0%");
    nudgeDownButton->onHoldChanged = [this](bool active)
    {
        activeNudge = active ? 0.98 : 1.0;
        if (onNudgeChanged)
            onNudgeChanged(activeNudge);
    };

    nudgeUpButton->setTooltip("Hold to momentarily speed up tempo by +2.0%");
    nudgeUpButton->onHoldChanged = [this](bool active)
    {
        activeNudge = active ? 1.02 : 1.0;
        if (onNudgeChanged)
            onNudgeChanged(activeNudge);
    };

    resetButton.setTooltip("Clear the tap interval history buffer");
    resetButton.onClick = [this]
    {
        tapper.reset();
        updateReadouts(tapper.stats(engine::TempoTapper::monotonicMs()));
    };

    roundButton.setTooltip("Snap detected BPM to nearest whole integer");
    roundButton.onClick = [this]
    {
        const double rounded = tapper.roundDetectedBpm();
        if (tapper.isApplyAuto() && onApplyBpm)
            onApplyBpm(rounded);
        updateReadouts(tapper.stats(engine::TempoTapper::monotonicMs()));
    };

    applyNowButton.setTooltip("Apply detected BPM to the project");
    applyNowButton.onClick = [this]
    {
        if (onApplyBpm)
            onApplyBpm(tapper.getDetectedBpm());
    };

    applyToggle.setClickingTogglesState(true);
    applyToggle.setToggleState(true, juce::dontSendNotification);
    applyToggle.setTooltip("Automatically apply tapped BPM from tap #2 onward");
    applyToggle.onClick = [this]
    {
        tapper.setApplyAuto(applyToggle.getToggleState());
        updateReadouts(tapper.stats(engine::TempoTapper::monotonicMs()));
    };

    muteToggle.setClickingTogglesState(true);
    muteToggle.setTooltip("Mute audible feedback while tapping along to external audio");
    muteToggle.onClick = [this] { tapper.setMuted(muteToggle.getToggleState()); };

    syncToggle.setClickingTogglesState(true);
    syncToggle.setTooltip("Re-anchor running metronome Beat 1 phase to each tap");
    syncToggle.onClick = [this] { tapper.setSyncPhase(syncToggle.getToggleState()); };

    detectedBpmLabel.setFont(workspace::font(26.0f, juce::Font::bold));
    detectedBpmLabel.setJustificationType(juce::Justification::centredLeft);

    modeBadgeLabel.setFont(workspace::font(11.0f, juce::Font::bold));
    modeBadgeLabel.setJustificationType(juce::Justification::centredRight);

    hintLabel.setFont(workspace::font(11.5f));
    for (auto* title : { &tapCountTitle, &lastDeltaTitle, &meanDeltaTitle, &jitterTitle })
        title->setFont(workspace::font(10.0f, juce::Font::bold));
    for (auto* val : { &tapCountValue, &lastDeltaValue, &meanDeltaValue, &jitterValue })
        val->setFont(workspace::font(15.0f, juce::Font::bold));

    updateReadouts(tapper.stats(engine::TempoTapper::monotonicMs()));
    setSize(680, 390);
    startTimerHz(30);
}

TempoTapperComponent::~TempoTapperComponent()
{
    stopTimer();
    releaseNudge();
}

void TempoTapperComponent::releaseNudge()
{
    if (activeNudge != 1.0)
    {
        activeNudge = 1.0;
        nudgeDownButton->setToggleState(false, juce::dontSendNotification);
        nudgeUpButton->setToggleState(false, juce::dontSendNotification);
        if (onNudgeChanged)
            onNudgeChanged(1.0);
    }
}

void TempoTapperComponent::setCurrentProjectBpm(double bpm)
{
    if (!tapper.stats(engine::TempoTapper::monotonicMs()).hasValidEstimate)
    {
        tapper.setDetectedBpm(bpm);
        updateReadouts(tapper.stats(engine::TempoTapper::monotonicMs()));
    }
}

void TempoTapperComponent::triggerTap()
{
    const auto stats = tapper.tapNow();
    tapPad->ripple = 0.0;
    rippleProgress = 0.0;

    if (!tapper.isMuted() && onTapFeedback)
    {
        const bool isGroupAccent = ((stats.totalTaps - 1) % 4) == 0;
        onTapFeedback(isGroupAccent);
    }

    if (stats.hasValidEstimate && tapper.isApplyAuto() && onApplyBpm)
        onApplyBpm(stats.detectedBpm);

    if (tapper.isSyncPhase() && onSyncPhase)
        onSyncPhase();

    updateReadouts(stats);
}

void TempoTapperComponent::timerCallback()
{
    const double now = engine::TempoTapper::monotonicMs();
    const bool timedOut = tapper.checkTimeout(now);
    const auto stats = tapper.stats(now);

    if (tapPad->ripple < 1.0)
    {
        tapPad->ripple = std::min(1.0, tapPad->ripple + 0.08);
        tapPad->repaint();
    }

    const double pct = stats.msUntilReset / engine::TempoTapper::timeoutMs;
    if (timedOut || std::abs(tapPad->timeoutProgress - pct) > 0.005 || tapPad->msRemaining != stats.msUntilReset)
    {
        tapPad->timeoutProgress = pct;
        tapPad->msRemaining = stats.msUntilReset;
        if (timedOut)
            updateReadouts(stats);
        else
            tapPad->repaint();
    }
}

void TempoTapperComponent::updateReadouts(const engine::TempoTapStats& stats)
{
    const auto& palette = workspace::colours(*this);
    detectedBpmLabel.setColour(juce::Label::textColourId, palette.accent);
    detectedBpmLabel.setText(juce::String(stats.detectedBpm, 3) + " BPM", juce::dontSendNotification);
    roundButton.setButtonText("Round -> " + juce::String(static_cast<int>(std::llround(stats.detectedBpm))));

    const bool autoApply = tapper.isApplyAuto();
    modeBadgeLabel.setColour(juce::Label::textColourId, autoApply ? palette.signal : palette.accent);
    modeBadgeLabel.setText(autoApply ? "LIVE APPLY" : "PREVIEW", juce::dontSendNotification);
    applyNowButton.setVisible(!autoApply);
    hintLabel.setColour(juce::Label::textColourId, palette.muted);
    hintLabel.setText(autoApply
        ? "Apply ON: Tapping updates project tempo immediately from tap #2."
        : "Apply OFF: Previewing tapped tempo; click Apply BPM to commit.",
        juce::dontSendNotification);

    for (auto* title : { &tapCountTitle, &lastDeltaTitle, &meanDeltaTitle, &jitterTitle })
        title->setColour(juce::Label::textColourId, palette.muted);
    tapCountValue.setColour(juce::Label::textColourId, palette.text);
    lastDeltaValue.setColour(juce::Label::textColourId, palette.accent);
    meanDeltaValue.setColour(juce::Label::textColourId, palette.audio);
    jitterValue.setColour(juce::Label::textColourId, palette.signal);

    tapCountValue.setText(juce::String(stats.totalTaps) + (stats.totalTaps == 1 ? " tap" : " taps"),
                          juce::dontSendNotification);
    lastDeltaValue.setText(stats.lastDeltaMs > 0.0 ? juce::String(stats.lastDeltaMs, 1) + " ms" : "-- ms",
                           juce::dontSendNotification);
    meanDeltaValue.setText(stats.meanDeltaMs > 0.0 ? juce::String(stats.meanDeltaMs, 1) + " ms" : "-- ms",
                           juce::dontSendNotification);
    jitterValue.setText(juce::String(stats.jitterStdDevMs, 1) + " ms", juce::dontSendNotification);

    tapPad->tapCount = stats.totalTaps;
    tapPad->msRemaining = stats.msUntilReset;
    tapPad->timeoutProgress = stats.msUntilReset / engine::TempoTapper::timeoutMs;
    tapPad->repaint();

    intervalGraph->intervals = stats.recentIntervalsMs;
    intervalGraph->meanMs = stats.meanDeltaMs;
    intervalGraph->repaint();
}

bool TempoTapperComponent::keyPressed(const juce::KeyPress& key)
{
    if (!key.getModifiers().isAnyModifierKeyDown()
        && (key.isKeyCode('T') || key.isKeyCode('t') || key.isKeyCode(juce::KeyPress::returnKey)))
    {
        triggerTap();
        return true;
    }
    return false;
}

void TempoTapperComponent::paint(juce::Graphics& g)
{
    const auto& palette = workspace::colours(*this);
    g.fillAll(palette.background);

    auto area = getLocalBounds().reduced(12);
    auto left = area.removeFromLeft(250);
    juce::ignoreUnused(left);
    area.removeFromLeft(12);

    auto topCard = area.removeFromTop(98);
    g.setColour(palette.panel);
    g.fillRoundedRectangle(topCard.toFloat(), 8.0f);
    g.setColour(palette.line);
    g.drawRoundedRectangle(topCard.toFloat().reduced(0.5f), 8.0f, 1.0f);

    area.removeFromTop(10);
    auto statsRow = area.removeFromTop(54);
    const int cardW = (statsRow.getWidth() - 18) / 4;
    for (int i = 0; i < 4; ++i)
    {
        auto card = statsRow.removeFromLeft(cardW);
        g.setColour(palette.panel);
        g.fillRoundedRectangle(card.toFloat(), 6.0f);
        g.setColour(palette.line);
        g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 6.0f, 1.0f);
        statsRow.removeFromLeft(6);
    }
}

void TempoTapperComponent::resized()
{
    auto area = getLocalBounds().reduced(12);
    auto left = area.removeFromLeft(250);
    auto bottomButtons = left.removeFromBottom(36);
    left.removeFromBottom(8);
    tapPad->setBounds(left);

    const int btnW = (bottomButtons.getWidth() - 10) / 3;
    nudgeDownButton->setBounds(bottomButtons.removeFromLeft(btnW));
    bottomButtons.removeFromLeft(5);
    nudgeUpButton->setBounds(bottomButtons.removeFromLeft(btnW));
    bottomButtons.removeFromLeft(5);
    resetButton.setBounds(bottomButtons);

    area.removeFromLeft(12);
    auto topCard = area.removeFromTop(98).reduced(10, 8);
    auto headerRow = topCard.removeFromTop(18);
    modeBadgeLabel.setBounds(headerRow.removeFromRight(90));
    hintLabel.setBounds(headerRow);

    auto bpmRow = topCard.removeFromTop(38);
    detectedBpmLabel.setBounds(bpmRow.removeFromLeft(195));
    if (applyNowButton.isVisible())
    {
        applyNowButton.setBounds(bpmRow.removeFromRight(88).reduced(0, 4));
        bpmRow.removeFromRight(6);
    }
    roundButton.setBounds(bpmRow.removeFromRight(96).reduced(0, 4));

    topCard.removeFromTop(4);
    auto flagsRow = topCard;
    const int flagW = (flagsRow.getWidth() - 12) / 3;
    applyToggle.setBounds(flagsRow.removeFromLeft(flagW));
    flagsRow.removeFromLeft(6);
    muteToggle.setBounds(flagsRow.removeFromLeft(flagW));
    flagsRow.removeFromLeft(6);
    syncToggle.setBounds(flagsRow);

    area.removeFromTop(10);
    auto statsRow = area.removeFromTop(54);
    const int cardW = (statsRow.getWidth() - 18) / 4;
    const std::array<std::pair<juce::Label*, juce::Label*>, 4> statLabels {{
        { &tapCountTitle, &tapCountValue },
        { &lastDeltaTitle, &lastDeltaValue },
        { &meanDeltaTitle, &meanDeltaValue },
        { &jitterTitle, &jitterValue }
    }};
    for (int i = 0; i < 4; ++i)
    {
        auto card = statsRow.removeFromLeft(cardW).reduced(8, 6);
        statLabels[static_cast<std::size_t>(i)].first->setBounds(card.removeFromTop(14));
        statLabels[static_cast<std::size_t>(i)].second->setBounds(card);
        statsRow.removeFromLeft(6);
    }

    area.removeFromTop(10);
    intervalGraph->setBounds(area);
}

TempoTapperWindow::TempoTapperWindow(double initialBpm)
    : DocumentWindow("Tempo Tapper (Ctrl+F5)", workspace::palettes.front().background, closeButton, false)
{
    auto panel = std::make_unique<TempoTapperComponent>(initialBpm);
    content = panel.get();
    setContentOwned(panel.release(), true);
    setUsingNativeTitleBar(true);
    setResizable(false, false);
    addToDesktop();
}

TempoTapperWindow::~TempoTapperWindow() = default;

void TempoTapperWindow::closeButtonPressed()
{
    content->releaseNudge();
    setVisible(false);
}

void TempoTapperWindow::activeWindowStatusChanged()
{
    if (!isActiveWindow())
        content->releaseNudge();
}

bool TempoTapperWindow::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        closeButtonPressed();
        return true;
    }
    if (content->keyPressed(key))
        return true;
    return onShortcut && onShortcut(key);
}

} // namespace musika::ui
