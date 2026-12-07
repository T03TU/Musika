#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/AudioEngine.h"
#include "ui/MainWindow.h"

class MusikaApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Musika"; }
    const juce::String getApplicationVersion() override { return "0.2.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String& /*commandLine*/) override
    {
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
