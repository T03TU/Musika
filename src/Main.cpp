// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/AudioEngine.h"
#include "ProjectFileAssociation.h"
#include "ui/MainWindow.h"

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
        audioEngine.initialise();
        mainWindow = std::make_unique<musika::ui::MainWindow>(getApplicationName(), audioEngine);
        openProjectArgument(args);
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        openProjectArgument(juce::StringArray::fromTokens(commandLine, true));
    }

    void shutdown() override
    {
        audioEngine.shutdown();
        mainWindow.reset();
        audioEngine.shutdown();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr)
            mainWindow->closeButtonPressed();
        else
            quit();
    }

private:
    void openProjectArgument(const juce::StringArray& args)
    {
        if (!mainWindow || args.size() != 1)
            return;
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(args[0].unquoted());
        if (file.hasFileExtension("musika"))
            mainWindow->openProjectFromShell(file);
    }

    musika::engine::AudioEngine audioEngine;
    std::unique_ptr<musika::ui::MainWindow> mainWindow;
};

START_JUCE_APPLICATION(MusikaApplication)
