// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include "../InstallEngine.h"
#include <atomic>
#include <thread>

namespace musika::installer::ui
{

class UninstallWizardView final : public juce::Component
{
public:
    explicit UninstallWizardView(WizardHost host);
    ~UninstallWizardView() override;

    void reset();
    void setAnimPhase(double phase);

    int stepIndex() const noexcept { return step_; }
    static constexpr int stepCount() noexcept { return 3; }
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
    void recalculateFreedSize();
    void startUninstall();
    void paintOptions(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const;

    WizardHost host_;
    int step_ { 0 };
    double animPhase_ { 0.0 };

    // Step 0: Removal options
    StudioCheckBox keepUserDataCheck_ { "Keep User Projects, Recorded Audio & Custom Presets (Recommended)", Theme::lime };
    StudioCheckBox removePrefsCheck_ { "Remove App Preferences & Plugin Cache (%APPDATA%\\Musika)", Theme::coral };
    StudioCheckBox removeShortcutsCheck_ { "Remove Start Menu & Desktop Shortcuts", Theme::coral };
    StudioCheckBox removeAssocCheck_ { "Unregister .musika File Associations", Theme::coral };
    std::int64_t estimatedFreedBytes_ { 0 };

    // Step 1: Progress
    LogDrawerComponent logDrawer_;
    ProgressEvent progress_;
    juce::StringArray stageLabels_;
    bool uninstallFailed_ { false };
    bool uninstallCancelled_ { false };
    juce::String failureMessage_;

    // Step 2: Complete
    InstallSummary summary_;
    bool keptUserDataResult_ { true };

    std::atomic<bool> running_ { false };
    std::atomic<bool> cancelRequested_ { false };
    std::jthread worker_;
};

} // namespace musika::installer::ui
