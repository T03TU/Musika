// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include "HubView.h"
#include "InstallWizardView.h"
#include "UpdateWizardView.h"
#include "RepairWizardView.h"
#include "UninstallWizardView.h"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace musika::installer::ui
{

// Root content component inside SetupWindow: renders the 44px custom title bar,
// ambient sine waves, 236px sidebar, active wizard view, 62px footer, and native modals.
class SetupShellComponent final : public juce::Component,
                                  private juce::Timer
{
public:
    explicit SetupShellComponent(SetupMode initialMode,
                                 std::function<void()> onMinimize,
                                 std::function<void()> onClose,
                                 bool isTempCopy = false);
    ~SetupShellComponent() override;

    void switchMode(SetupMode mode, bool allowSelfRelaunch = true);
    bool isBusy() const;
    void handleCloseAttempt();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    enum class ModalKind { none, confirm, fileLock, error };

    void timerCallback() override;
    void loadBrandImage();
    void refreshSystemState();
    void startGitHubCheck();
    void updateFooter();
    void showConfirmModal(const juce::String& title,
                          const juce::String& body,
                          const juce::String& confirmLabel,
                          StudioButton::Variant variant,
                          std::function<void()> onConfirm);
    void showErrorModal(const juce::String& title, const juce::String& detail);
    FileLockChoice requestFileLockModal(const juce::File& lockedFile, const juce::String& reason);
    void closeModal(bool invokeConfirm = false);
    void resolveFileLockModal(FileLockChoice choice);
    void layoutModalButtons();
    void paintSidebar(juce::Graphics& g, juce::Rectangle<float> sb) const;
    void paintTitleBar(juce::Graphics& g, juce::Rectangle<float> tb) const;
    void paintFooter(juce::Graphics& g, juce::Rectangle<float> ft) const;
    WizardHost makeHost();
    juce::String activeModeLabel() const;
    juce::Colour activeModeAccent() const;
    juce::StringArray activeStepLabels() const;
    int activeStepIndex() const;

    class ModalOverlayComponent final : public juce::Component
    {
    public:
        ModalOverlayComponent(SetupShellComponent& owner);
        void paint(juce::Graphics& g) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent&) override {}
        bool keyPressed(const juce::KeyPress& key) override;

        StudioButton primaryBtn   { "Confirm", StudioButton::Variant::primary };
        StudioButton secondaryBtn { "Cancel", StudioButton::Variant::secondary };
        StudioButton tertiaryBtn  { "Skip File", StudioButton::Variant::secondary };

    private:
        SetupShellComponent& owner_;
    };

    std::function<void()> onMinimize_;
    std::function<void()> onClose_;
    juce::ComponentDragger dragger_;
    bool draggingTitleBar_ { false };

    SetupLookAndFeel lookAndFeel_;
    juce::Image brandImage_;
    double animPhase_ { 0.0 };
    double lastTickMs_ { 0.0 };

    SetupMode activeMode_ { SetupMode::hub };
    bool isTempCopy_ { false };
    InstalledState installedState_;
    std::int64_t availDiskBytes_ { -1 };
    bool hasPayload_ { false };

    // Async GitHub release check
    std::optional<ReleaseInfo> latestRelease_;
    juce::String releaseError_;
    std::atomic<bool> checkingRelease_ { false };
    std::jthread releaseThread_;

    // Title bar buttons
    StudioButton minBtn_ { juce::String::fromUTF8("\xe2\x80\x94"), StudioButton::Variant::ghost };
    StudioButton closeBtn_ { juce::String::fromUTF8("\xc3\x97"), StudioButton::Variant::ghost };

    // Footer buttons
    StudioButton backBtn_ { "Back", StudioButton::Variant::secondary };
    StudioButton nextBtn_ { "Continue", StudioButton::Variant::primary };
    FooterState footerState_;

    // Views
    std::unique_ptr<HubView> hubView_;
    std::unique_ptr<InstallWizardView> installView_;
    std::unique_ptr<UpdateWizardView> updateView_;
    std::unique_ptr<RepairWizardView> repairView_;
    std::unique_ptr<UninstallWizardView> uninstallView_;

    // Modal state
    ModalKind modalKind_ { ModalKind::none };
    juce::String modalTitle_;
    juce::String modalBody_;
    juce::String modalDetail_;
    std::function<void()> modalConfirmCb_;
    std::unique_ptr<ModalOverlayComponent> modalOverlay_;

    // Thread-safe File-Lock bridge
    std::mutex lockMutex_;
    std::condition_variable lockCv_;
    bool lockPending_ { false };
    bool lockShuttingDown_ { false };
    FileLockChoice lockResult_ { FileLockChoice::cancel };
};

// Top-level 900x600 rounded borderless native window hosting SetupShellComponent.
class SetupWindow final : public juce::DocumentWindow
{
public:
    explicit SetupWindow(SetupMode initialMode, bool isTempCopy = false);
    ~SetupWindow() override;

    void closeButtonPressed() override;
    void applyWin11RoundedCorners();

private:
    SetupShellComponent* shell_ { nullptr };
};

} // namespace musika::installer::ui
