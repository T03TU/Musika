// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <juce_gui_basics/juce_gui_basics.h>
#include <MusikaBranding.h>
#include "engine/AudioEngine.h"
#include "ProjectFileAssociation.h"
#include "ui/MainWindow.h"
#include "ui/StartupSplash.h"
#include <atomic>
#include <memory>

class MusikaApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Musika"; }
    const juce::String getApplicationVersion() override { return MUSIKA_VERSION; }
    bool moreThanOneInstanceAllowed() override
    {
        const auto args = getCommandLineParameterArray();
        return (args.size() == 1 && args[0] == "--register-file-types")
            || (args.size() == 3 && args[0] == "--scan-vst3");
    }

    void initialise(const juce::String&) override
    {
        const auto args = getCommandLineParameterArray();
        if (args.size() == 3 && args[0] == "--scan-vst3")
        {
            musika::plugins::PluginManager scanner;
            if (args[1] == "installed")
                scanner.scanDefaultWindowsVst3Paths();
            else
                scanner.scanDirectory(juce::File(args[1]));
            setApplicationReturnValue(scanner.saveKnownPlugins(juce::File(args[2])) ? 0 : 1);
            quit();
            return;
        }
        if (args.size() == 1 && args[0] == "--register-file-types")
        {
            setApplicationReturnValue(musika::registerProjectFileAssociation() ? 0 : 1);
            quit();
            return;
        }

        musika::registerProjectFileAssociation();
        queueProjectArgument(args);

        startupAlive->store(true, std::memory_order_release);
        startupConfig = musika::ui::loadStartupConfig(musika::ui::defaultWorkspaceXmlFile());

        const auto icon = juce::ImageCache::getFromMemory(MusikaBranding::musika_png,
                                                          MusikaBranding::musika_pngSize);
        splashWindow = std::make_unique<musika::ui::StartupSplashWindow>(
            startupConfig.themePreset,
            startupConfig.themeOverrides,
            icon,
            MUSIKA_VERSION);
        splashWindow->show();
        splashWindow->setStage(musika::ui::SplashStage::audioEngine);

        runStartupStages();
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        const auto args = juce::StringArray::fromTokens(commandLine, true);
        if (startupComplete && mainWindow != nullptr)
            openProjectArgument(args);
        else
            queueProjectArgument(args);
    }

    void shutdown() override
    {
        startupAlive->store(false, std::memory_order_release);
        if (mainWindow != nullptr)
            if (auto* content = mainWindow->contentComponent())
                content->cancelStartupWorkers();
        splashWindow.reset();
        audioEngine.shutdown();
        mainWindow.reset();
        audioEngine.shutdown();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr && startupComplete)
            mainWindow->closeButtonPressed();
        else
            quit();
    }

private:
    void runStartupStages()
    {
        const auto alive = startupAlive;
        juce::MessageManager::callAsync([this, alive]
        {
            if (!alive->load(std::memory_order_acquire))
                return;

            // Stage 1: Initialize 32-bit float audio engine with saved DEVICESETUP XML (avoids double reopen)
            audioEngine.initialise(startupConfig.audioDeviceSetupXml.get());
            startupConfig.audioDeviceSetupXml.reset();

            if (splashWindow != nullptr)
                splashWindow->setStage(musika::ui::SplashStage::workspaceSettings);

            juce::MessageManager::callAsync([this, alive]
            {
                if (!alive->load(std::memory_order_acquire))
                    return;

                // Stage 2: Construct MainWindow shell & load workspace preferences (skip audio device reinit)
                mainWindow = std::make_unique<musika::ui::MainWindow>(
                    getApplicationName(), audioEngine, /*deferStartup=*/true, /*skipAudioDeviceReinit=*/true);

                if (splashWindow != nullptr)
                    splashWindow->setStage(musika::ui::SplashStage::pluginCatalog);

                juce::MessageManager::callAsync([this, alive]
                {
                    if (!alive->load(std::memory_order_acquire) || mainWindow == nullptr)
                        return;

                    auto* content = mainWindow->contentComponent();
                    if (content == nullptr)
                        return;

                    // Stage 3: Load VST3 plugin catalog
                    content->runStartupPluginCatalog();

                    if (splashWindow != nullptr)
                        splashWindow->setStage(musika::ui::SplashStage::sampleLibrary);

                    // Stage 4: Index managed sample library folders on a cancellable background thread
                    content->startStartupLibraryScan([this, alive]
                    {
                        if (!alive->load(std::memory_order_acquire) || mainWindow == nullptr)
                            return;

                        if (splashWindow != nullptr)
                            splashWindow->setStage(musika::ui::SplashStage::workspaceUi);

                        juce::MessageManager::callAsync([this, alive]
                        {
                            if (!alive->load(std::memory_order_acquire) || mainWindow == nullptr)
                                return;

                            auto* ui = mainWindow->contentComponent();
                            if (ui == nullptr)
                                return;

                            // Stage 5: Build Workspace UI, Browser state & default project
                            ui->runStartupWorkspaceUi();

                            if (splashWindow != nullptr)
                                splashWindow->setStage(musika::ui::SplashStage::routingAndMidi);

                            juce::MessageManager::callAsync([this, alive]
                            {
                                if (!alive->load(std::memory_order_acquire) || mainWindow == nullptr)
                                    return;

                                auto* routing = mainWindow->contentComponent();
                                if (routing == nullptr)
                                    return;

                                // Stage 6: Wire mixer audio inputs, focus listener, startup tools & 30 Hz timer
                                routing->runStartupRoutingAndMidi();

                                const bool hasPendingProject = pendingProjectFile.existsAsFile()
                                    && pendingProjectFile.hasFileExtension("musika");
                                if (hasPendingProject)
                                {
                                    if (splashWindow != nullptr)
                                        splashWindow->setStage(musika::ui::SplashStage::openingProject);
                                    const auto toOpen = pendingProjectFile;
                                    pendingProjectFile = {};
                                    mainWindow->openProjectFromShell(toOpen);
                                }

                                finishStartup();
                            });
                        });
                    });
                });
            });
        });
    }

    void finishStartup()
    {
        startupComplete = true;
        if (splashWindow != nullptr)
            splashWindow->setStage(musika::ui::SplashStage::ready);

        const auto alive = startupAlive;
        // Brief READY settle (~220 ms) before revealing fullscreen MainWindow & fading out splash
        juce::Timer::callAfterDelay(220, [this, alive]
        {
            if (!alive->load(std::memory_order_acquire))
                return;

            if (mainWindow != nullptr)
                mainWindow->revealFromSplash();

            if (splashWindow != nullptr)
            {
                splashWindow->toFront(false);
                splashWindow->beginFadeOut([this, alive]
                {
                    if (!alive->load(std::memory_order_acquire))
                        return;
                    splashWindow.reset();
                    if (mainWindow != nullptr)
                        mainWindow->toFront(true);
                }, 280);
            }
        });
    }

    void queueProjectArgument(const juce::StringArray& args)
    {
        if (args.size() != 1)
            return;
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(args[0].unquoted());
        if (file.hasFileExtension("musika"))
            pendingProjectFile = file;
    }

    void openProjectArgument(const juce::StringArray& args)
    {
        if (!mainWindow || args.size() != 1)
            return;
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(args[0].unquoted());
        if (file.hasFileExtension("musika"))
            mainWindow->openProjectFromShell(file);
    }

    std::shared_ptr<std::atomic<bool>> startupAlive { std::make_shared<std::atomic<bool>>(true) };
    musika::ui::StartupConfig startupConfig;
    juce::File pendingProjectFile;
    bool startupComplete { false };
    musika::engine::AudioEngine audioEngine;
    std::unique_ptr<musika::ui::MainWindow> mainWindow;
    std::unique_ptr<musika::ui::StartupSplashWindow> splashWindow;
};

START_JUCE_APPLICATION(MusikaApplication)
