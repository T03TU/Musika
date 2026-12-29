// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "UninstallWizardView.h"

namespace musika::installer::ui
{

UninstallWizardView::UninstallWizardView(WizardHost host)
    : host_(std::move(host))
{
    stageLabels_ = {
        "Checking for running Musika processes",
        "Removing program binaries & bundled demos",
        "Cleaning shortcuts & .musika associations",
        "Removing Windows uninstall registry entry"
    };

    keepUserDataCheck_.setToggleState(true, juce::dontSendNotification);
    removePrefsCheck_.setToggleState(false, juce::dontSendNotification);
    removeShortcutsCheck_.setToggleState(true, juce::dontSendNotification);
    removeAssocCheck_.setToggleState(true, juce::dontSendNotification);

    for (auto* c : { &keepUserDataCheck_, &removePrefsCheck_, &removeShortcutsCheck_, &removeAssocCheck_ })
    {
        c->onClick = [this]
        {
            recalculateFreedSize();
            if (host_.onStateChanged)
                host_.onStateChanged();
            repaint();
        };
        addChildComponent(*c);
    }

    logDrawer_.onToggle = [this](bool) { resized(); repaint(); };
    addChildComponent(logDrawer_);

    recalculateFreedSize();
    updateVisibility();
}

UninstallWizardView::~UninstallWizardView()
{
    cancelRequested_.store(true);
    if (worker_.joinable())
        worker_.join();
}

juce::StringArray UninstallWizardView::stepLabels()
{
    return { "Options", "Uninstalling", "Complete" };
}

void UninstallWizardView::reset()
{
    if (running_.load())
        return;

    step_ = 0;
    uninstallFailed_ = false;
    uninstallCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    summary_ = {};
    keepUserDataCheck_.setToggleState(true, juce::dontSendNotification);
    removePrefsCheck_.setToggleState(false, juce::dontSendNotification);
    removeShortcutsCheck_.setToggleState(true, juce::dontSendNotification);
    removeAssocCheck_.setToggleState(true, juce::dontSendNotification);
    logDrawer_.clear();
    cancelRequested_.store(false);
    recalculateFreedSize();
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void UninstallWizardView::setAnimPhase(double phase)
{
    animPhase_ = phase;
    if (step_ == 1 && running_.load())
        repaint();
}

void UninstallWizardView::updateVisibility()
{
    for (auto* c : { &keepUserDataCheck_, &removePrefsCheck_, &removeShortcutsCheck_, &removeAssocCheck_ })
        c->setVisible(step_ == 0);
    logDrawer_.setVisible(step_ == 1);

    resized();
}

void UninstallWizardView::recalculateFreedSize()
{
    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    std::int64_t total = state.estimatedBytes > 0 ? state.estimatedBytes : (124 * 1024LL * 1024LL);
    if (removePrefsCheck_.getToggleState())
        total += WindowsIntegration::directorySizeBytes(WindowsIntegration::appDataSettingsDir());
    if (!keepUserDataCheck_.getToggleState() && state.userDataDir.exists())
        total += WindowsIntegration::directorySizeBytes(state.userDataDir);
    estimatedFreedBytes_ = total;
}

FooterState UninstallWizardView::getFooterState() const
{
    FooterState f;
    switch (step_)
    {
        case 0:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = "Uninstall Musika";
            f.nextVariant = StudioButton::Variant::danger;
            f.statusText = keepUserDataCheck_.getToggleState()
                               ? "User projects & presets will be preserved"
                               : "Warning: User Data folder will be permanently deleted!";
            break;
        case 1:
            f.showBack = false;
            if (running_.load())
            {
                f.nextText = "Cancel";
                f.nextVariant = StudioButton::Variant::secondary;
                f.statusText = progress_.stageLabel;
            }
            else if (uninstallFailed_ || uninstallCancelled_)
            {
                f.showBack = true;
                f.backText = "Hub";
                f.nextText = "Retry";
                f.nextVariant = StudioButton::Variant::danger;
                f.statusText = uninstallCancelled_ ? "Uninstall cancelled" : "Uninstall failed";
            }
            else
            {
                f.nextText = "Finish";
                f.nextVariant = StudioButton::Variant::secondary;
                f.statusText = "Removal complete";
            }
            break;
        case 2:
            f.showBack = true;
            f.backText = "Reinstall";
            f.nextText = "Close";
            f.nextVariant = StudioButton::Variant::secondary;
            f.statusText = keptUserDataResult_ ? "Musika removed  |  User Data preserved" : "Musika & User Data removed";
            break;
        default:
            break;
    }
    return f;
}

void UninstallWizardView::onBack()
{
    if (running_.load())
        return;

    if (step_ == 2)
    {
        if (host_.onSwitchMode)
            host_.onSwitchMode(SetupMode::install);
        return;
    }
    if (host_.onSwitchMode)
        host_.onSwitchMode(SetupMode::hub);
}

void UninstallWizardView::onNext()
{
    if (step_ == 0)
    {
        const bool deleteUserData = !keepUserDataCheck_.getToggleState();
        const juce::String body = deleteUserData
            ? "WARNING: You unchecked 'Keep User Data'. This will PERMANENTLY delete your Musika projects, recordings, and custom presets in Documents\\Musika!\n\nContinue uninstalling?"
            : "Musika program files will be removed. Your projects, audio recordings, and custom presets will stay completely untouched.\n\nProceed with uninstall?";

        if (host_.onShowConfirm)
        {
            host_.onShowConfirm(deleteUserData ? "Permanently Delete Musika & Projects?" : "Confirm Uninstall",
                                body,
                                deleteUserData ? "Delete Everything" : "Uninstall Now",
                                StudioButton::Variant::danger,
                                [this]
                                {
                                    step_ = 1;
                                    startUninstall();
                                });
        }
        else
        {
            step_ = 1;
            startUninstall();
        }
        return;
    }
    else if (step_ == 1)
    {
        if (running_.load())
        {
            requestCancel();
            return;
        }
        if (uninstallFailed_ || uninstallCancelled_)
        {
            startUninstall();
            return;
        }
        step_ = 2;
    }
    else if (step_ == 2)
    {
        if (host_.onRequestClose)
            host_.onRequestClose();
        return;
    }

    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void UninstallWizardView::requestCancel()
{
    cancelRequested_.store(true);
    logDrawer_.appendLine("WARN", "Cancellation requested...");
}

void UninstallWizardView::startUninstall()
{
    if (worker_.joinable())
        worker_.join();

    uninstallFailed_ = false;
    uninstallCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    progress_.stageLabel = "Preparing safe removal...";
    logDrawer_.clear();
    cancelRequested_.store(false);
    running_.store(true);
    keptUserDataResult_ = keepUserDataCheck_.getToggleState();
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();

    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    UninstallOptions opts;
    opts.installDir = state.installDir.exists() ? state.installDir : WindowsIntegration::defaultInstallDir();
    opts.userDataDir = state.userDataDir.exists() ? state.userDataDir : WindowsIntegration::defaultUserDataDir();
    opts.keepUserData = keepUserDataCheck_.getToggleState();
    opts.removePreferences = removePrefsCheck_.getToggleState();
    opts.removeShortcuts = removeShortcutsCheck_.getToggleState();
    opts.removeFileAssociations = removeAssocCheck_.getToggleState();

    auto safeThis = juce::Component::SafePointer<UninstallWizardView>(this);
    auto fileLockFn = host_.onRequestFileLock;

    worker_ = std::jthread([this, safeThis, opts, fileLockFn]
    {
        Callbacks cb;
        cb.onProgress = [safeThis](const ProgressEvent& evt)
        {
            juce::MessageManager::callAsync([safeThis, evt]
            {
                if (safeThis == nullptr) return;
                safeThis->progress_ = evt;
                safeThis->repaint();
            });
        };
        cb.onLog = [safeThis](LogLevel lvl, const juce::String& msg)
        {
            const juce::String tag = lvl == LogLevel::ok ? "OK"
                                   : lvl == LogLevel::warn ? "WARN"
                                   : lvl == LogLevel::error ? "ERR" : "INFO";
            juce::MessageManager::callAsync([safeThis, tag, msg]
            {
                if (safeThis == nullptr) return;
                safeThis->logDrawer_.appendLine(tag, msg);
            });
        };
        cb.onFileLock = fileLockFn;
        cb.shouldCancel = [this] { return cancelRequested_.load(); };

        InstallEngine engine;
        auto result = engine.runUninstall(opts, cb);

        juce::MessageManager::callAsync([safeThis, result]
        {
            if (safeThis == nullptr) return;
            safeThis->summary_ = result;
            safeThis->running_.store(false);
            if (result.result.ok)
            {
                safeThis->progress_.pct = 100.0;
                safeThis->step_ = 2;
                if (safeThis->host_.onRefreshSystemState)
                    safeThis->host_.onRefreshSystemState();
            }
            else if (result.result.cancelled)
            {
                safeThis->uninstallCancelled_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
            }
            else
            {
                safeThis->uninstallFailed_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
                if (safeThis->host_.onShowError)
                    safeThis->host_.onShowError("Uninstall Failed", result.result.errorMessage);
            }
            safeThis->updateVisibility();
            if (safeThis->host_.onStateChanged)
                safeThis->host_.onStateChanged();
            safeThis->repaint();
        });
    });
}

void UninstallWizardView::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(26.0f, 20.0f);
    switch (step_)
    {
        case 0: paintOptions(g, area); break;
        case 1: paintProgress(g, area); break;
        case 2: paintComplete(g, area); break;
        default: break;
    }
}

void UninstallWizardView::paintOptions(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Uninstall Musika", area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Choose what to remove from your computer. Personal projects are kept safe by default.",
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(14.0f);
    const juce::String freedText = "Estimated disk space freed: " + Theme::formatBytes(estimatedFreedBytes_);
    drawInfoBanner(g, area.removeFromTop(58.0f),
                   "Removal Summary  |  " + freedText,
                   "Musika core binaries, built-in synths & bundled demos will be removed from the program folder.",
                   Theme::coral, Theme::coralBg);

    area.removeFromTop(14.0f);
    const auto coreCard = area.removeFromTop(44.0f);
    Theme::drawCard(g, coreCard, false, false, Theme::coral, 10.0f);
    auto ci = coreCard.reduced(16.0f, 0.0f);
    Theme::drawPill(g, ci.removeFromRight(84.0f).withHeight(20.0f).withCentre({ ci.getRight() - 42.0f, ci.getCentreY() }),
                    "REMOVED", Theme::coralBg, Theme::coral.withAlpha(0.5f), Theme::coral, 9.2f);
    g.setFont(Theme::uiFont(12.5f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Musika Core Application & Bundled Runtime", ci, juce::Justification::centredLeft, true);

    area.removeFromTop(12.0f);
    const auto optsCard = area.removeFromTop(156.0f);
    Theme::drawCard(g, optsCard, false, !keepUserDataCheck_.getToggleState(), Theme::coral, 12.0f);

    if (!keepUserDataCheck_.getToggleState())
    {
        auto warnR = juce::Rectangle<float>(area.getX(), optsCard.getBottom() + 10.0f, area.getWidth(), 44.0f);
        drawInfoBanner(g, warnR,
                       "Permanent Data Loss Warning",
                       "Unchecking 'Keep User Data' will permanently delete all files inside Documents\\Musika!",
                       Theme::coral, Theme::coralBg);
    }
}

void UninstallWizardView::paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText(uninstallFailed_ ? "Uninstall Failed" : uninstallCancelled_ ? "Uninstall Cancelled" : "Removing Musika...",
               area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.2f));
    g.setColour(Theme::textSecondary);
    g.drawText(failureMessage_.isNotEmpty() ? failureMessage_
                                            : (progress_.currentFile.isNotEmpty() ? progress_.currentFile : progress_.stageLabel),
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(10.0f);
    auto pctRow = area.removeFromTop(28.0f);
    g.setFont(Theme::monoFont(22.0f, juce::Font::bold));
    g.setColour(Theme::coral);
    g.drawText(juce::String(juce::jlimit(0, 100, static_cast<int>(std::round(progress_.pct)))) + "%",
               pctRow.removeFromLeft(78.0f), juce::Justification::centredLeft, false);

    area.removeFromTop(6.0f);
    Theme::drawProgressBar(g, area.removeFromTop(10.0f), progress_.pct, animPhase_,
                           Theme::ProgressStyle::danger, false);

    area.removeFromTop(18.0f);
    const auto card = area.removeFromTop(152.0f);
    Theme::drawCard(g, card, false, false, Theme::coral, 12.0f);
    drawStageChecklist(g, card.reduced(16.0f, 12.0f), stageLabels_,
                       progress_.stageIndex, !running_.load() && !uninstallFailed_ && !uninstallCancelled_,
                       uninstallFailed_ || uninstallCancelled_, animPhase_, Theme::coral);
}

void UninstallWizardView::paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto ringRect = juce::Rectangle<float>(68.0f, 68.0f).withCentre({ area.getCentreX(), area.getY() + 58.0f });
    Theme::drawSuccessRing(g, ringRect, Theme::coral, Theme::amber, true);

    g.setFont(Theme::uiFont(24.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Musika Has Been Removed", area.withY(ringRect.getBottom() + 18.0f).withHeight(32.0f),
               juce::Justification::centred, false);

    g.setFont(Theme::uiFont(12.5f));
    g.setColour(Theme::textSecondary);
    g.drawText("Thank you for creating music with Musika Studio.",
               area.withY(ringRect.getBottom() + 50.0f).withHeight(22.0f),
               juce::Justification::centred, false);

    const auto card = juce::Rectangle<float>(area.getX(), ringRect.getBottom() + 88.0f, area.getWidth(), 98.0f);
    Theme::drawCard(g, card, false, false, Theme::coral, 12.0f);
    auto ii = card.reduced(18.0f, 14.0f);
    const auto row = [&](const juce::String& label, const juce::String& val, juce::Colour col)
    {
        auto r = ii.removeFromTop(30.0f);
        g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
        g.setColour(Theme::textMuted);
        g.drawText(label, r.removeFromLeft(140.0f), juce::Justification::centredLeft, false);
        g.setFont(Theme::monoFont(11.5f));
        g.setColour(col);
        g.drawText(val, r, juce::Justification::centredLeft, true);
    };
    row("DISK FREED", Theme::formatBytes(summary_.bytesFreed), Theme::amber);
    row("USER DATA STATUS",
        keptUserDataResult_ ? "Preserved safely (" + summary_.userDataDir.getFullPathName() + ")"
                            : "Removed per user selection",
        keptUserDataResult_ ? Theme::lime : Theme::coral);
}

void UninstallWizardView::resized()
{
    auto area = getLocalBounds().reduced(26, 20);
    if (step_ == 0)
    {
        area.removeFromTop(196);
        keepUserDataCheck_.setBounds(area.removeFromTop(34).reduced(18, 0));
        removeShortcutsCheck_.setBounds(area.removeFromTop(32).reduced(18, 0));
        removeAssocCheck_.setBounds(area.removeFromTop(32).reduced(18, 0));
        removePrefsCheck_.setBounds(area.removeFromTop(32).reduced(18, 0));
    }
    else if (step_ == 1)
    {
        logDrawer_.setBounds(area.removeFromBottom(logDrawer_.preferredHeight()));
    }
}

} // namespace musika::installer::ui
