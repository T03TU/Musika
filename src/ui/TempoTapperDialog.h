// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/TempoTapper.h"
#include "WorkspaceTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace musika::ui
{

class TempoTapperComponent final : public juce::Component, private juce::Timer
{
public:
    explicit TempoTapperComponent(double initialBpm);
    ~TempoTapperComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    void setCurrentProjectBpm(double bpm);
    void releaseNudge();

    std::function<void(bool downbeat)> onTapFeedback;
    std::function<void(double bpm)> onApplyBpm;
    std::function<void()> onSyncPhase;
    std::function<void(double factor)> onNudgeChanged;

private:
    struct TapPad;
    struct IntervalGraph;
    struct NudgeButton;

    void timerCallback() override;
    void triggerTap();
    void updateReadouts(const engine::TempoTapStats& stats);

    engine::TempoTapper tapper;
    std::unique_ptr<TapPad> tapPad;
    std::unique_ptr<IntervalGraph> intervalGraph;
    std::unique_ptr<NudgeButton> nudgeDownButton;
    std::unique_ptr<NudgeButton> nudgeUpButton;
    juce::TextButton resetButton { "Reset" };
    juce::TextButton roundButton { "Round" };
    juce::TextButton applyNowButton { "Apply BPM" };
    juce::TextButton applyToggle { "Apply" };
    juce::TextButton muteToggle { "Mute" };
    juce::TextButton syncToggle { "Sync" };

    juce::Label detectedBpmLabel;
    juce::Label modeBadgeLabel;
    juce::Label hintLabel;
    juce::Label tapCountValue, lastDeltaValue, meanDeltaValue, jitterValue;
    juce::Label tapCountTitle { {}, "TAP COUNT" },
                lastDeltaTitle { {}, "LAST DELTA" },
                meanDeltaTitle { {}, "AVG DELTA" },
                jitterTitle { {}, "JITTER (SD)" };

    double activeNudge { 1.0 };
    double rippleProgress { 1.0 };
};

class TempoTapperWindow final : public juce::DocumentWindow
{
public:
    explicit TempoTapperWindow(double initialBpm);
    ~TempoTapperWindow() override;

    void closeButtonPressed() override;
    void activeWindowStatusChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;

    TempoTapperComponent& component() noexcept { return *content; }
    std::function<bool(const juce::KeyPress&)> onShortcut;

private:
    TempoTapperComponent* content {};
};

} // namespace musika::ui
