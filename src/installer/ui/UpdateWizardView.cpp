// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "UpdateWizardView.h"

namespace musika::installer::ui
{

UpdateWizardView::UpdateWizardView(WizardHost host)
    : host_(std::move(host))
{
    stageLabels_ = {
        "Backing up settings & presets",
        "Downloading release from GitHub",
        "Verifying SHA-256 signature & checksum",
        "Applying atomic binary swap",
        "Updating registry & manifest"
    };

    backupCheck_.setToggleState(true, juce::dontSendNotification);
    addChildComponent(backupCheck_);

    openReleaseBtn_.onClick = [this]
    {
        if (host_.getLatestRelease && host_.getLatestRelease().has_value())
            WindowsIntegration::openUrlInBrowser(host_.getLatestRelease()->htmlUrl);
        else
            WindowsIntegration::openUrlInBrowser(juce::String(kGitHubUrl) + "/releases");
    };
    addChildComponent(openReleaseBtn_);

    retryCheckBtn_.onClick = [this]
    {
        if (host_.onCheckForUpdates)
            host_.onCheckForUpdates();
    };
    addChildComponent(retryCheckBtn_);

    recheckBtn_.onClick = [this] { runPreFlight(); };
    addChildComponent(recheckBtn_);

    pauseBtn_.onClick = [this]
    {
        const bool next = !paused_.load();
        paused_.store(next);
        pauseBtn_.setButtonText(next ? "Resume" : "Pause");
        logDrawer_.appendLine("INFO", next ? "Update paused by user." : "Update resumed.");
        repaint();
    };
    addChildComponent(pauseBtn_);

    logDrawer_.onToggle = [this](bool) { resized(); repaint(); };
    addChildComponent(logDrawer_);

    launchCheck_.setToggleState(true, juce::dontSendNotification);
    addChildComponent(launchCheck_);

    updateVisibility();
}

UpdateWizardView::~UpdateWizardView()
{
    cancelRequested_.store(true);
    paused_.store(false);
    if (worker_.joinable())
        worker_.join();
}

juce::StringArray UpdateWizardView::stepLabels()
{
    return { "Release Notes", "Pre-Flight", "Updating", "Complete" };
}

void UpdateWizardView::reset()
{
    if (running_.load())
        return;

    step_ = 0;
    updateFailed_ = false;
    updateCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    summary_ = {};
    paused_.store(false);
    cancelRequested_.store(false);
    pauseBtn_.setButtonText("Pause");
    logDrawer_.clear();
    if (host_.onCheckForUpdates && (!host_.getLatestRelease || !host_.getLatestRelease().has_value()))
        host_.onCheckForUpdates();
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void UpdateWizardView::refreshFromHost()
{
    updateVisibility();
    repaint();
}

void UpdateWizardView::setAnimPhase(double phase)
{
    animPhase_ = phase;
    if ((step_ == 0 && host_.isCheckingRelease && host_.isCheckingRelease())
        || (step_ == 2 && running_.load()))
    {
        repaint();
    }
}

void UpdateWizardView::updateVisibility()
{
    const bool hasErr = host_.getReleaseError && host_.getReleaseError().isNotEmpty();
    const bool checking = host_.isCheckingRelease && host_.isCheckingRelease();

    backupCheck_.setVisible(step_ == 0 && !hasErr && !checking);
    openReleaseBtn_.setVisible(step_ == 0);
    retryCheckBtn_.setVisible(step_ == 0 && hasErr && !checking);

    recheckBtn_.setVisible(step_ == 1);

    pauseBtn_.setVisible(step_ == 2 && running_.load());
    logDrawer_.setVisible(step_ == 2);

    launchCheck_.setVisible(step_ == 3 && summary_.result.ok);

    resized();
}

void UpdateWizardView::runPreFlight()
{
    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    const auto dir = state.installDir.exists() ? state.installDir : WindowsIntegration::defaultInstallDir();
    std::int64_t req = 140 * 1024LL * 1024LL;
    if (host_.getLatestRelease && host_.getLatestRelease().has_value() && host_.getLatestRelease()->payloadZipSize > 0)
        req = host_.getLatestRelease()->payloadZipSize * 2;

    InstallEngine engine;
    preFlight_ = engine.runPreFlightChecks(dir, req);
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

FooterState UpdateWizardView::getFooterState() const
{
    FooterState f;
    f.nextVariant = StudioButton::Variant::primary;
    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    const auto relOpt = host_.getLatestRelease ? host_.getLatestRelease() : std::optional<ReleaseInfo>{};
    const bool checking = host_.isCheckingRelease && host_.isCheckingRelease();
    const bool hasUpdate = relOpt.has_value() && (!state.installed || relOpt->version > state.parsedVersion());

    switch (step_)
    {
        case 0:
            f.showBack = true;
            f.backText = "Hub";
            if (checking)
            {
                f.nextText = "Checking...";
                f.nextEnabled = false;
                f.statusText = "Querying GitHub Releases API...";
            }
            else if (hasUpdate)
            {
                f.nextText = "Run Pre-Flight";
                f.nextEnabled = true;
                f.statusText = "Update ready: v" + relOpt->version.toString();
            }
            else if (relOpt.has_value())
            {
                f.nextText = "Reinstall v" + relOpt->version.toString();
                f.nextEnabled = true;
                f.statusText = "Already on latest version";
            }
            else
            {
                f.nextText = "Retry";
                f.nextEnabled = true;
                f.statusText = "Unable to reach GitHub Releases";
            }
            break;
        case 1:
            f.showBack = true;
            f.backText = "Back";
            f.nextText = "Start Update";
            f.nextEnabled = preFlight_.allPassed;
            f.statusText = preFlight_.allPassed ? "All system checks passed" : "Resolve blocking check before updating";
            break;
        case 2:
            f.showBack = false;
            if (running_.load())
            {
                f.nextText = "Cancel";
                f.nextVariant = StudioButton::Variant::secondary;
                f.statusText = paused_.load() ? "Paused" : progress_.stageLabel;
            }
            else if (updateFailed_ || updateCancelled_)
            {
                f.showBack = true;
                f.backText = "Hub";
                f.nextText = "Retry";
                f.statusText = updateCancelled_ ? "Update cancelled" : "Update failed";
            }
            else
            {
                f.nextText = "Finish";
                f.statusText = "Update complete";
            }
            break;
        case 3:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = launchCheck_.getToggleState() ? "Launch & Close" : "Close";
            f.statusText = "User projects: 100% untouched";
            break;
        default:
            break;
    }
    return f;
}

void UpdateWizardView::onBack()
{
    if (running_.load())
        return;

    if (step_ == 0 || step_ == 2 || step_ == 3)
    {
        if (host_.onSwitchMode)
            host_.onSwitchMode(SetupMode::hub);
        return;
    }
    if (step_ > 0)
    {
        --step_;
        updateVisibility();
        if (host_.onStateChanged)
            host_.onStateChanged();
        repaint();
    }
}

void UpdateWizardView::onNext()
{
    if (step_ == 0)
    {
        if (!host_.getLatestRelease || !host_.getLatestRelease().has_value())
        {
            if (host_.onCheckForUpdates)
                host_.onCheckForUpdates();
            return;
        }
        step_ = 1;
        runPreFlight();
    }
    else if (step_ == 1)
    {
        if (!preFlight_.allPassed)
            return;
        step_ = 2;
        startUpdate();
    }
    else if (step_ == 2)
    {
        if (running_.load())
        {
            if (host_.onShowConfirm)
            {
                host_.onShowConfirm("Cancel Update?",
                                    "Cancelling mid-update will roll back changes where possible. Are you sure?",
                                    "Cancel Update", StudioButton::Variant::danger,
                                    [this] { requestCancel(); });
            }
            else
            {
                requestCancel();
            }
            return;
        }
        if (updateFailed_ || updateCancelled_)
        {
            startUpdate();
            return;
        }
        step_ = 3;
    }
    else if (step_ == 3)
    {
        if (summary_.result.ok && launchCheck_.getToggleState())
            WindowsIntegration::launchExecutable(summary_.installDir.getChildFile(kMusikaExeName));
        if (host_.onRequestClose)
            host_.onRequestClose();
        return;
    }

    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void UpdateWizardView::requestCancel()
{
    cancelRequested_.store(true);
    paused_.store(false);
    logDrawer_.appendLine("WARN", "Cancellation requested...");
}

void UpdateWizardView::startUpdate()
{
    if (worker_.joinable())
        worker_.join();

    updateFailed_ = false;
    updateCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    progress_.stageLabel = "Starting GitHub update...";
    paused_.store(false);
    cancelRequested_.store(false);
    running_.store(true);
    pauseBtn_.setButtonText("Pause");
    logDrawer_.clear();
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();

    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    UpdateOptions opts;
    opts.installDir = state.installDir.exists() ? state.installDir : WindowsIntegration::defaultInstallDir();
    opts.userDataDir = state.userDataDir.exists() ? state.userDataDir : WindowsIntegration::defaultUserDataDir();
    opts.createBackup = backupCheck_.getToggleState();
    opts.associateMusikaFiles = true;
    if (host_.getLatestRelease && host_.getLatestRelease().has_value())
        opts.targetTag = host_.getLatestRelease()->tagName;

    auto safeThis = juce::Component::SafePointer<UpdateWizardView>(this);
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
        cb.isPaused = [this] { return paused_.load(); };

        InstallEngine engine;
        auto result = engine.runUpdate(opts, cb);

        juce::MessageManager::callAsync([safeThis, result]
        {
            if (safeThis == nullptr) return;
            safeThis->summary_ = result;
            safeThis->running_.store(false);
            safeThis->paused_.store(false);
            if (result.result.ok)
            {
                safeThis->progress_.pct = 100.0;
                safeThis->step_ = 3;
                if (safeThis->host_.onRefreshSystemState)
                    safeThis->host_.onRefreshSystemState();
            }
            else if (result.result.cancelled)
            {
                safeThis->updateCancelled_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
            }
            else
            {
                safeThis->updateFailed_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
                if (safeThis->host_.onShowError)
                    safeThis->host_.onShowError("Update Failed", result.result.errorMessage);
            }
            safeThis->updateVisibility();
            if (safeThis->host_.onStateChanged)
                safeThis->host_.onStateChanged();
            safeThis->repaint();
        });
    });
}

void UpdateWizardView::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(26.0f, 20.0f);
    switch (step_)
    {
        case 0: paintChangelog(g, area); break;
        case 1: paintPreFlight(g, area); break;
        case 2: paintProgress(g, area); break;
        case 3: paintComplete(g, area); break;
        default: break;
    }
}

void UpdateWizardView::paintChangelog(juce::Graphics& g, juce::Rectangle<float> area) const
{
    auto head = area.removeFromTop(54.0f);
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("GitHub Update", head.removeFromTop(28.0f).withTrimmedRight(140.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Releases fetched directly from github.com/T03TU/Musika with SHA-256 verification.",
               head.removeFromTop(20.0f).withTrimmedRight(140.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(10.0f);
    const bool checking = host_.isCheckingRelease && host_.isCheckingRelease();
    const auto err = host_.getReleaseError ? host_.getReleaseError() : juce::String();
    const auto relOpt = host_.getLatestRelease ? host_.getLatestRelease() : std::optional<ReleaseInfo>{};
    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};

    if (checking)
    {
        const auto card = area.removeFromTop(140.0f);
        Theme::drawCard(g, card, false, true, Theme::cyan, 12.0f);
        Theme::drawSpinner(g, juce::Rectangle<float>(30.0f, 30.0f).withCentre({ card.getCentreX(), card.getCentreY() - 14.0f }), animPhase_, Theme::cyan, 2.5f);
        g.setFont(Theme::uiFont(13.0f, juce::Font::bold));
        g.setColour(Theme::textPrimary);
        g.drawText("Checking latest release on GitHub...", card.withY(card.getCentreY() + 12.0f).withHeight(22.0f),
                   juce::Justification::centred, false);
        return;
    }

    if (err.isNotEmpty() || !relOpt.has_value())
    {
        const auto banner = area.removeFromTop(108.0f);
        drawInfoBanner(g, banner,
                       "Could not fetch GitHub release information",
                       err.isNotEmpty() ? err : "Check your internet connection or GitHub API rate limit, then click Retry.",
                       Theme::amber, Theme::amberBg);
        return;
    }

    const auto& rel = *relOpt;
    const bool newer = !state.installed || rel.version > state.parsedVersion();

    // Version comparison banner
    const auto banner = area.removeFromTop(64.0f);
    Theme::drawCard(g, banner, false, newer, newer ? Theme::lime : Theme::cyan, 12.0f);
    auto bi = banner.reduced(18.0f, 10.0f);
    g.setFont(Theme::monoFont(16.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    const juce::String fromVer = state.installed ? ("v" + state.version) : "Fresh";
    g.drawText(fromVer + juce::String::fromUTF8("  \xe2\x86\x92  ") + "v" + rel.version.toString(),
               bi.removeFromTop(24.0f).withTrimmedRight(150.0f), juce::Justification::centredLeft, false);
    g.setFont(Theme::uiFont(11.5f));
    g.setColour(newer ? Theme::lime : Theme::cyan);
    g.drawText(newer ? "New release available  |  Payload: " + Theme::formatBytes(rel.payloadZipSize)
                     : "You are already running the latest version",
               bi.removeFromTop(18.0f).withTrimmedRight(150.0f), juce::Justification::centredLeft, true);

    Theme::drawPill(g, banner.reduced(18.0f, 20.0f).removeFromRight(120.0f),
                    newer ? "UPDATE READY" : "UP TO DATE",
                    (newer ? Theme::lime : Theme::cyan).withAlpha(0.16f),
                    (newer ? Theme::lime : Theme::cyan).withAlpha(0.5f),
                    newer ? Theme::lime : Theme::cyan, 9.8f);

    area.removeFromTop(14.0f);
    g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
    g.setColour(Theme::textSecondary);
    g.drawText("WHAT'S NEW IN v" + rel.version.toString(), area.removeFromTop(20.0f), juce::Justification::centredLeft, false);

    // Parsed What's New cards (up to 4 in 2x2 grid)
    const auto& cards = rel.whatsNewCards;
    if (cards.empty())
    {
        const auto c = area.removeFromTop(120.0f);
        Theme::drawCard(g, c, false, false, Theme::cyan, 10.0f);
        g.setFont(Theme::uiFont(12.0f));
        g.setColour(Theme::textSecondary);
        g.drawFittedText(rel.bodyMarkdown.isNotEmpty() ? rel.bodyMarkdown.substring(0, 420) : "See the full release notes on GitHub.",
                         c.reduced(14.0f).toNearestInt(), juce::Justification::topLeft, 5, 0.96f);
    }
    else
    {
        const float gap = 10.0f;
        const float cw = (area.getWidth() - gap) * 0.5f;
        const float ch = 84.0f;
        const int count = std::min(4, static_cast<int>(cards.size()));
        for (int i = 0; i < count; ++i)
        {
            const int col = i % 2;
            const int row = i / 2;
            const juce::Rectangle<float> r(area.getX() + col * (cw + gap),
                                           area.getY() + row * (ch + gap), cw, ch);
            Theme::drawCard(g, r, false, false, Theme::cyan, 10.0f);
            auto ci = r.reduced(13.0f, 10.0f);
            g.setFont(Theme::uiFont(12.5f, juce::Font::bold));
            g.setColour(Theme::textPrimary);
            g.drawText(cards[static_cast<std::size_t>(i)].title, ci.removeFromTop(20.0f), juce::Justification::centredLeft, true);
            ci.removeFromTop(3.0f);
            g.setFont(Theme::uiFont(11.0f));
            g.setColour(Theme::textSecondary);
            g.drawFittedText(cards[static_cast<std::size_t>(i)].summary, ci.toNearestInt(),
                             juce::Justification::topLeft, 3, 0.95f);
        }
    }
}

void UpdateWizardView::paintPreFlight(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Pre-Flight System Check", area.removeFromTop(28.0f).withTrimmedRight(130.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Verifying your system is ready for a safe atomic update.",
               area.removeFromTop(20.0f).withTrimmedRight(130.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(16.0f);
    const auto card = area.removeFromTop(230.0f);
    Theme::drawCard(g, card, false, preFlight_.allPassed, preFlight_.allPassed ? Theme::lime : Theme::amber, 12.0f);

    auto inner = card.reduced(16.0f, 12.0f);
    for (const auto& check : preFlight_.checks)
    {
        auto row = inner.removeFromTop(48.0f);
        const auto iconR = juce::Rectangle<float>(20.0f, 20.0f).withCentre({ row.getX() + 12.0f, row.getCentreY() });
        const auto col = !check.passed ? Theme::coral : check.warning ? Theme::amber : Theme::lime;
        g.setColour(col.withAlpha(0.16f));
        g.fillEllipse(iconR.expanded(2.0f));
        if (check.passed)
            Theme::drawCheckIcon(g, iconR.reduced(2.0f), col, 2.2f);
        else
            Theme::drawCrossIcon(g, iconR.reduced(2.0f), col, 2.2f);

        auto textR = row.withTrimmedLeft(34.0f).withTrimmedRight(88.0f);
        g.setFont(Theme::uiFont(13.0f, juce::Font::bold));
        g.setColour(Theme::textPrimary);
        g.drawText(check.name, textR.removeFromTop(22.0f), juce::Justification::centredLeft, true);
        g.setFont(Theme::monoFont(10.8f));
        g.setColour(Theme::textSecondary);
        g.drawText(check.detail, textR, juce::Justification::centredLeft, true);

        Theme::drawPill(g, row.removeFromRight(78.0f).withHeight(22.0f),
                        !check.passed ? "BLOCKED" : check.warning ? "NOTICE" : "PASS",
                        col.withAlpha(0.14f), col.withAlpha(0.45f), col, 9.5f);
    }

    area.removeFromTop(14.0f);
    drawInfoBanner(g, area.removeFromTop(62.0f),
                   "Safe Upgrade Guarantee",
                   "Your projects, recordings, custom presets, and workspace preferences are never overwritten.",
                   Theme::cyan, Theme::cyanBg);
}

void UpdateWizardView::paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const juce::String heading = updateFailed_ ? "Update Failed"
                               : updateCancelled_ ? "Update Cancelled"
                               : paused_.load() ? "Update Paused"
                               : "Updating Musika...";
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(updateFailed_ ? Theme::coral : Theme::textPrimary);
    g.drawText(heading, area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.2f));
    g.setColour(Theme::textSecondary);
    g.drawText(failureMessage_.isNotEmpty() ? failureMessage_
                                            : (progress_.currentFile.isNotEmpty() ? progress_.currentFile : progress_.stageLabel),
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(10.0f);
    auto pctRow = area.removeFromTop(28.0f);
    g.setFont(Theme::monoFont(22.0f, juce::Font::bold));
    g.setColour(updateFailed_ ? Theme::coral : Theme::lime);
    g.drawText(juce::String(juce::jlimit(0, 100, static_cast<int>(std::round(progress_.pct)))) + "%",
               pctRow.removeFromLeft(78.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::textMuted);
    g.drawText("Elapsed " + Theme::formatDuration(progress_.elapsedSec)
               + "   |   ETA " + Theme::formatDuration(progress_.etaSec),
               pctRow.withTrimmedRight(96.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(6.0f);
    Theme::drawProgressBar(g, area.removeFromTop(10.0f), progress_.pct, animPhase_,
                           updateFailed_ ? Theme::ProgressStyle::danger : Theme::ProgressStyle::brand,
                           paused_.load());

    area.removeFromTop(18.0f);
    const auto card = area.removeFromTop(168.0f);
    Theme::drawCard(g, card, false, false, Theme::lime, 12.0f);
    drawStageChecklist(g, card.reduced(16.0f, 12.0f), stageLabels_,
                       progress_.stageIndex, !running_.load() && !updateFailed_ && !updateCancelled_,
                       updateFailed_ || updateCancelled_, animPhase_, Theme::lime);
}

void UpdateWizardView::paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto ringRect = juce::Rectangle<float>(68.0f, 68.0f).withCentre({ area.getCentreX(), area.getY() + 56.0f });
    Theme::drawSuccessRing(g, ringRect, Theme::cyan, Theme::lime, false);

    g.setFont(Theme::uiFont(24.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Update Complete", area.withY(ringRect.getBottom() + 18.0f).withHeight(32.0f),
               juce::Justification::centred, false);

    const auto pillRect = juce::Rectangle<float>(230.0f, 24.0f).withCentre({ area.getCentreX(), ringRect.getBottom() + 62.0f });
    Theme::drawPill(g, pillRect, "User Projects: 100% Untouched",
                    Theme::successBg, Theme::lime.withAlpha(0.55f), Theme::lime, 11.0f, true, Theme::lime);

    const auto infoCard = juce::Rectangle<float>(area.getX(), ringRect.getBottom() + 92.0f, area.getWidth(), 112.0f);
    Theme::drawCard(g, infoCard, false, false, Theme::lime, 12.0f);
    auto ii = infoCard.reduced(18.0f, 14.0f);
    const auto row = [&](const juce::String& label, const juce::String& value, juce::Colour col)
    {
        auto r = ii.removeFromTop(26.0f);
        g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
        g.setColour(Theme::textMuted);
        g.drawText(label, r.removeFromLeft(130.0f), juce::Justification::centredLeft, false);
        g.setFont(Theme::monoFont(11.2f));
        g.setColour(col);
        g.drawText(value, r, juce::Justification::centredLeft, true);
    };
    row("ACTIVE VERSION", "v" + summary_.installedVersion, Theme::lime);
    row("SOURCE", summary_.sourceLabel, Theme::cyan);
    row("SETTINGS BACKUP", summary_.backupDir.exists() ? summary_.backupDir.getFullPathName() : "Not requested", Theme::textPrimary);
}

void UpdateWizardView::resized()
{
    auto area = getLocalBounds().reduced(26, 20);
    if (step_ == 0)
    {
        auto top = area.removeFromTop(40);
        openReleaseBtn_.setBounds(top.removeFromRight(128).withHeight(28));

        const bool hasErr = host_.getReleaseError && host_.getReleaseError().isNotEmpty();
        if (hasErr)
            retryCheckBtn_.setBounds(area.getX(), 196, 110, 32);

        backupCheck_.setBounds(area.removeFromBottom(32));
    }
    else if (step_ == 1)
    {
        auto top = area.removeFromTop(40);
        recheckBtn_.setBounds(top.removeFromRight(120).withHeight(28));
    }
    else if (step_ == 2)
    {
        auto top = area;
        top.removeFromTop(58);
        pauseBtn_.setBounds(top.removeFromTop(28).removeFromRight(88));
        logDrawer_.setBounds(area.removeFromBottom(logDrawer_.preferredHeight()));
    }
    else if (step_ == 3)
    {
        launchCheck_.setBounds(area.withY(310).withSizeKeepingCentre(220, 30));
    }
}

} // namespace musika::installer::ui
