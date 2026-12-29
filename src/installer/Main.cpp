// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "InstallerTypes.h"
#include "InstallEngine.h"
#include "WindowsIntegration.h"
#include "ui/SetupWindow.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace musika::installer
{

class MusikaSetupApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return kSetupAppName; }
    const juce::String getApplicationVersion() override { return kCurrentVersion; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise(const juce::String& commandLine) override
    {
        opts_ = CliOptions::parseCommandLine(commandLine);
        currentExe_ = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        WindowsIntegration::cleanupStaleTempCopies();

        // Headless silent install / update / repair / uninstall
        if (opts_.silent)
        {
            const int exitCode = InstallEngine::runSilent(opts_);
            setApplicationReturnValue(exitCode);
            quit();
            return;
        }

        // Self-copy relaunch when MusikaMaintenance.exe runs from inside $INSTDIR
        // so update/uninstall can safely replace or delete $INSTDIR without locking itself.
        if (!opts_.deleteSelf
            && (opts_.mode == SetupMode::update || opts_.mode == SetupMode::uninstall))
        {
            const auto state = WindowsIntegration::detectInstalledState();
            const juce::File instDir = opts_.installDir.exists() ? opts_.installDir : state.installDir;
            if (instDir.exists() && isPathWithinDirectory(currentExe_, instDir))
            {
                CliOptions relaunch = opts_;
                relaunch.targetDir = instDir;
                if (WindowsIntegration::spawnSelfCopyForMaintenance(relaunch))
                {
                    quit();
                    return;
                }
            }
        }

        // Pick a sensible initial mode if none was specified on CLI
        SetupMode startMode = opts_.mode;
        if (!opts_.modeExplicit)
        {
            const auto state = WindowsIntegration::detectInstalledState();
            if (!state.installed)
                startMode = SetupMode::hub;
        }

        mainWindow_ = std::make_unique<ui::SetupWindow>(startMode, opts_.deleteSelf);
    }

    void shutdown() override
    {
        mainWindow_.reset();
        if (opts_.deleteSelf && currentExe_.existsAsFile())
            WindowsIntegration::scheduleDeleteSelfOnExit(currentExe_);
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    CliOptions opts_;
    juce::File currentExe_;
    std::unique_ptr<ui::SetupWindow> mainWindow_;
};

} // namespace musika::installer

START_JUCE_APPLICATION(musika::installer::MusikaSetupApplication)
