// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include "../InstallEngine.h"
#include <atomic>
#include <thread>

namespace musika::installer::ui
{

class UpdateWizardView final : public juce::Component
{
public:
    explicit UpdateWizardView(WizardHost host);
    ~UpdateWizardView() override;

    void reset();
    void refreshFromHost();
    void setAnimPhase(double phase);

    int stepIndex() const noexcept { return step_; }
    static constexpr int stepCount() noexcept { return 4; }
    static juce::StringArray stepLabels();

    FooterState getFooterState() const;
    void onBack();
    void onNext();
    bool isBusy() const noexcept { return running_.load(); }
    void requestCancel();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void updateVisibility();
    void runPreFlight();
    void startUpdate();
    void paintChangelog(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintPreFlight(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const;

    WizardHost host_;
    int step_ { 0 };
    double animPhase_ { 0.0 };

    // Step 0: Changelog & options
    StudioCheckBox backupCheck_ { "Back up settings & presets before updating", Theme::lime };
    StudioButton openReleaseBtn_ { "Open on GitHub", StudioButton::Variant::secondary };
    StudioButton retryCheckBtn_ { "Retry", StudioButton::Variant::primary };

    // Step 1: Pre-flight
    StudioButton recheckBtn_ { "Re-run Checks", StudioButton::Variant::secondary };
    PreFlightReport preFlight_;

    // Step 2: Live Updating
    StudioButton pauseBtn_ { "Pause", StudioButton::Variant::secondary };
    LogDrawerComponent logDrawer_;
    ProgressEvent progress_;
    juce::StringArray stageLabels_;
    bool updateFailed_ { false };
    bool updateCancelled_ { false };
    juce::String failureMessage_;

    // Step 3: Complete
    StudioCheckBox launchCheck_ { "Launch Musika now", Theme::lime };
    InstallSummary summary_;

    std::atomic<bool> running_ { false };
    std::atomic<bool> cancelRequested_ { false };
    std::atomic<bool> paused_ { false };
    std::jthread worker_;
};

} // namespace musika::installer::ui
