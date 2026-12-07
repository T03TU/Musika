#include "BrowserPanel.h"
#include "WorkspaceTheme.h"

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
    titleLabel.setFont(workspace::font(17.0f, juce::Font::bold));

    addAndMakeVisible(addFolderButton);
    addFolderButton.onClick = [this] { promptAddFolder(); };

    addAndMakeVisible(stopPreviewButton);
    stopPreviewButton.setEnabled(false);
    stopPreviewButton.onClick = [this] { stopPreview(); };
    previewTransport.addChangeListener(this);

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
    sampleListBox.setRowHeight(32);
    sampleListBox.setColour(juce::ListBox::backgroundColourId, workspace::canvas);

    addChildComponent(emptyLabel);
    emptyLabel.setFont(workspace::font(13.0f));
    emptyLabel.setColour(juce::Label::textColourId, workspace::muted);
    emptyLabel.setJustificationType(juce::Justification::centred);
    emptyLabel.setInterceptsMouseClicks(false, false);
    refreshList();
}

BrowserPanel::~BrowserPanel()
{
    sampleListBox.setModel(nullptr);
    previewTransport.removeChangeListener(this);
    stopPreview();
    previewPlayer.setSource(nullptr);
    audioDeviceManager.removeAudioCallback(&previewPlayer);
    previewReader.stopThread(2000);
}

void BrowserPanel::paint(juce::Graphics& g)
{
    g.fillAll(workspace::panel);
    g.setColour(workspace::line);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
}

void BrowserPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop(10).reduced(2, 3);
    auto header = area.removeFromTop(28);
    addFolderButton.setBounds(header.removeFromRight(72));
    titleLabel.setBounds(header);

    area.removeFromTop(6);
    searchBox.setBounds(area.removeFromTop(26));
    area.removeFromTop(6);
    auto actions = area.removeFromBottom(30);
    stopPreviewButton.setBounds(actions.removeFromRight(actions.getWidth() / 2).withTrimmedLeft(3));
    addSampleButton.setBounds(actions.withTrimmedRight(3));
    area.removeFromBottom(6);
    sampleListBox.setBounds(area);
    emptyLabel.setBounds(area.reduced(9).withHeight(46));
}

void BrowserPanel::refreshList()
{
    displayedSamples = directoryManager.searchSamples(searchBox.getText());
    sampleListBox.deselectAllRows();
    addSampleButton.setEnabled(false);
    sampleListBox.updateContent();
    emptyLabel.setText(searchBox.getText().isEmpty() ? "Add a folder to browse samples" : "No matching samples",
                       juce::dontSendNotification);
    emptyLabel.setVisible(displayedSamples.empty());
}

int BrowserPanel::getNumRows()
{
    return static_cast<int>(displayedSamples.size());
}

juce::var BrowserPanel::getDragSourceDescription(const juce::SparseSet<int>& rows)
{
    if (rows.size() == 1 && juce::isPositiveAndBelow(rows[0], getNumRows()))
        return "musika-file:" + displayedSamples[static_cast<std::size_t>(rows[0])].file.getFullPathName();
    return {};
}

void BrowserPanel::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(displayedSamples.size()))
        return;

    g.setColour(rowIsSelected ? workspace::audio.withAlpha(0.2f) : workspace::panel);
    g.fillRoundedRectangle(2.0f, 2.0f, static_cast<float>(width - 4), static_cast<float>(height - 4), 5.0f);
    g.setColour(rowIsSelected ? workspace::audio : workspace::text);
    g.setFont(workspace::font(13.0f));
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

void BrowserPanel::stopPreview()
{
    // Detach before destroying the reader. This also works when the device has
    // stopped calling back, so there is no need to wait for a fade-out block.
    previewTransport.setSource(nullptr);
    currentReaderSource.reset();
    stopPreviewButton.setEnabled(false);
}

void BrowserPanel::changeListenerCallback(juce::ChangeBroadcaster*)
{
    stopPreviewButton.setEnabled(previewTransport.isPlaying());
}

void BrowserPanel::previewSample(const juce::File& file)
{
    stopPreview();
    if (auto* reader = formatManager.createReaderFor(file))
    {
        currentReaderSource = std::make_unique<juce::AudioFormatReaderSource>(reader, true);
        previewTransport.setSource(currentReaderSource.get(), 32768, &previewReader, reader->sampleRate);
        previewTransport.setPosition(0.0);
        previewTransport.start();
        stopPreviewButton.setEnabled(previewTransport.isPlaying());
    }
}

void BrowserPanel::promptAddFolder()
{
    fileChooser = std::make_unique<juce::FileChooser>("Select Sample Directory",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory));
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
