#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/AudioEngine.h"
#include "ui/MainWindow.h"

class MusikaApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Musika"; }
    const juce::String getApplicationVersion() override { return "0.3.0"; }
    bool moreThanOneInstanceAllowed() override
    {
        return getCommandLineParameterArray().contains("--scan-vst3");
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
        audioEngine.initialise();
        mainWindow = std::make_unique<musika::ui::MainWindow>(getApplicationName(), audioEngine);
    }

    void shutdown() override
    {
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
    musika::engine::AudioEngine audioEngine;
    std::unique_ptr<musika::ui::MainWindow> mainWindow;
};

START_JUCE_APPLICATION(MusikaApplication)
