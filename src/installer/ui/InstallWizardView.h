// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include "../InstallEngine.h"
#include <atomic>
#include <memory>
#include <thread>

namespace musika::installer::ui
{

class InstallWizardView final : public juce::Component
{
public:
    explicit InstallWizardView(WizardHost host);
    ~InstallWizardView() override;

    void reset();
    void setAnimPhase(double phase);

    int stepIndex() const noexcept { return step_; }
    static constexpr int stepCount() noexcept { return 5; }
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
    void startInstall();
    void loadLicenseText();
    void browseFolder(juce::TextEditor& target, const juce::String& title);
    void refreshDiskMetrics();
    void paintWelcome(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintLicense(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintOptions(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const;

    WizardHost host_;
    int step_ { 0 };
    double animPhase_ { 0.0 };

    // Step 1: License
    juce::TextEditor licenseEditor_;
    StudioCheckBox acceptLicenseCheck_ { "I have read and accept the GNU AGPL-3.0-or-later license terms", Theme::cyan };

    // Step 2: Options
    juce::TextEditor installDirEditor_;
    juce::TextEditor userDataDirEditor_;
    StudioButton browseInstallBtn_ { "Browse...", StudioButton::Variant::secondary };
    StudioButton browseUserDataBtn_ { "Browse...", StudioButton::Variant::secondary };
    StudioCheckBox demosCheck_ { "Demo Projects (Midnight Ballroom, Pixel Plains, Voidquake)", Theme::cyan };
    StudioCheckBox desktopShortcutCheck_ { "Create Desktop Shortcut", Theme::cyan };
    StudioCheckBox fileAssocCheck_ { "Associate .musika Project Files", Theme::cyan };
    std::int64_t availDiskBytes_ { -1 };
    bool userDataCloudSynced_ { false };
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Step 3: Live Progress
    StudioButton pauseBtn_ { "Pause", StudioButton::Variant::secondary };
    LogDrawerComponent logDrawer_;
    ProgressEvent progress_;
    juce::StringArray stageLabels_;
    bool installFailed_ { false };
    bool installCancelled_ { false };
    juce::String failureMessage_;

    // Step 4: Complete
    StudioCheckBox launchCheck_ { "Launch Musika now", Theme::lime };
    StudioCheckBox userGuideCheck_ { "Open User Guide", Theme::cyan };
    InstallSummary summary_;

    // Worker state
    std::atomic<bool> running_ { false };
    std::atomic<bool> cancelRequested_ { false };
    std::atomic<bool> paused_ { false };
    std::jthread worker_;
};

} // namespace musika::installer::ui
