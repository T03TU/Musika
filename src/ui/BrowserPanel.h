#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../storage/DirectoryManager.h"

namespace musika::ui
{

/**
 * FL Studio-style left-side Browser & Directory Manager panel.
 * Displays indexed samples, supports instant search, folder management, and click-to-preview.
 */
class BrowserPanel : public juce::Component,
                     private juce::ListBoxModel,
                     private juce::ChangeListener
{
public:
    BrowserPanel(musika::storage::DirectoryManager& dirManager,
                 juce::AudioDeviceManager& deviceManager);
    ~BrowserPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void refreshList();
    void stopPreview();
    void setOutputGain(float gain) noexcept { previewPlayer.setGain(gain * 0.5f); }
    std::function<void(const juce::File&)> onAddSample;
    std::function<void()> onLibraryChanged;

private:
    int getNumRows() override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged(int row) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void returnKeyPressed(int row) override;

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void previewSample(const juce::File& file);
    void promptAddFolder();

    musika::storage::DirectoryManager& directoryManager;
    juce::AudioDeviceManager& audioDeviceManager;

    juce::Label titleLabel { {}, "Library" };
    juce::TextButton addFolderButton { "+ Folder" };
    juce::TextButton addSampleButton { "Add to Rack" };
    juce::TextButton stopPreviewButton { "Stop preview" };
    juce::TextEditor searchBox;
    juce::ListBox sampleListBox;
    juce::Label emptyLabel;

    std::vector<musika::storage::IndexedSample> displayedSamples;

    juce::AudioFormatManager formatManager;
    juce::TimeSliceThread previewReader { "Musika Preview" };
    juce::AudioTransportSource previewTransport;
    juce::AudioSourcePlayer previewPlayer;
    std::unique_ptr<juce::AudioFormatReaderSource> currentReaderSource;
    std::unique_ptr<juce::FileChooser> fileChooser;
};

} // namespace musika::ui
