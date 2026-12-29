// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "RepairWizardView.h"

namespace musika::installer::ui
{

void RepairWizardView::DiagnosticTableComponent::setEntries(std::vector<DiagnosticEntry> items)
{
    entries_ = std::move(items);
    setSize(std::max(1, getWidth()), getDesiredHeight());
    repaint();
}

void RepairWizardView::DiagnosticTableComponent::clear()
{
    entries_.clear();
    setSize(std::max(1, getWidth()), 60);
    repaint();
}

int RepairWizardView::DiagnosticTableComponent::getDesiredHeight() const noexcept
{
    return std::max(60, 26 + static_cast<int>(entries_.size()) * 24);
}

void RepairWizardView::DiagnosticTableComponent::paint(juce::Graphics& g)
{
    const float w = static_cast<float>(getWidth());
    g.fillAll(Theme::terminalBg);

    // Sticky-style header row
    const juce::Rectangle<float> hdr(0.0f, 0.0f, w, 24.0f);
    g.setColour(Theme::elevated);
    g.fillRect(hdr);
    g.setColour(Theme::borderSubtle);
    g.drawLine(0.0f, 24.0f, w, 24.0f, 1.0f);

    const float col1W = w * 0.44f;
    const float col2W = w * 0.34f;
    g.setFont(Theme::uiFont(10.5f, juce::Font::bold));
    g.setColour(Theme::textMuted);
    g.drawText("FILE / SERVICE", juce::Rectangle<float>(10.0f, 0.0f, col1W - 12.0f, 24.0f), juce::Justification::centredLeft, true);
    g.drawText("FINDING", juce::Rectangle<float>(col1W, 0.0f, col2W - 8.0f, 24.0f), juce::Justification::centredLeft, true);
    g.drawText("STATUS", juce::Rectangle<float>(col1W + col2W, 0.0f, w - col1W - col2W - 10.0f, 24.0f), juce::Justification::centredRight, true);

    if (entries_.empty())
    {
        g.setFont(Theme::monoFont(10.8f));
        g.setColour(Theme::textMuted);
        g.drawText("Waiting for diagnostic scan entries...", juce::Rectangle<float>(10.0f, 28.0f, w - 20.0f, 24.0f),
                   juce::Justification::centredLeft, false);
        return;
    }

    float y = 26.0f;
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        const auto& e = entries_[i];
        if (i % 2 == 1)
        {
            g.setColour(juce::Colour(0x0affffff));
            g.fillRect(0.0f, y, w, 24.0f);
        }

        const auto statusLower = e.status.toLowerCase();
        const juce::Colour stCol = e.repaired || statusLower == "restored" || statusLower == "rebuilt" || statusLower == "re-registered"
                                       ? Theme::amber
                                 : statusLower == "ok" ? Theme::lime
                                 : statusLower == "failed" ? Theme::coral
                                 : statusLower == "skipped" ? Theme::textMuted
                                 : Theme::cyan;

        g.setFont(Theme::monoFont(10.5f));
        g.setColour(Theme::textPrimary);
        g.drawText(e.relativePath, juce::Rectangle<float>(10.0f, y, col1W - 14.0f, 24.0f), juce::Justification::centredLeft, true);

        g.setFont(Theme::uiFont(10.8f));
        g.setColour(Theme::textSecondary);
        g.drawText(e.issue, juce::Rectangle<float>(col1W, y, col2W - 8.0f, 24.0f), juce::Justification::centredLeft, true);

        const auto pillR = juce::Rectangle<float>(col1W + col2W + 6.0f, y + 3.5f,
                                                  std::max(40.0f, w - col1W - col2W - 14.0f), 17.0f);
        Theme::drawPill(g, pillR, e.status.toUpperCase(),
                        stCol.withAlpha(0.14f), stCol.withAlpha(0.42f), stCol, 8.8f);
        y += 24.0f;
    }
}

RepairWizardView::RepairWizardView(WizardHost host)
    : host_(std::move(host))
{
    coreCheck_.setToggleState(true, juce::dontSendNotification);
    assocCheck_.setToggleState(true, juce::dontSendNotification);
    cacheCheck_.setToggleState(true, juce::dontSendNotification);
    demosCheck_.setToggleState(true, juce::dontSendNotification);

    for (auto* c : { &coreCheck_, &assocCheck_, &cacheCheck_, &demosCheck_ })
    {
        c->onClick = [this]
        {
            if (host_.onStateChanged)
                host_.onStateChanged();
            repaint();
        };
        addChildComponent(*c);
    }

    diagViewport_.setViewedComponent(&diagTable_, false);
    diagViewport_.setScrollBarsShown(true, false);
    addChildComponent(diagViewport_);

    logDrawer_.onToggle = [this](bool) { resized(); repaint(); };
    addChildComponent(logDrawer_);

    updateVisibility();
}

RepairWizardView::~RepairWizardView()
{
    cancelRequested_.store(true);
    if (worker_.joinable())
        worker_.join();
}

juce::StringArray RepairWizardView::stepLabels()
{
    return { "Repair Scope", "Scan & Repair", "Complete" };
}

void RepairWizardView::reset()
{
    if (running_.load())
        return;

    step_ = 0;
    repairFailed_ = false;
    repairCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    summary_ = {};
    diagnostics_.clear();
    diagTable_.clear();
    logDrawer_.clear();
    cancelRequested_.store(false);
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void RepairWizardView::setAnimPhase(double phase)
{
    animPhase_ = phase;
    if (step_ == 1 && running_.load())
        repaint();
}

void RepairWizardView::updateVisibility()
{
    for (auto* c : { &coreCheck_, &assocCheck_, &cacheCheck_, &demosCheck_ })
        c->setVisible(step_ == 0);

    diagViewport_.setVisible(step_ == 1);
    logDrawer_.setVisible(step_ == 1);

    resized();
}

FooterState RepairWizardView::getFooterState() const
{
    FooterState f;
    const bool anySelected = coreCheck_.getToggleState() || assocCheck_.getToggleState()
                          || cacheCheck_.getToggleState() || demosCheck_.getToggleState();
    switch (step_)
    {
        case 0:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = "Scan & Repair";
            f.nextVariant = StudioButton::Variant::repair;
            f.nextEnabled = anySelected;
            f.statusText = anySelected ? "Select integrity checks to run" : "Select at least one repair task";
            break;
        case 1:
            f.showBack = false;
            if (running_.load())
            {
                f.nextText = "Cancel";
                f.nextVariant = StudioButton::Variant::secondary;
                f.statusText = progress_.stageLabel;
            }
            else if (repairFailed_ || repairCancelled_)
            {
                f.showBack = true;
                f.backText = "Hub";
                f.nextText = "Retry";
                f.nextVariant = StudioButton::Variant::repair;
                f.statusText = repairCancelled_ ? "Repair cancelled" : "Repair failed";
            }
            else
            {
                f.nextText = "View Summary";
                f.nextVariant = StudioButton::Variant::repair;
                f.statusText = "Integrity repair complete";
            }
            break;
        case 2:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = "Close";
            f.nextVariant = StudioButton::Variant::primary;
            f.statusText = "User projects touched: 0";
            break;
        default:
            break;
    }
    return f;
}

void RepairWizardView::onBack()
{
    if (running_.load())
        return;

    if (host_.onSwitchMode)
        host_.onSwitchMode(SetupMode::hub);
}

void RepairWizardView::onNext()
{
    if (step_ == 0)
    {
        step_ = 1;
        startRepair();
    }
    else if (step_ == 1)
    {
        if (running_.load())
        {
            if (host_.onShowConfirm)
            {
                host_.onShowConfirm("Cancel Repair?",
                                    "Stopping repair mid-scan may leave missing files unrestored. Continue cancelling?",
                                    "Cancel Repair", StudioButton::Variant::danger,
                                    [this] { requestCancel(); });
            }
            else
            {
                requestCancel();
            }
            return;
        }
        if (repairFailed_ || repairCancelled_)
        {
            startRepair();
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

void RepairWizardView::requestCancel()
{
    cancelRequested_.store(true);
    logDrawer_.appendLine("WARN", "Cancellation requested...");
}

void RepairWizardView::startRepair()
{
    if (worker_.joinable())
        worker_.join();

    repairFailed_ = false;
    repairCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    progress_.stageLabel = "Phase 1: Scanning installation integrity...";
    diagnostics_.clear();
    diagTable_.clear();
    logDrawer_.clear();
    cancelRequested_.store(false);
    running_.store(true);
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();

    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};
    RepairOptions opts;
    opts.installDir = state.installDir.exists() ? state.installDir : WindowsIntegration::defaultInstallDir();
    opts.userDataDir = state.userDataDir.exists() ? state.userDataDir : WindowsIntegration::defaultUserDataDir();
    opts.restoreCoreBinaries = coreCheck_.getToggleState();
    opts.reregisterAssociationsAndShortcuts = assocCheck_.getToggleState();
    opts.rebuildCaches = cacheCheck_.getToggleState();
    opts.restoreDemos = demosCheck_.getToggleState();
    opts.targetVersion = state.version.isNotEmpty() ? state.version : juce::String(kCurrentVersion);

    auto safeThis = juce::Component::SafePointer<RepairWizardView>(this);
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
        cb.onDiagnostic = [safeThis](const DiagnosticEntry& entry)
        {
            juce::MessageManager::callAsync([safeThis, entry]
            {
                if (safeThis == nullptr) return;
                // Update existing row in-place if same path appears in Phase 2
                bool updated = false;
                for (auto& existing : safeThis->diagnostics_)
                {
                    if (existing.relativePath == entry.relativePath)
                    {
                        existing = entry;
                        updated = true;
                        break;
                    }
                }
                if (!updated)
                    safeThis->diagnostics_.push_back(entry);

                safeThis->diagTable_.setEntries(safeThis->diagnostics_);
                safeThis->diagViewport_.setViewPosition(0, std::max(0, safeThis->diagTable_.getHeight() - safeThis->diagViewport_.getHeight()));
            });
        };
        cb.onFileLock = fileLockFn;
        cb.shouldCancel = [this] { return cancelRequested_.load(); };

        InstallEngine engine;
        auto result = engine.runRepair(opts, cb);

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
                safeThis->repairCancelled_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
            }
            else
            {
                safeThis->repairFailed_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
                if (safeThis->host_.onShowError)
                    safeThis->host_.onShowError("Repair Failed", result.result.errorMessage);
            }
            safeThis->updateVisibility();
            if (safeThis->host_.onStateChanged)
                safeThis->host_.onStateChanged();
            safeThis->repaint();
        });
    });
}

void RepairWizardView::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(26.0f, 20.0f);
    switch (step_)
    {
        case 0: paintScope(g, area); break;
        case 1: paintProgress(g, area); break;
        case 2: paintComplete(g, area); break;
        default: break;
    }
}

void RepairWizardView::paintScope(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Integrity Repair", area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Detect and fix missing or corrupted files without touching your projects or presets.",
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(14.0f);
    drawInfoBanner(g, area.removeFromTop(70.0f),
                   "Safe SHA-256 Integrity Verification",
                   "Compares your installation against the official release manifest at github.com/T03TU/Musika. "
                   "If you are offline, Musika falls back to the embedded installer payload when versions match.",
                   Theme::amber, Theme::amberBg);

    area.removeFromTop(16.0f);
    const auto card = area.removeFromTop(196.0f);
    Theme::drawCard(g, card, false, false, Theme::amber, 12.0f);

    g.setFont(Theme::uiFont(11.0f, juce::Font::bold));
    g.setColour(Theme::amber);
    g.drawText("SELECT REPAIR TASKS", juce::Rectangle<float>(card.getX() + 18.0f, card.getY() + 12.0f, 240.0f, 18.0f),
               juce::Justification::centredLeft, false);
}

void RepairWizardView::paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const
{
    auto head = area.removeFromTop(30.0f);
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(repairFailed_ ? Theme::coral : Theme::textPrimary);
    g.drawText(repairFailed_ ? "Repair Failed" : repairCancelled_ ? "Repair Cancelled" : "Scanning & Repairing",
               head.withTrimmedRight(140.0f), juce::Justification::centredLeft, false);

    const bool isPhase2 = progress_.stageIndex >= 1;
    Theme::drawPill(g, head.removeFromRight(126.0f).withHeight(22.0f),
                    isPhase2 ? "PHASE 2: REPAIR" : "PHASE 1: SCAN",
                    Theme::amberBg, Theme::amber.withAlpha(0.55f), Theme::amber, 9.5f, running_.load(), Theme::amber);

    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::textSecondary);
    g.drawText(failureMessage_.isNotEmpty() ? failureMessage_ : progress_.stageLabel,
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(8.0f);
    auto pctRow = area.removeFromTop(24.0f);
    g.setFont(Theme::monoFont(18.0f, juce::Font::bold));
    g.setColour(Theme::amber);
    g.drawText(juce::String(juce::jlimit(0, 100, static_cast<int>(std::round(progress_.pct)))) + "%",
               pctRow.removeFromLeft(64.0f), juce::Justification::centredLeft, false);
    g.setFont(Theme::monoFont(10.8f));
    g.setColour(Theme::textMuted);
    g.drawText(progress_.currentFile, pctRow, juce::Justification::centredLeft, true);

    area.removeFromTop(6.0f);
    Theme::drawProgressBar(g, area.removeFromTop(9.0f), progress_.pct, animPhase_,
                           repairFailed_ ? Theme::ProgressStyle::danger : Theme::ProgressStyle::repair, false);

    // Table border frame around viewport
    const auto tableBounds = diagViewport_.getBounds().toFloat().expanded(1.0f);
    g.setColour(Theme::borderSubtle);
    g.drawRoundedRectangle(tableBounds, 6.0f, 1.0f);
}

void RepairWizardView::paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto ringRect = juce::Rectangle<float>(66.0f, 66.0f).withCentre({ area.getCentreX(), area.getY() + 54.0f });
    Theme::drawSuccessRing(g, ringRect, Theme::amber, Theme::lime, false);

    g.setFont(Theme::uiFont(23.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Integrity Repair Complete", area.withY(ringRect.getBottom() + 16.0f).withHeight(30.0f),
               juce::Justification::centred, false);

    g.setFont(Theme::monoFont(11.0f));
    g.setColour(summary_.usedOfflineFallback ? Theme::amber : Theme::cyan);
    const juce::String srcText = "Source used: " + (summary_.sourceLabel.isNotEmpty() ? summary_.sourceLabel : "Embedded Payload")
                               + (summary_.usedOfflineFallback ? " (offline fallback)" : "");
    g.drawText(srcText, area.withY(ringRect.getBottom() + 48.0f).withHeight(20.0f),
               juce::Justification::centred, true);

    // 3 summary metric cards
    const float cardY = ringRect.getBottom() + 86.0f;
    const float gap = 12.0f;
    const float cw = (area.getWidth() - gap * 2.0f) / 3.0f;
    const float ch = 104.0f;

    struct Metric { juce::String value; juce::String label; juce::Colour col; };
    const std::array<Metric, 3> metrics {{
        { juce::String(summary_.filesScanned), "FILES SCANNED", Theme::cyan },
        { juce::String(summary_.issuesFixed), "ISSUES FIXED", Theme::amber },
        { "0", "USER PROJECTS TOUCHED", Theme::lime }
    }};

    for (int i = 0; i < 3; ++i)
    {
        const juce::Rectangle<float> r(area.getX() + i * (cw + gap), cardY, cw, ch);
        Theme::drawCard(g, r, false, i == 2, metrics[static_cast<std::size_t>(i)].col, 12.0f);
        g.setFont(Theme::monoFont(30.0f, juce::Font::bold));
        g.setColour(metrics[static_cast<std::size_t>(i)].col);
        g.drawText(metrics[static_cast<std::size_t>(i)].value, r.withHeight(62.0f).translated(0.0f, 8.0f),
                   juce::Justification::centred, false);
        g.setFont(Theme::uiFont(10.0f, juce::Font::bold));
        g.setColour(Theme::textSecondary);
        g.drawText(metrics[static_cast<std::size_t>(i)].label, r.withY(r.getY() + 68.0f).withHeight(22.0f),
                   juce::Justification::centred, true);
    }
}

void RepairWizardView::resized()
{
    auto area = getLocalBounds().reduced(26, 20);
    if (step_ == 0)
    {
        area.removeFromTop(182);
        coreCheck_.setBounds(area.removeFromTop(34).reduced(18, 0));
        assocCheck_.setBounds(area.removeFromTop(34).reduced(18, 0));
        cacheCheck_.setBounds(area.removeFromTop(34).reduced(18, 0));
        demosCheck_.setBounds(area.removeFromTop(34).reduced(18, 0));
    }
    else if (step_ == 1)
    {
        area.removeFromTop(108);
        const int logH = logDrawer_.preferredHeight();
        logDrawer_.setBounds(area.removeFromBottom(logH));
        area.removeFromBottom(8);
        diagViewport_.setBounds(area);
        diagTable_.setSize(std::max(1, area.getWidth() - 10), diagTable_.getDesiredHeight());
    }
}

} // namespace musika::installer::ui
