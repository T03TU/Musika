// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "SetupWindow.h"
#include "../PayloadArchive.h"
#include "MusikaInstallerBranding.h"

#ifdef _WIN32
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #ifndef DWMWA_WINDOW_CORNER_PREFERENCE
  #define DWMWA_WINDOW_CORNER_PREFERENCE 33
 #endif
 #ifndef DWMWCP_ROUND
  #define DWMWCP_ROUND 2
 #endif
#endif

namespace musika::installer::ui
{

SetupShellComponent::SetupShellComponent(SetupMode initialMode,
                                         std::function<void()> onMinimize,
                                         std::function<void()> onClose,
                                         bool isTempCopy)
    : onMinimize_(std::move(onMinimize)),
      onClose_(std::move(onClose)),
      activeMode_(initialMode),
      isTempCopy_(isTempCopy)
{
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);
    setOpaque(true);

    loadBrandImage();
    hasPayload_ = PayloadArchive::hasEmbeddedPayload(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile));
    refreshSystemState();

    minBtn_.onClick = [this] { if (onMinimize_) onMinimize_(); };
    closeBtn_.onClick = [this] { handleCloseAttempt(); };
    addAndMakeVisible(minBtn_);
    addAndMakeVisible(closeBtn_);

    backBtn_.onClick = [this]
    {
        if (modalKind_ != ModalKind::none) return;
        switch (activeMode_)
        {
            case SetupMode::hub:       hubView_->onBack(); break;
            case SetupMode::install:   installView_->onBack(); break;
            case SetupMode::update:    updateView_->onBack(); break;
            case SetupMode::repair:    repairView_->onBack(); break;
            case SetupMode::uninstall: uninstallView_->onBack(); break;
        }
    };
    nextBtn_.onClick = [this]
    {
        if (modalKind_ != ModalKind::none) return;
        switch (activeMode_)
        {
            case SetupMode::hub:       hubView_->onNext(); break;
            case SetupMode::install:   installView_->onNext(); break;
            case SetupMode::update:    updateView_->onNext(); break;
            case SetupMode::repair:    repairView_->onNext(); break;
            case SetupMode::uninstall: uninstallView_->onNext(); break;
        }
    };
    addAndMakeVisible(backBtn_);
    addAndMakeVisible(nextBtn_);

    auto host = makeHost();
    hubView_       = std::make_unique<HubView>(host);
    installView_   = std::make_unique<InstallWizardView>(host);
    updateView_    = std::make_unique<UpdateWizardView>(host);
    repairView_    = std::make_unique<RepairWizardView>(host);
    uninstallView_ = std::make_unique<UninstallWizardView>(host);

    addChildComponent(*hubView_);
    addChildComponent(*installView_);
    addChildComponent(*updateView_);
    addChildComponent(*repairView_);
    addChildComponent(*uninstallView_);

    // Dedicated modal overlay rendered on top of all child components
    modalOverlay_ = std::make_unique<ModalOverlayComponent>(*this);
    modalOverlay_->primaryBtn.onClick = [this]
    {
        if (modalKind_ == ModalKind::fileLock)
            resolveFileLockModal(FileLockChoice::retry);
        else
            closeModal(true);
    };
    modalOverlay_->secondaryBtn.onClick = [this]
    {
        if (modalKind_ == ModalKind::fileLock)
            resolveFileLockModal(FileLockChoice::cancel);
        else
            closeModal(false);
    };
    modalOverlay_->tertiaryBtn.onClick = [this]
    {
        if (modalKind_ == ModalKind::fileLock)
            resolveFileLockModal(FileLockChoice::skip);
    };
    addChildComponent(*modalOverlay_);

    setSize(Theme::windowWidth, Theme::windowHeight);
    switchMode(initialMode, false);
    startGitHubCheck();

    lastTickMs_ = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(45);
}

SetupShellComponent::~SetupShellComponent()
{
    stopTimer();
    {
        std::lock_guard<std::mutex> lk(lockMutex_);
        lockShuttingDown_ = true;
        lockPending_ = false;
        lockResult_ = FileLockChoice::cancel;
    }
    lockCv_.notify_all();

    if (releaseThread_.joinable())
        releaseThread_.join();

    hubView_.reset();
    installView_.reset();
    updateView_.reset();
    repairView_.reset();
    uninstallView_.reset();
    modalOverlay_.reset();
    setLookAndFeel(nullptr);
}

WizardHost SetupShellComponent::makeHost()
{
    WizardHost h;
    h.onStateChanged = [this] { updateFooter(); repaint(); };
    h.onSwitchMode = [this](SetupMode m) { switchMode(m); };
    h.onRefreshSystemState = [this] { refreshSystemState(); };
    h.onRequestClose = [this] { if (onClose_) onClose_(); };
    h.onShowConfirm = [this](const juce::String& title, const juce::String& body,
                             const juce::String& label, StudioButton::Variant v,
                             std::function<void()> cb)
    {
        showConfirmModal(title, body, label, v, std::move(cb));
    };
    h.onShowError = [this](const juce::String& title, const juce::String& detail)
    {
        showErrorModal(title, detail);
    };
    h.onRequestFileLock = [this](const juce::File& f, const juce::String& reason)
    {
        return requestFileLockModal(f, reason);
    };
    h.getInstalledState = [this]() -> const InstalledState& { return installedState_; };
    h.getLatestRelease = [this]() -> const std::optional<ReleaseInfo>& { return latestRelease_; };
    h.isCheckingRelease = [this] { return checkingRelease_.load(); };
    h.getReleaseError = [this] { return releaseError_; };
    h.onCheckForUpdates = [this] { startGitHubCheck(); };
    h.hasEmbeddedPayload = [this] { return hasPayload_; };
    return h;
}

void SetupShellComponent::loadBrandImage()
{
    if (MusikaInstallerBranding::musika_png != nullptr && MusikaInstallerBranding::musika_pngSize > 0)
    {
        brandImage_ = juce::ImageCache::getFromMemory(MusikaInstallerBranding::musika_png,
                                                      MusikaInstallerBranding::musika_pngSize);
    }
}

void SetupShellComponent::refreshSystemState()
{
    installedState_ = WindowsIntegration::detectInstalledState();
    const auto probe = installedState_.installDir.exists()
                           ? installedState_.installDir
                           : WindowsIntegration::defaultInstallDir();
    availDiskBytes_ = WindowsIntegration::availableDiskBytes(probe);
    if (hubView_) hubView_->refreshFromHost();
    if (updateView_) updateView_->refreshFromHost();
    repaint();
}

void SetupShellComponent::startGitHubCheck()
{
    if (checkingRelease_.load())
        return;

    if (releaseThread_.joinable())
        releaseThread_.join();

    checkingRelease_.store(true);
    releaseError_.clear();
    if (hubView_) hubView_->refreshFromHost();
    if (updateView_) updateView_->refreshFromHost();
    updateFooter();

    auto safeThis = juce::Component::SafePointer<SetupShellComponent>(this);
    releaseThread_ = std::jthread([safeThis]
    {
        GitHubUpdater updater;
        auto res = updater.fetchLatestRelease();

        juce::MessageManager::callAsync([safeThis, res]
        {
            if (safeThis == nullptr) return;
            safeThis->checkingRelease_.store(false);
            if (res.result.ok && res.release.has_value())
            {
                safeThis->latestRelease_ = res.release;
                safeThis->releaseError_.clear();
            }
            else if (res.rateLimited)
            {
                safeThis->releaseError_ = "Rate-limited. Try again soon.";
            }
            else if (res.offline)
            {
                safeThis->releaseError_ = "Offline - cannot reach GitHub";
            }
            else
            {
                safeThis->releaseError_ = res.result.errorMessage.isNotEmpty()
                                              ? res.result.errorMessage
                                              : "No releases found";
            }
            if (safeThis->hubView_) safeThis->hubView_->refreshFromHost();
            if (safeThis->updateView_) safeThis->updateView_->refreshFromHost();
            safeThis->updateFooter();
            safeThis->repaint();
        });
    });
}

void SetupShellComponent::switchMode(SetupMode mode, bool allowSelfRelaunch)
{
    // If launched in Hub mode from inside $INSTDIR\MusikaMaintenance.exe, relaunch
    // from a %TEMP% self-copy before entering Update or Uninstall so $INSTDIR is unlocked.
    if (allowSelfRelaunch && !isTempCopy_ && (mode == SetupMode::update || mode == SetupMode::uninstall))
    {
        const auto currentExe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        const auto instDir = installedState_.installDir;
        if (instDir.exists() && isPathWithinDirectory(currentExe, instDir))
        {
            CliOptions relaunch;
            relaunch.mode = mode;
            relaunch.modeExplicit = true;
            relaunch.installDir = instDir;
            relaunch.userDataDir = installedState_.userDataDir;
            relaunch.targetDir = instDir;
            if (WindowsIntegration::spawnSelfCopyForMaintenance(relaunch))
            {
                if (onClose_)
                    onClose_();
                return;
            }
        }
    }

    activeMode_ = mode;
    hubView_->setVisible(mode == SetupMode::hub);
    installView_->setVisible(mode == SetupMode::install);
    updateView_->setVisible(mode == SetupMode::update);
    repairView_->setVisible(mode == SetupMode::repair);
    uninstallView_->setVisible(mode == SetupMode::uninstall);

    if (mode == SetupMode::hub)       hubView_->refreshFromHost();
    if (mode == SetupMode::install)   installView_->reset();
    if (mode == SetupMode::update)    updateView_->reset();
    if (mode == SetupMode::repair)    repairView_->reset();
    if (mode == SetupMode::uninstall) uninstallView_->reset();

    resized();
    updateFooter();
    repaint();
}

bool SetupShellComponent::isBusy() const
{
    return (installView_ && installView_->isBusy())
        || (updateView_ && updateView_->isBusy())
        || (repairView_ && repairView_->isBusy())
        || (uninstallView_ && uninstallView_->isBusy());
}

void SetupShellComponent::handleCloseAttempt()
{
    if (isBusy())
    {
        showConfirmModal("Operation in Progress",
                         "Setup is currently modifying Musika files. Cancelling now will stop the active task safely. Close anyway?",
                         "Stop & Close",
                         StudioButton::Variant::danger,
                         [this]
                         {
                             if (installView_ && installView_->isBusy()) installView_->requestCancel();
                             if (updateView_ && updateView_->isBusy()) updateView_->requestCancel();
                             if (repairView_ && repairView_->isBusy()) repairView_->requestCancel();
                             if (uninstallView_ && uninstallView_->isBusy()) uninstallView_->requestCancel();
                             if (onClose_) onClose_();
                         });
        return;
    }
    if (onClose_)
        onClose_();
}

void SetupShellComponent::updateFooter()
{
    switch (activeMode_)
    {
        case SetupMode::hub:       footerState_ = hubView_->getFooterState(); break;
        case SetupMode::install:   footerState_ = installView_->getFooterState(); break;
        case SetupMode::update:    footerState_ = updateView_->getFooterState(); break;
        case SetupMode::repair:    footerState_ = repairView_->getFooterState(); break;
        case SetupMode::uninstall: footerState_ = uninstallView_->getFooterState(); break;
    }

    backBtn_.setVisible(footerState_.showBack);
    backBtn_.setButtonText(footerState_.backText);
    backBtn_.setEnabled(footerState_.backEnabled);

    nextBtn_.setVisible(footerState_.showNext);
    nextBtn_.setButtonText(footerState_.nextText);
    nextBtn_.setVariant(footerState_.nextVariant);
    nextBtn_.setEnabled(footerState_.nextEnabled);
    repaint();
}

void SetupShellComponent::showConfirmModal(const juce::String& title,
                                           const juce::String& body,
                                           const juce::String& confirmLabel,
                                           StudioButton::Variant variant,
                                           std::function<void()> onConfirm)
{
    modalKind_ = ModalKind::confirm;
    modalTitle_ = title;
    modalBody_ = body;
    modalDetail_.clear();
    modalConfirmCb_ = std::move(onConfirm);

    modalOverlay_->primaryBtn.setButtonText(confirmLabel);
    modalOverlay_->primaryBtn.setVariant(variant);
    modalOverlay_->secondaryBtn.setButtonText("Keep Going");
    modalOverlay_->secondaryBtn.setVariant(StudioButton::Variant::secondary);
    modalOverlay_->primaryBtn.setVisible(true);
    modalOverlay_->secondaryBtn.setVisible(true);
    modalOverlay_->tertiaryBtn.setVisible(false);
    modalOverlay_->setVisible(true);
    modalOverlay_->toFront(true);
    layoutModalButtons();
    modalOverlay_->repaint();
}

void SetupShellComponent::showErrorModal(const juce::String& title, const juce::String& detail)
{
    if (modalKind_ == ModalKind::fileLock)
        return;
    modalKind_ = ModalKind::error;
    modalTitle_ = title;
    modalBody_ = "Setup encountered an unexpected problem while processing your request:";
    modalDetail_ = detail;
    modalConfirmCb_ = nullptr;

    modalOverlay_->primaryBtn.setButtonText("OK");
    modalOverlay_->primaryBtn.setVariant(StudioButton::Variant::secondary);
    modalOverlay_->primaryBtn.setVisible(true);
    modalOverlay_->secondaryBtn.setVisible(false);
    modalOverlay_->tertiaryBtn.setVisible(false);
    modalOverlay_->setVisible(true);
    modalOverlay_->toFront(true);
    layoutModalButtons();
    modalOverlay_->repaint();
}

FileLockChoice SetupShellComponent::requestFileLockModal(const juce::File& lockedFile,
                                                         const juce::String& reason)
{
    // Safety: never block the message thread itself.
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        return FileLockChoice::cancel;

    {
        std::lock_guard<std::mutex> lk(lockMutex_);
        if (lockShuttingDown_)
            return FileLockChoice::cancel;
        lockPending_ = true;
        lockResult_ = FileLockChoice::cancel;
    }

    auto safeThis = juce::Component::SafePointer<SetupShellComponent>(this);
    const auto pathStr = lockedFile.getFullPathName();
    juce::MessageManager::callAsync([safeThis, pathStr, reason]
    {
        if (safeThis == nullptr) return;
        safeThis->modalKind_ = ModalKind::fileLock;
        safeThis->modalTitle_ = "File Currently In Use";
        safeThis->modalBody_ = "Close Musika or any program using this file, then click Retry.";
        safeThis->modalDetail_ = pathStr + (reason.isNotEmpty() ? ("\n" + reason) : "");
        safeThis->modalOverlay_->primaryBtn.setButtonText("Retry");
        safeThis->modalOverlay_->primaryBtn.setVariant(StudioButton::Variant::primary);
        safeThis->modalOverlay_->tertiaryBtn.setButtonText("Skip File");
        safeThis->modalOverlay_->tertiaryBtn.setVariant(StudioButton::Variant::secondary);
        safeThis->modalOverlay_->secondaryBtn.setButtonText("Cancel Setup");
        safeThis->modalOverlay_->secondaryBtn.setVariant(StudioButton::Variant::danger);
        safeThis->modalOverlay_->primaryBtn.setVisible(true);
        safeThis->modalOverlay_->tertiaryBtn.setVisible(true);
        safeThis->modalOverlay_->secondaryBtn.setVisible(true);
        safeThis->modalOverlay_->setVisible(true);
        safeThis->modalOverlay_->toFront(true);
        safeThis->layoutModalButtons();
        safeThis->modalOverlay_->repaint();
    });

    std::unique_lock<std::mutex> lk(lockMutex_);
    lockCv_.wait(lk, [this] { return !lockPending_ || lockShuttingDown_; });
    return lockShuttingDown_ ? FileLockChoice::cancel : lockResult_;
}

void SetupShellComponent::resolveFileLockModal(FileLockChoice choice)
{
    modalKind_ = ModalKind::none;
    modalOverlay_->setVisible(false);
    {
        std::lock_guard<std::mutex> lk(lockMutex_);
        lockResult_ = choice;
        lockPending_ = false;
    }
    lockCv_.notify_all();
    repaint();
}

void SetupShellComponent::closeModal(bool invokeConfirm)
{
    auto cb = std::move(modalConfirmCb_);
    modalKind_ = ModalKind::none;
    modalOverlay_->setVisible(false);
    repaint();
    if (invokeConfirm && cb)
        cb();
}

void SetupShellComponent::layoutModalButtons()
{
    if (modalOverlay_)
    {
        modalOverlay_->setBounds(getLocalBounds());
        modalOverlay_->resized();
    }
}

void SetupShellComponent::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit(0.0, 0.05, (now - lastTickMs_) * 0.001);
    lastTickMs_ = now;
    animPhase_ += dt;

    if (hubView_->isVisible())       hubView_->setAnimPhase(animPhase_);
    if (installView_->isVisible())   installView_->setAnimPhase(animPhase_);
    if (updateView_->isVisible())    updateView_->setAnimPhase(animPhase_);
    if (repairView_->isVisible())    repairView_->setAnimPhase(animPhase_);
    if (uninstallView_->isVisible()) uninstallView_->setAnimPhase(animPhase_);

    // Smoothly animate sidebar icon ring & ambient waves
    repaint();
}

juce::String SetupShellComponent::activeModeLabel() const
{
    switch (activeMode_)
    {
        case SetupMode::hub:       return "Maintenance Hub";
        case SetupMode::install:   return "Fresh Install";
        case SetupMode::update:    return "GitHub Update";
        case SetupMode::repair:    return "Integrity Repair";
        case SetupMode::uninstall: return "Uninstall";
    }
    return "Maintenance Hub";
}

juce::Colour SetupShellComponent::activeModeAccent() const
{
    switch (activeMode_)
    {
        case SetupMode::hub:       return Theme::cyan;
        case SetupMode::install:   return Theme::cyan;
        case SetupMode::update:    return Theme::lime;
        case SetupMode::repair:    return Theme::amber;
        case SetupMode::uninstall: return Theme::coral;
    }
    return Theme::cyan;
}

juce::StringArray SetupShellComponent::activeStepLabels() const
{
    switch (activeMode_)
    {
        case SetupMode::hub:       return { "Select Action" };
        case SetupMode::install:   return InstallWizardView::stepLabels();
        case SetupMode::update:    return UpdateWizardView::stepLabels();
        case SetupMode::repair:    return RepairWizardView::stepLabels();
        case SetupMode::uninstall: return UninstallWizardView::stepLabels();
    }
    return {};
}

int SetupShellComponent::activeStepIndex() const
{
    switch (activeMode_)
    {
        case SetupMode::hub:       return 0;
        case SetupMode::install:   return installView_->stepIndex();
        case SetupMode::update:    return updateView_->stepIndex();
        case SetupMode::repair:    return repairView_->stepIndex();
        case SetupMode::uninstall: return uninstallView_->stepIndex();
    }
    return 0;
}

void SetupShellComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(Theme::windowBg);

    // Subtle ambient waves across main canvas
    Theme::drawAmbientWaves(g, bounds.withTrimmedLeft(static_cast<float>(Theme::sidebarWidth)),
                            animPhase_, 0.85f, activeModeAccent());

    // Sidebar
    const juce::Rectangle<float> sb(0.0f, static_cast<float>(Theme::titleBarHeight),
                                    static_cast<float>(Theme::sidebarWidth),
                                    bounds.getHeight() - static_cast<float>(Theme::titleBarHeight));
    paintSidebar(g, sb);

    // Title bar
    paintTitleBar(g, bounds.withHeight(static_cast<float>(Theme::titleBarHeight)));

    // Footer
    const juce::Rectangle<float> ft(static_cast<float>(Theme::sidebarWidth),
                                    bounds.getBottom() - static_cast<float>(Theme::footerHeight),
                                    bounds.getWidth() - static_cast<float>(Theme::sidebarWidth),
                                    static_cast<float>(Theme::footerHeight));
    paintFooter(g, ft);

    // Outer hairline frame
    g.setColour(Theme::borderStrong.withAlpha(0.75f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), static_cast<float>(Theme::cornerRadius), 1.0f);
}

void SetupShellComponent::paintTitleBar(juce::Graphics& g, juce::Rectangle<float> tb) const
{
    g.setColour(Theme::sidebarBg);
    g.fillRect(tb);
    g.setColour(Theme::borderSubtle);
    g.drawLine(tb.getX(), tb.getBottom() - 0.5f, tb.getRight(), tb.getBottom() - 0.5f, 1.0f);

    const auto miniIcon = juce::Rectangle<float>(20.0f, 20.0f).withCentre({ 24.0f, tb.getCentreY() });
    if (brandImage_.isValid())
        g.drawImage(brandImage_, miniIcon);
    else
        Theme::drawVectorBrandIcon(g, miniIcon);

    const auto titleFont = Theme::uiFont(12.2f, juce::Font::bold);
    const juce::String appTitle = "Musika Studio Setup";
    const float titleW = juce::GlyphArrangement::getStringWidth(titleFont, appTitle);
    g.setFont(titleFont);
    g.setColour(Theme::textPrimary);
    g.drawText(appTitle, juce::Rectangle<float>(42.0f, 0.0f, titleW + 8.0f, tb.getHeight()),
               juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::textMuted);
    g.drawText(juce::String::fromUTF8("\xe2\x80\x94  v") + juce::String(kCurrentVersion),
               juce::Rectangle<float>(42.0f + titleW + 8.0f, 0.0f, 120.0f, tb.getHeight()),
               juce::Justification::centredLeft, false);
}

void SetupShellComponent::paintSidebar(juce::Graphics& g, juce::Rectangle<float> sb) const
{
    g.setColour(Theme::sidebarBg);
    g.fillRect(sb);
    g.setColour(Theme::borderSubtle);
    g.drawLine(sb.getRight() - 0.5f, sb.getY(), sb.getRight() - 0.5f, sb.getBottom(), 1.0f);

    auto inner = sb.reduced(18.0f, 20.0f);
    const auto accent = activeModeAccent();

    // Animated brand centerpiece
    const auto iconR = juce::Rectangle<float>(56.0f, 56.0f).withCentre({ inner.getCentreX(), inner.getY() + 30.0f });
    Theme::drawBrandIcon(g, iconR, brandImage_, animPhase_, accent);
    inner.removeFromTop(68.0f);

    Theme::drawTrackedText(g, "MUSIKA", inner.removeFromTop(24.0f),
                           Theme::uiFont(17.5f, juce::Font::bold), 0.28f,
                           Theme::textPrimary, Theme::cyan, Theme::lime, false);
    g.setFont(Theme::monoFont(10.0f, juce::Font::bold));
    g.setColour(Theme::textMuted);
    g.drawText("STUDIO v" + juce::String(kCurrentVersion), inner.removeFromTop(16.0f),
               juce::Justification::centred, false);

    inner.removeFromTop(16.0f);
    Theme::drawPill(g, inner.removeFromTop(26.0f), activeModeLabel(),
                    accent.withAlpha(0.14f), accent.withAlpha(0.45f), accent, 10.8f, true, accent);

    // Dynamic vertical stepper
    inner.removeFromTop(20.0f);
    const auto steps = activeStepLabels();
    const int curIdx = activeStepIndex();
    float sy = inner.getY();
    for (int i = 0; i < steps.size(); ++i)
    {
        const bool isDone = (i < curIdx);
        const bool isActive = (i == curIdx);
        const float cx = inner.getX() + 11.0f;
        const float cy = sy + 14.0f;

        if (i + 1 < steps.size())
        {
            g.setColour(isDone ? Theme::lime.withAlpha(0.55f) : Theme::borderSubtle);
            g.drawLine(cx, cy + 10.0f, cx, cy + 28.0f, 1.5f);
        }

        const auto dotR = juce::Rectangle<float>(20.0f, 20.0f).withCentre({ cx, cy });
        if (isDone)
        {
            g.setColour(Theme::lime.withAlpha(0.20f));
            g.fillEllipse(dotR);
            Theme::drawCheckIcon(g, dotR.reduced(3.5f), Theme::lime, 2.0f);
        }
        else if (isActive)
        {
            g.setColour(accent.withAlpha(0.22f));
            g.fillEllipse(dotR.expanded(3.0f));
            g.setColour(accent);
            g.fillEllipse(dotR);
            g.setFont(Theme::monoFont(10.0f, juce::Font::bold));
            g.setColour(juce::Colour(0xff050a0e));
            g.drawText(juce::String(i + 1), dotR, juce::Justification::centred, false);
        }
        else
        {
            g.setColour(Theme::surface);
            g.fillEllipse(dotR);
            g.setColour(Theme::borderStrong);
            g.drawEllipse(dotR.reduced(0.5f), 1.0f);
            g.setFont(Theme::monoFont(9.5f));
            g.setColour(Theme::textMuted);
            g.drawText(juce::String(i + 1), dotR, juce::Justification::centred, false);
        }

        g.setFont(Theme::uiFont(12.0f, isActive ? juce::Font::bold : juce::Font::plain));
        g.setColour(isActive ? Theme::textPrimary : isDone ? Theme::textSecondary : Theme::textMuted);
        g.drawText(steps[i], juce::Rectangle<float>(inner.getX() + 30.0f, sy, inner.getWidth() - 30.0f, 28.0f),
                   juce::Justification::centredLeft, true);
        sy += 36.0f;
    }

    // Bottom System Status card
    const auto statusCard = inner.removeFromBottom(92.0f);
    Theme::drawCard(g, statusCard, false, false, Theme::cyan, 10.0f);
    auto sc = statusCard.reduced(12.0f, 10.0f);
    const auto sRow = [&](const juce::String& k, const juce::String& v, juce::Colour col)
    {
        auto r = sc.removeFromTop(23.0f);
        g.setFont(Theme::uiFont(10.5f));
        g.setColour(Theme::textMuted);
        g.drawText(k, r, juce::Justification::centredLeft, false);
        g.setFont(Theme::monoFont(10.5f, juce::Font::bold));
        g.setColour(col);
        g.drawText(v, r, juce::Justification::centredRight, true);
    };
    sRow("Platform", "Windows x64", Theme::textPrimary);
    sRow("Available", Theme::formatBytes(availDiskBytes_), Theme::lime);
    sRow("Installed", installedState_.installed ? ("v" + installedState_.version) : "Not Installed",
         installedState_.installed ? Theme::cyan : Theme::textMuted);
}

void SetupShellComponent::paintFooter(juce::Graphics& g, juce::Rectangle<float> ft) const
{
    g.setColour(Theme::sidebarBg.withAlpha(0.92f));
    g.fillRect(ft);
    g.setColour(Theme::borderSubtle);
    g.drawLine(ft.getX(), ft.getY() + 0.5f, ft.getRight(), ft.getY() + 0.5f, 1.0f);

    g.setFont(Theme::uiFont(11.5f));
    g.setColour(Theme::textSecondary);
    g.drawText(footerState_.statusText, ft.reduced(24.0f, 0.0f).withTrimmedRight(260.0f),
               juce::Justification::centredLeft, true);
}

SetupShellComponent::ModalOverlayComponent::ModalOverlayComponent(SetupShellComponent& owner)
    : owner_(owner)
{
    setWantsKeyboardFocus(true);
    setInterceptsMouseClicks(true, true);
    addChildComponent(primaryBtn);
    addChildComponent(secondaryBtn);
    addChildComponent(tertiaryBtn);
}

void SetupShellComponent::ModalOverlayComponent::paint(juce::Graphics& g)
{
    if (owner_.modalKind_ == ModalKind::none)
        return;

    g.setColour(juce::Colour(0xc805080c));
    g.fillAll();

    const auto card = getLocalBounds().toFloat().withSizeKeepingCentre(448.0f, 224.0f);
    const auto accent = owner_.modalKind_ == ModalKind::fileLock ? Theme::amber
                      : owner_.modalKind_ == ModalKind::error    ? Theme::coral
                                                                 : Theme::cyan;
    g.setColour(Theme::surface);
    g.fillRoundedRectangle(card, 14.0f);
    g.setColour(accent.withAlpha(0.65f));
    g.drawRoundedRectangle(card.reduced(0.5f), 14.0f, 1.4f);

    auto inner = card.reduced(22.0f, 18.0f);
    g.setFont(Theme::uiFont(16.5f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText(owner_.modalTitle_, inner.removeFromTop(26.0f), juce::Justification::centredLeft, true);

    inner.removeFromTop(8.0f);
    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawFittedText(owner_.modalBody_, inner.removeFromTop(owner_.modalDetail_.isNotEmpty() ? 42.0f : 92.0f).toNearestInt(),
                     juce::Justification::topLeft, 4, 0.96f);

    if (owner_.modalDetail_.isNotEmpty())
    {
        inner.removeFromTop(6.0f);
        const auto box = inner.removeFromTop(54.0f);
        g.setColour(Theme::terminalBg);
        g.fillRoundedRectangle(box, 8.0f);
        g.setColour(Theme::borderSubtle);
        g.drawRoundedRectangle(box, 8.0f, 1.0f);
        g.setFont(Theme::monoFont(10.5f));
        g.setColour(accent.interpolatedWith(Theme::textPrimary, 0.35f));
        g.drawFittedText(owner_.modalDetail_, box.reduced(10.0f, 6.0f).toNearestInt(),
                         juce::Justification::topLeft, 3, 0.95f);
    }
}

void SetupShellComponent::ModalOverlayComponent::resized()
{
    const auto card = getLocalBounds().withSizeKeepingCentre(448, 224).reduced(22, 18);
    auto row = card.withY(card.getBottom() - 34).withHeight(34);

    if (owner_.modalKind_ == ModalKind::fileLock)
    {
        primaryBtn.setBounds(row.removeFromRight(92));
        row.removeFromRight(8);
        tertiaryBtn.setBounds(row.removeFromRight(98));
        row.removeFromRight(8);
        secondaryBtn.setBounds(row.removeFromLeft(116));
    }
    else if (owner_.modalKind_ == ModalKind::error)
    {
        primaryBtn.setBounds(row.removeFromRight(96));
    }
    else
    {
        primaryBtn.setBounds(row.removeFromRight(126));
        row.removeFromRight(8);
        secondaryBtn.setBounds(row.removeFromRight(104));
    }
}

bool SetupShellComponent::ModalOverlayComponent::keyPressed(const juce::KeyPress& key)
{
    return owner_.keyPressed(key);
}

void SetupShellComponent::resized()
{
    auto b = getLocalBounds();
    auto tb = b.removeFromTop(Theme::titleBarHeight);
    closeBtn_.setBounds(tb.removeFromRight(42).reduced(4, 6));
    minBtn_.setBounds(tb.removeFromRight(38).reduced(4, 6));

    b.removeFromLeft(Theme::sidebarWidth);
    auto ft = b.removeFromBottom(Theme::footerHeight).reduced(24, 13);
    nextBtn_.setBounds(ft.removeFromRight(142));
    ft.removeFromRight(10);
    backBtn_.setBounds(ft.removeFromRight(86));

    if (hubView_)       hubView_->setBounds(b);
    if (installView_)   installView_->setBounds(b);
    if (updateView_)    updateView_->setBounds(b);
    if (repairView_)    repairView_->setBounds(b);
    if (uninstallView_) uninstallView_->setBounds(b);

    if (modalKind_ != ModalKind::none)
        layoutModalButtons();
}

void SetupShellComponent::mouseDown(const juce::MouseEvent& e)
{
    draggingTitleBar_ = (e.y < Theme::titleBarHeight && modalKind_ == ModalKind::none);
    if (draggingTitleBar_)
        dragger_.startDraggingComponent(getTopLevelComponent(), e);
}

void SetupShellComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (draggingTitleBar_)
        dragger_.dragComponent(getTopLevelComponent(), e, nullptr);
}

bool SetupShellComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (modalKind_ == ModalKind::fileLock)
        {
            resolveFileLockModal(FileLockChoice::cancel);
            return true;
        }
        if (modalKind_ != ModalKind::none)
        {
            closeModal(false);
            return true;
        }
        handleCloseAttempt();
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        if (modalKind_ == ModalKind::fileLock)
        {
            resolveFileLockModal(FileLockChoice::retry);
            return true;
        }
        if (modalKind_ != ModalKind::none)
        {
            closeModal(true);
            return true;
        }
        if (nextBtn_.isVisible() && nextBtn_.isEnabled())
            nextBtn_.triggerClick();
        return true;
    }
    return false;
}

// ── SetupWindow ──────────────────────────────────────────────────────────────
SetupWindow::SetupWindow(SetupMode initialMode, bool isTempCopy)
    : juce::DocumentWindow("Musika Studio Setup", Theme::windowBg, 0, true)
{
    setUsingNativeTitleBar(false);
    setTitleBarHeight(0);
    setResizable(false, false);

    shell_ = new SetupShellComponent(
        initialMode,
        [this] { setMinimised(true); },
        [this] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); },
        isTempCopy);
    setContentOwned(shell_, true);

    centreWithSize(Theme::windowWidth, Theme::windowHeight);
    setVisible(true);
    applyWin11RoundedCorners();
}

SetupWindow::~SetupWindow() = default;

void SetupWindow::closeButtonPressed()
{
    if (shell_ != nullptr)
        shell_->handleCloseAttempt();
    else
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
}

void SetupWindow::applyWin11RoundedCorners()
{
#ifdef _WIN32
    if (auto* peer = getPeer())
    {
        auto* hwnd = static_cast<HWND>(peer->getNativeHandle());
        if (hwnd != nullptr)
        {
            const DWORD pref = DWMWCP_ROUND;
            DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
        }
    }
#endif
}

} // namespace musika::installer::ui
