// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include "../InstallEngine.h"
#include <atomic>
#include <thread>
#include <vector>

namespace musika::installer::ui
{

class RepairWizardView final : public juce::Component
{
public:
    explicit RepairWizardView(WizardHost host);
    ~RepairWizardView() override;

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
    class DiagnosticTableComponent final : public juce::Component
    {
    public:
        void setEntries(std::vector<DiagnosticEntry> items);
        void clear();
        int getDesiredHeight() const noexcept;
        void paint(juce::Graphics& g) override;

    private:
        std::vector<DiagnosticEntry> entries_;
    };

    void updateVisibility();
    void startRepair();
    void paintScope(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const;

    WizardHost host_;
    int step_ { 0 };
    double animPhase_ { 0.0 };

    // Step 0: Scope
    StudioCheckBox coreCheck_ { "Verify & restore core binaries via SHA-256", Theme::amber };
    StudioCheckBox assocCheck_ { "Re-register .musika file associations & shortcuts", Theme::amber };
    StudioCheckBox cacheCheck_ { "Rebuild Browser & VST3 plugin cache", Theme::amber };
    StudioCheckBox demosCheck_ { "Restore missing demo projects", Theme::amber };

    // Step 1: Scanning & Repairing
    juce::Viewport diagViewport_;
    DiagnosticTableComponent diagTable_;
    std::vector<DiagnosticEntry> diagnostics_;
    LogDrawerComponent logDrawer_;
    ProgressEvent progress_;
    bool repairFailed_ { false };
    bool repairCancelled_ { false };
    juce::String failureMessage_;

    // Step 2: Complete
    InstallSummary summary_;

    std::atomic<bool> running_ { false };
    std::atomic<bool> cancelRequested_ { false };
    std::jthread worker_;
};

} // namespace musika::installer::ui
