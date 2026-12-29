// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "InstallWizardView.h"
#include "MusikaInstallerBranding.h"

namespace musika::installer::ui
{

InstallWizardView::InstallWizardView(WizardHost host)
    : host_(std::move(host))
{
    stageLabels_ = {
        "Preparing install location",
        "Extracting embedded payload",
        "Verifying SHA-256 & applying files",
        "Configuring shortcuts & .musika association",
        "Finalizing installation manifest"
    };

    // License controls
    licenseEditor_.setMultiLine(true);
    licenseEditor_.setReadOnly(true);
    licenseEditor_.setScrollbarsShown(true);
    licenseEditor_.setCaretVisible(false);
    licenseEditor_.setFont(Theme::monoFont(10.6f));
    licenseEditor_.setIndents(12, 10);
    licenseEditor_.setColour(juce::TextEditor::backgroundColourId, Theme::terminalBg);
    licenseEditor_.setColour(juce::TextEditor::textColourId, Theme::textSecondary);
    licenseEditor_.setColour(juce::TextEditor::outlineColourId, Theme::borderSubtle);
    licenseEditor_.setColour(juce::TextEditor::focusedOutlineColourId, Theme::borderStrong);
    loadLicenseText();
    addChildComponent(licenseEditor_);

    acceptLicenseCheck_.onClick = [this]
    {
        if (host_.onStateChanged)
            host_.onStateChanged();
        repaint();
    };
    addChildComponent(acceptLicenseCheck_);

    // Options controls
    installDirEditor_.setFont(Theme::monoFont(11.5f));
    installDirEditor_.setText(WindowsIntegration::defaultInstallDir().getFullPathName(), false);
    installDirEditor_.onTextChange = [this] { refreshDiskMetrics(); repaint(); };
    addChildComponent(installDirEditor_);

    userDataDirEditor_.setFont(Theme::monoFont(11.5f));
    userDataDirEditor_.setText(WindowsIntegration::defaultUserDataDir().getFullPathName(), false);
    userDataDirEditor_.onTextChange = [this] { refreshDiskMetrics(); repaint(); };
    addChildComponent(userDataDirEditor_);

    browseInstallBtn_.onClick = [this] { browseFolder(installDirEditor_, "Choose Musika Install Folder"); };
    browseUserDataBtn_.onClick = [this] { browseFolder(userDataDirEditor_, "Choose Musika User Data Folder"); };
    addChildComponent(browseInstallBtn_);
    addChildComponent(browseUserDataBtn_);

    demosCheck_.setToggleState(true, juce::dontSendNotification);
    desktopShortcutCheck_.setToggleState(true, juce::dontSendNotification);
    fileAssocCheck_.setToggleState(true, juce::dontSendNotification);
    demosCheck_.onClick = [this] { repaint(); };
    addChildComponent(demosCheck_);
    addChildComponent(desktopShortcutCheck_);
    addChildComponent(fileAssocCheck_);

    // Live progress controls
    pauseBtn_.onClick = [this]
    {
        const bool next = !paused_.load();
        paused_.store(next);
        pauseBtn_.setButtonText(next ? "Resume" : "Pause");
        logDrawer_.appendLine("INFO", next ? "Installation paused by user." : "Installation resumed.");
        repaint();
    };
    addChildComponent(pauseBtn_);

    logDrawer_.onToggle = [this](bool) { resized(); repaint(); };
    addChildComponent(logDrawer_);

    // Complete controls
    launchCheck_.setToggleState(true, juce::dontSendNotification);
    userGuideCheck_.setToggleState(false, juce::dontSendNotification);
    addChildComponent(launchCheck_);
    addChildComponent(userGuideCheck_);

    refreshDiskMetrics();
    updateVisibility();
}

InstallWizardView::~InstallWizardView()
{
    cancelRequested_.store(true);
    paused_.store(false);
    if (worker_.joinable())
        worker_.join();
}

juce::StringArray InstallWizardView::stepLabels()
{
    return { "Welcome", "License", "Destination", "Installing", "Complete" };
}

void InstallWizardView::reset()
{
    if (running_.load())
        return;

    step_ = 0;
    installFailed_ = false;
    installCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    summary_ = {};
    paused_.store(false);
    cancelRequested_.store(false);
    pauseBtn_.setButtonText("Pause");
    logDrawer_.clear();
    refreshDiskMetrics();
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void InstallWizardView::setAnimPhase(double phase)
{
    animPhase_ = phase;
    if (step_ == 3 && running_.load())
        repaint();
}

void InstallWizardView::loadLicenseText()
{
    juce::String text;
    if (MusikaInstallerBranding::LICENSE != nullptr && MusikaInstallerBranding::LICENSESize > 0)
    {
        text = juce::String::fromUTF8(MusikaInstallerBranding::LICENSE,
                                      MusikaInstallerBranding::LICENSESize);
    }
    if (MusikaInstallerBranding::NOTICE_md != nullptr && MusikaInstallerBranding::NOTICE_mdSize > 0)
    {
        text << "\n\n============================================================\n"
             << "THIRD-PARTY NOTICES (NOTICE.md)\n"
             << "============================================================\n\n"
             << juce::String::fromUTF8(MusikaInstallerBranding::NOTICE_md,
                                       MusikaInstallerBranding::NOTICE_mdSize);
    }
    if (text.isEmpty())
        text = "GNU Affero General Public License v3.0 or later (AGPL-3.0-or-later)\n"
               "Copyright (C) 2026 MusikaAudio\nhttps://github.com/T03TU/Musika";
    licenseEditor_.setText(text, false);
    licenseEditor_.moveCaretToTop(false);
}

void InstallWizardView::browseFolder(juce::TextEditor& target, const juce::String& title)
{
    const juce::File initial(target.getText().trim());
    fileChooser_ = std::make_unique<juce::FileChooser>(title, initial.exists() ? initial : juce::File::getSpecialLocation(juce::File::userHomeDirectory));
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this, &target](const juce::FileChooser& chooser)
                              {
                                  const auto chosen = chooser.getResult();
                                  if (chosen != juce::File())
                                  {
                                      target.setText(chosen.getFullPathName(), true);
                                      refreshDiskMetrics();
                                      repaint();
                                  }
                              });
}

void InstallWizardView::refreshDiskMetrics()
{
    const juce::File installDir(installDirEditor_.getText().trim());
    const juce::File userDir(userDataDirEditor_.getText().trim());
    availDiskBytes_ = WindowsIntegration::availableDiskBytes(installDir);
    userDataCloudSynced_ = WindowsIntegration::isCloudSyncedPath(userDir);
}

void InstallWizardView::updateVisibility()
{
    licenseEditor_.setVisible(step_ == 1);
    acceptLicenseCheck_.setVisible(step_ == 1);

    installDirEditor_.setVisible(step_ == 2);
    userDataDirEditor_.setVisible(step_ == 2);
    browseInstallBtn_.setVisible(step_ == 2);
    browseUserDataBtn_.setVisible(step_ == 2);
    demosCheck_.setVisible(step_ == 2);
    desktopShortcutCheck_.setVisible(step_ == 2);
    fileAssocCheck_.setVisible(step_ == 2);

    pauseBtn_.setVisible(step_ == 3 && running_.load());
    logDrawer_.setVisible(step_ == 3);

    launchCheck_.setVisible(step_ == 4 && summary_.result.ok);
    userGuideCheck_.setVisible(step_ == 4 && summary_.result.ok);

    resized();
}

FooterState InstallWizardView::getFooterState() const
{
    FooterState f;
    f.nextVariant = StudioButton::Variant::primary;
    switch (step_)
    {
        case 0:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = "Continue";
            f.statusText = "Step 1 of 5  |  Musika v" + juce::String(kCurrentVersion);
            break;
        case 1:
            f.showBack = true;
            f.backText = "Back";
            f.nextText = "I Agree";
            f.nextEnabled = acceptLicenseCheck_.getToggleState();
            f.statusText = acceptLicenseCheck_.getToggleState()
                               ? "License accepted"
                               : "Accept GNU AGPL-3.0-or-later to continue";
            break;
        case 2:
            f.showBack = true;
            f.backText = "Back";
            f.nextText = "Install Now";
            f.nextEnabled = installDirEditor_.getText().trim().isNotEmpty()
                         && userDataDirEditor_.getText().trim().isNotEmpty();
            f.statusText = userDataCloudSynced_
                               ? "Warning: OneDrive path selected for User Data"
                               : "Estimated install size: ~125 MB";
            break;
        case 3:
            f.showBack = false;
            f.showNext = true;
            if (running_.load())
            {
                f.nextText = "Cancel";
                f.nextVariant = StudioButton::Variant::secondary;
                f.statusText = paused_.load() ? "Paused" : progress_.stageLabel;
            }
            else if (installFailed_ || installCancelled_)
            {
                f.showBack = true;
                f.backText = "Hub";
                f.nextText = "Retry";
                f.nextVariant = StudioButton::Variant::primary;
                f.statusText = installCancelled_ ? "Installation cancelled" : "Installation failed";
            }
            else
            {
                f.nextText = "Finish";
                f.statusText = "Installation complete";
            }
            break;
        case 4:
            f.showBack = true;
            f.backText = "Hub";
            f.nextText = launchCheck_.getToggleState() ? "Launch & Close" : "Close";
            f.statusText = summary_.result.ok ? "Musika is ready to make music" : "Setup finished with errors";
            break;
        default:
            break;
    }
    return f;
}

void InstallWizardView::onBack()
{
    if (running_.load())
        return;

    if (step_ == 0 || step_ == 3 || step_ == 4)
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

void InstallWizardView::onNext()
{
    if (step_ == 0)
    {
        step_ = 1;
    }
    else if (step_ == 1)
    {
        if (!acceptLicenseCheck_.getToggleState())
            return;
        step_ = 2;
        refreshDiskMetrics();
    }
    else if (step_ == 2)
    {
        step_ = 3;
        startInstall();
    }
    else if (step_ == 3)
    {
        if (running_.load())
        {
            if (host_.onShowConfirm)
            {
                host_.onShowConfirm("Cancel Installation?",
                                    "Stopping setup now may leave partial files in the destination folder. Are you sure you want to cancel?",
                                    "Cancel Setup", StudioButton::Variant::danger,
                                    [this] { requestCancel(); });
            }
            else
            {
                requestCancel();
            }
            return;
        }
        if (installFailed_ || installCancelled_)
        {
            startInstall();
            return;
        }
        step_ = 4;
    }
    else if (step_ == 4)
    {
        if (summary_.result.ok)
        {
            if (userGuideCheck_.getToggleState())
                WindowsIntegration::openUrlInBrowser(kUserGuideUrl);
            if (launchCheck_.getToggleState())
                WindowsIntegration::launchExecutable(summary_.installDir.getChildFile(kMusikaExeName));
        }
        if (host_.onRequestClose)
            host_.onRequestClose();
        return;
    }

    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();
    repaint();
}

void InstallWizardView::requestCancel()
{
    cancelRequested_.store(true);
    paused_.store(false);
    logDrawer_.appendLine("WARN", "Cancellation requested...");
}

void InstallWizardView::startInstall()
{
    if (worker_.joinable())
        worker_.join();

    installFailed_ = false;
    installCancelled_ = false;
    failureMessage_.clear();
    progress_ = {};
    progress_.stageLabel = "Preparing installation...";
    paused_.store(false);
    cancelRequested_.store(false);
    running_.store(true);
    pauseBtn_.setButtonText("Pause");
    logDrawer_.clear();
    logDrawer_.appendLine("INFO", "Starting Musika Studio Setup v" + juce::String(kCurrentVersion));
    updateVisibility();
    if (host_.onStateChanged)
        host_.onStateChanged();

    InstallOptions opts;
    opts.installDir = juce::File(installDirEditor_.getText().trim());
    opts.userDataDir = juce::File(userDataDirEditor_.getText().trim());
    opts.installDemos = demosCheck_.getToggleState();
    opts.createDesktopShortcut = desktopShortcutCheck_.getToggleState();
    opts.associateMusikaFiles = fileAssocCheck_.getToggleState();
    opts.launchAfter = false;

    auto safeThis = juce::Component::SafePointer<InstallWizardView>(this);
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
        auto result = engine.runInstall(opts, cb);

        juce::MessageManager::callAsync([safeThis, result]
        {
            if (safeThis == nullptr) return;
            safeThis->summary_ = result;
            safeThis->running_.store(false);
            safeThis->paused_.store(false);
            if (result.result.ok)
            {
                safeThis->progress_.pct = 100.0;
                safeThis->progress_.stageLabel = "Installation complete!";
                safeThis->step_ = 4;
                if (safeThis->host_.onRefreshSystemState)
                    safeThis->host_.onRefreshSystemState();
            }
            else if (result.result.cancelled)
            {
                safeThis->installCancelled_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
            }
            else
            {
                safeThis->installFailed_ = true;
                safeThis->failureMessage_ = result.result.errorMessage;
                if (safeThis->host_.onShowError)
                    safeThis->host_.onShowError("Installation Failed", result.result.errorMessage);
            }
            safeThis->updateVisibility();
            if (safeThis->host_.onStateChanged)
                safeThis->host_.onStateChanged();
            safeThis->repaint();
        });
    });
}

void InstallWizardView::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(26.0f, 20.0f);
    switch (step_)
    {
        case 0: paintWelcome(g, area); break;
        case 1: paintLicense(g, area); break;
        case 2: paintOptions(g, area); break;
        case 3: paintProgress(g, area); break;
        case 4: paintComplete(g, area); break;
        default: break;
    }
}

void InstallWizardView::paintWelcome(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(22.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Welcome to Musika Studio", area.removeFromTop(30.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.5f));
    g.setColour(Theme::textSecondary);
    g.drawText("Install Musika v" + juce::String(kCurrentVersion) + " for Windows x64 - fast, self-contained, zero bloat.",
               area.removeFromTop(22.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(16.0f);

    struct Feature { const char* title; const char* desc; const char* tag; juce::Colour col; };
    const std::array<Feature, 4> features {{
        { "32-bit Float DSP Engine", "Low-latency WASAPI/ASIO mixing, automation, sidechain & lossless export.", "AUDIO", Theme::cyan },
        { "Built-in Synths Included", "HEXION, OCTAFORM & KINETIK synthesizers ready out of the box.", "SYNTHS", Theme::mint },
        { "Sandboxed VST3 Host", "Scan & run third-party VST3 plugins safely with automatic cache repair.", "PLUGINS", Theme::lime },
        { "Universal Looper & Splash", "Seamless loop recording, smart startup screen & lane color organization.", "WORKFLOW", Theme::cyan }
    }};

    const float gap = 12.0f;
    const float cardW = (area.getWidth() - gap) * 0.5f;
    const float cardH = 92.0f;
    for (int i = 0; i < 4; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        const juce::Rectangle<float> r(area.getX() + col * (cardW + gap),
                                       area.getY() + row * (cardH + gap),
                                       cardW, cardH);
        Theme::drawCard(g, r, false, false, features[static_cast<std::size_t>(i)].col, 12.0f);

        auto inner = r.reduced(15.0f, 12.0f);
        auto top = inner.removeFromTop(22.0f);
        Theme::drawPill(g, top.removeFromRight(66.0f), features[static_cast<std::size_t>(i)].tag,
                        features[static_cast<std::size_t>(i)].col.withAlpha(0.14f),
                        features[static_cast<std::size_t>(i)].col.withAlpha(0.42f),
                        features[static_cast<std::size_t>(i)].col, 9.0f);
        g.setFont(Theme::uiFont(13.5f, juce::Font::bold));
        g.setColour(Theme::textPrimary);
        g.drawText(features[static_cast<std::size_t>(i)].title, top, juce::Justification::centredLeft, true);

        inner.removeFromTop(6.0f);
        g.setFont(Theme::uiFont(11.3f));
        g.setColour(Theme::textSecondary);
        g.drawFittedText(features[static_cast<std::size_t>(i)].desc, inner.toNearestInt(),
                         juce::Justification::topLeft, 3, 0.96f);
    }

    area.removeFromTop(cardH * 2.0f + gap + 18.0f);

    const auto reqCard = area.removeFromTop(90.0f);
    Theme::drawCard(g, reqCard, false, false, Theme::cyan, 12.0f);
    auto ri = reqCard.reduced(16.0f, 12.0f);
    g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
    g.setColour(Theme::cyan);
    g.drawText("SYSTEM REQUIREMENTS & PACKAGE", ri.removeFromTop(18.0f), juce::Justification::centredLeft, false);

    ri.removeFromTop(6.0f);
    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("OS: Windows 10 / 11 (64-bit)     Disk: ~125 MB required     License: AGPL-3.0-or-later",
               ri.removeFromTop(18.0f), juce::Justification::centredLeft, true);
    g.drawText("User Data: Separate Documents\\Musika folder (projects & presets stay portable)",
               ri.removeFromTop(18.0f), juce::Justification::centredLeft, true);
}

void InstallWizardView::paintLicense(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("License Agreement", area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Musika is free and open-source software licensed under GNU AGPL-3.0-or-later.",
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);
}

void InstallWizardView::paintOptions(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Components & Destination", area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.0f));
    g.setColour(Theme::textSecondary);
    g.drawText("Choose where to install Musika and where to store portable projects, audio & presets.",
               area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(14.0f);
    g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
    g.setColour(Theme::textSecondary);
    g.drawText("INSTALL FOLDER", area.removeFromTop(18.0f), juce::Justification::centredLeft, false);
    area.removeFromTop(38.0f);

    auto dataLabelRow = area.removeFromTop(20.0f);
    g.setColour(Theme::textSecondary);
    g.drawText("USER DATA FOLDER (PROJECTS, AUDIO & PRESETS)", dataLabelRow.removeFromLeft(340.0f),
               juce::Justification::centredLeft, false);
    if (userDataCloudSynced_)
    {
        Theme::drawPill(g, dataLabelRow.removeFromRight(176.0f).withHeight(18.0f),
                        "OneDrive sync detected", Theme::amberBg, Theme::amber.withAlpha(0.55f), Theme::amber, 9.8f, true, Theme::amber);
    }
    area.removeFromTop(40.0f);

    // Components card
    const auto compCard = area.removeFromTop(136.0f);
    Theme::drawCard(g, compCard, false, false, Theme::cyan, 12.0f);
    auto ci = compCard.reduced(16.0f, 10.0f);
    auto reqRow = ci.removeFromTop(26.0f);
    Theme::drawCheckIcon(g, reqRow.removeFromLeft(18.0f).reduced(2.0f, 5.0f), Theme::lime, 2.2f);
    reqRow.removeFromLeft(8.0f);
    g.setFont(Theme::uiFont(12.5f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Musika Core + Built-in Synths (HEXION, OCTAFORM, KINETIK)", reqRow.withTrimmedRight(80.0f),
               juce::Justification::centredLeft, true);
    Theme::drawPill(g, reqRow.removeFromRight(72.0f).withHeight(19.0f), "REQUIRED",
                    Theme::successBg, Theme::lime.withAlpha(0.45f), Theme::lime, 9.2f);

    area.removeFromTop(12.0f);
    // Disk space bar
    const auto diskCard = area.removeFromTop(52.0f);
    Theme::drawCard(g, diskCard, false, false, Theme::cyan, 10.0f);
    auto di = diskCard.reduced(14.0f, 8.0f);
    const std::int64_t requiredBytes = (demosCheck_.getToggleState() ? 132 : 124) * 1024LL * 1024LL;
    auto diskTextRow = di.removeFromTop(18.0f);
    g.setFont(Theme::uiFont(11.3f, juce::Font::bold));
    g.setColour(Theme::textSecondary);
    g.drawText("Space required: " + Theme::formatBytes(requiredBytes), diskTextRow, juce::Justification::centredLeft, false);
    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::lime);
    g.drawText("Available: " + Theme::formatBytes(availDiskBytes_), diskTextRow, juce::Justification::centredRight, false);
    di.removeFromTop(6.0f);
    const double usagePct = (availDiskBytes_ > 0) ? juce::jlimit(2.0, 100.0, 100.0 * static_cast<double>(requiredBytes) / static_cast<double>(availDiskBytes_)) : 4.0;
    Theme::drawProgressBar(g, di.removeFromTop(7.0f), usagePct, 0.0, Theme::ProgressStyle::brand, true);
}

void InstallWizardView::paintProgress(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const juce::String heading = installFailed_ ? "Installation Failed"
                               : installCancelled_ ? "Installation Cancelled"
                               : paused_.load() ? "Installation Paused"
                               : "Installing Musika...";
    g.setFont(Theme::uiFont(21.0f, juce::Font::bold));
    g.setColour(installFailed_ ? Theme::coral : Theme::textPrimary);
    g.drawText(heading, area.removeFromTop(28.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.2f));
    g.setColour(Theme::textSecondary);
    const juce::String sub = failureMessage_.isNotEmpty()
                                 ? failureMessage_
                                 : (progress_.currentFile.isNotEmpty() ? progress_.currentFile : progress_.stageLabel);
    g.drawText(sub, area.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(10.0f);
    auto pctRow = area.removeFromTop(28.0f);
    g.setFont(Theme::monoFont(22.0f, juce::Font::bold));
    g.setColour(installFailed_ ? Theme::coral : Theme::cyan);
    g.drawText(juce::String(juce::jlimit(0, 100, static_cast<int>(std::round(progress_.pct)))) + "%",
               pctRow.removeFromLeft(78.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::monoFont(11.0f));
    g.setColour(Theme::textMuted);
    const auto timing = "Elapsed " + Theme::formatDuration(progress_.elapsedSec)
                      + "   |   ETA " + Theme::formatDuration(progress_.etaSec);
    g.drawText(timing, pctRow.withTrimmedRight(96.0f), juce::Justification::centredLeft, true);

    area.removeFromTop(6.0f);
    Theme::drawProgressBar(g, area.removeFromTop(10.0f), progress_.pct, animPhase_,
                           installFailed_ ? Theme::ProgressStyle::danger : Theme::ProgressStyle::brand,
                           paused_.load());

    area.removeFromTop(18.0f);
    const auto stageCard = area.removeFromTop(168.0f);
    Theme::drawCard(g, stageCard, false, false, Theme::cyan, 12.0f);
    drawStageChecklist(g, stageCard.reduced(16.0f, 12.0f), stageLabels_,
                       progress_.stageIndex, !running_.load() && !installFailed_ && !installCancelled_,
                       installFailed_ || installCancelled_, animPhase_, Theme::cyan);
}

void InstallWizardView::paintComplete(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto ringRect = juce::Rectangle<float>(68.0f, 68.0f).withCentre({ area.getCentreX(), area.getY() + 56.0f });
    Theme::drawSuccessRing(g, ringRect, Theme::cyan, Theme::lime, false);

    g.setFont(Theme::uiFont(24.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Musika is Installed", area.withY(ringRect.getBottom() + 18.0f).withHeight(32.0f),
               juce::Justification::centred, false);

    g.setFont(Theme::uiFont(12.5f));
    g.setColour(Theme::textSecondary);
    g.drawText("Version v" + (summary_.installedVersion.isNotEmpty() ? summary_.installedVersion : juce::String(kCurrentVersion))
               + " is ready. Your projects & presets live safely in your User Data folder.",
               area.withY(ringRect.getBottom() + 50.0f).withHeight(22.0f),
               juce::Justification::centred, true);

    const auto infoCard = juce::Rectangle<float>(area.getX(), ringRect.getBottom() + 86.0f, area.getWidth(), 116.0f);
    Theme::drawCard(g, infoCard, false, false, Theme::lime, 12.0f);
    auto ii = infoCard.reduced(18.0f, 14.0f);
    const auto row = [&](const juce::String& label, const juce::String& value, juce::Colour valCol)
    {
        auto r = ii.removeFromTop(26.0f);
        g.setFont(Theme::uiFont(11.5f, juce::Font::bold));
        g.setColour(Theme::textMuted);
        g.drawText(label, r.removeFromLeft(130.0f), juce::Justification::centredLeft, false);
        g.setFont(Theme::monoFont(11.2f));
        g.setColour(valCol);
        g.drawText(value, r, juce::Justification::centredLeft, true);
    };
    row("INSTALL PATH", summary_.installDir.getFullPathName(), Theme::textPrimary);
    row("USER DATA", summary_.userDataDir.getFullPathName(), Theme::textPrimary);
    row("TOTAL WRITTEN", Theme::formatBytes(summary_.bytesWritten) + " (" + juce::String(summary_.filesProcessed) + " files)", Theme::lime);
}

void InstallWizardView::resized()
{
    auto area = getLocalBounds().reduced(26, 20);

    if (step_ == 1)
    {
        area.removeFromTop(60);
        acceptLicenseCheck_.setBounds(area.removeFromBottom(32));
        area.removeFromBottom(10);
        licenseEditor_.setBounds(area);
    }
    else if (step_ == 2)
    {
        area.removeFromTop(80);
        auto row1 = area.removeFromTop(30);
        browseInstallBtn_.setBounds(row1.removeFromRight(92));
        row1.removeFromRight(8);
        installDirEditor_.setBounds(row1);

        area.removeFromTop(28);
        auto row2 = area.removeFromTop(30);
        browseUserDataBtn_.setBounds(row2.removeFromRight(92));
        row2.removeFromRight(8);
        userDataDirEditor_.setBounds(row2);

        area.removeFromTop(48);
        demosCheck_.setBounds(area.removeFromTop(28).reduced(16, 0));
        desktopShortcutCheck_.setBounds(area.removeFromTop(28).reduced(16, 0));
        fileAssocCheck_.setBounds(area.removeFromTop(28).reduced(16, 0));
    }
    else if (step_ == 3)
    {
        auto top = area;
        top.removeFromTop(58);
        pauseBtn_.setBounds(top.removeFromTop(28).removeFromRight(88));

        const int logH = logDrawer_.preferredHeight();
        logDrawer_.setBounds(area.removeFromBottom(logH));
    }
    else if (step_ == 4)
    {
        auto bottom = area.withY(290).withHeight(72);
        launchCheck_.setBounds(bottom.removeFromTop(32).withSizeKeepingCentre(260, 28));
        userGuideCheck_.setBounds(bottom.removeFromTop(32).withSizeKeepingCentre(260, 28));
    }
}

} // namespace musika::installer::ui
