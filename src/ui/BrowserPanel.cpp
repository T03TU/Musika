#include "BrowserPanel.h"

namespace musika::ui
{

BrowserPanel::BrowserPanel(musika::storage::DirectoryManager& dirManager,
                           juce::AudioDeviceManager& deviceManager)
    : directoryManager(dirManager),
      audioDeviceManager(deviceManager)
{
    formatManager.registerBasicFormats();
    previewReader.startThread();
    previewPlayer.setSource(&previewTransport);
    previewPlayer.setGain(0.5f);
    audioDeviceManager.addAudioCallback(&previewPlayer);

    addAndMakeVisible(titleLabel);
    titleLabel.setFont(juce::FontOptions(15.0f, juce::Font::bold));

    addAndMakeVisible(addFolderButton);
    addFolderButton.onClick = [this] { promptAddFolder(); };

    addAndMakeVisible(addSampleButton);
    addSampleButton.setEnabled(false);
    addSampleButton.onClick = [this]
    {
        const int row = sampleListBox.getSelectedRow();
        if (onAddSample && juce::isPositiveAndBelow(row, getNumRows()))
            onAddSample(displayedSamples[static_cast<std::size_t>(row)].file);
    };

    addAndMakeVisible(searchBox);
    searchBox.setTextToShowWhenEmpty("Search samples...", juce::Colours::grey);
    searchBox.onTextChange = [this] { refreshList(); };

    addAndMakeVisible(sampleListBox);
    sampleListBox.setModel(this);
    sampleListBox.setRowHeight(24);
    sampleListBox.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xFF18191E));

    refreshList();
}

BrowserPanel::~BrowserPanel()
{
    sampleListBox.setModel(nullptr);
    previewTransport.stop();
    previewTransport.setSource(nullptr);
    previewPlayer.setSource(nullptr);
    audioDeviceManager.removeAudioCallback(&previewPlayer);
    previewReader.stopThread(2000);
}

void BrowserPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF202228));
}

void BrowserPanel::resized()
{
    auto area = getLocalBounds().reduced(6);
    auto header = area.removeFromTop(28);
    addFolderButton.setBounds(header.removeFromRight(72));
    titleLabel.setBounds(header);

    area.removeFromTop(6);
    searchBox.setBounds(area.removeFromTop(26));
    area.removeFromTop(6);
    addSampleButton.setBounds(area.removeFromBottom(30));
    area.removeFromBottom(6);
    sampleListBox.setBounds(area);
}

void BrowserPanel::refreshList()
{
    displayedSamples = directoryManager.searchSamples(searchBox.getText());
    sampleListBox.deselectAllRows();
    addSampleButton.setEnabled(false);
    sampleListBox.updateContent();
}

int BrowserPanel::getNumRows()
{
    return static_cast<int>(displayedSamples.size());
}

void BrowserPanel::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(displayedSamples.size()))
        return;

    if (rowIsSelected)
        g.fillAll(juce::Colour(0xFF286B64));

    g.setColour(juce::Colours::lightgrey);
    g.setFont(13.0f);
    g.drawText(displayedSamples[static_cast<size_t>(rowNumber)].fileName,
               8, 0, width - 16, height, juce::Justification::centredLeft, true);
}

void BrowserPanel::selectedRowsChanged(int row)
{
    addSampleButton.setEnabled(juce::isPositiveAndBelow(row, getNumRows()));
}

void BrowserPanel::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    returnKeyPressed(row);
}

void BrowserPanel::returnKeyPressed(int row)
{
    if (juce::isPositiveAndBelow(row, getNumRows()))
        previewSample(displayedSamples[static_cast<size_t>(row)].file);
}

void BrowserPanel::previewSample(const juce::File& file)
{
    previewTransport.stop();
    previewTransport.setSource(nullptr);
    currentReaderSource.reset();

    if (auto* reader = formatManager.createReaderFor(file))
    {
        currentReaderSource = std::make_unique<juce::AudioFormatReaderSource>(reader, true);
        previewTransport.setSource(currentReaderSource.get(), 32768, &previewReader, reader->sampleRate);
        previewTransport.setPosition(0.0);
        previewTransport.start();
    }
}

void BrowserPanel::promptAddFolder()
{
    fileChooser = std::make_unique<juce::FileChooser>("Select Sample Directory");
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [this](const juce::FileChooser& chooser)
                             {
                                 const auto folder = chooser.getResult();
                                 if (folder.isDirectory())
                                 {
                                     directoryManager.addDirectory(folder, musika::storage::DirectoryCategory::Samples);
                                     directoryManager.rescanSamples();
                                     refreshList();
                                     if (onLibraryChanged) onLibraryChanged();
                                 }
                             });
}

} // namespace musika::ui
