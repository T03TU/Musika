// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "FileSettingsPanel.h"
#include "../storage/BackupStore.h"
#include "../storage/UserDataLayout.h"
#include <algorithm>

namespace musika::ui
{
namespace
{
const juce::Colour warningColour(0xfff87171);
} // namespace

class FileSettingsPanel::TableDeleteKeyListener : public juce::KeyListener
{
public:
    explicit TableDeleteKeyListener(FileSettingsPanel& ownerPanel) : owner(ownerPanel) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override
    {
        if (!key.isKeyCode(juce::KeyPress::deleteKey) && !key.isKeyCode(juce::KeyPress::backspaceKey))
            return false;

        if (originatingComponent == &owner.searchFoldersTable || owner.searchFoldersTable.isParentOf(originatingComponent))
        {
            const int row = owner.searchFoldersTable.getSelectedRow();
            if (row >= 0)
            {
                owner.clearSearchFolderRow(row);
                return true;
            }
        }
        else if (originatingComponent == &owner.externalToolsTable || owner.externalToolsTable.isParentOf(originatingComponent))
        {
            const int row = owner.externalToolsTable.getSelectedRow();
            if (row >= 0)
            {
                owner.clearToolRow(row);
                return true;
            }
        }
        return false;
    }

private:
    FileSettingsPanel& owner;
};

class FileSettingsPanel::SearchFoldersModel : public juce::TableListBoxModel
{
public:
    explicit SearchFoldersModel(FileSettingsPanel& ownerPanel) : owner(ownerPanel) {}

    int getNumRows() override { return storage::FileSettings::maxSearchFolders; }

    void paintRowBackground(juce::Graphics& g, int rowNumber, int /*width*/, int /*height*/, bool rowIsSelected) override
    {
        const auto& palette = workspace::colours(owner);
        if (rowIsSelected)
            g.fillAll(palette.accent.withAlpha(0.24f));
        else if (rowNumber % 2 == 1)
            g.fillAll(palette.raised.withAlpha(0.35f));
        else
            g.fillAll(palette.panel);
    }

    void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool /*rowIsSelected*/) override
    {
        if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size())))
            return;

        const auto& palette = workspace::colours(owner);
        const auto& slot = owner.searchSlots[static_cast<std::size_t>(rowNumber)];

        if (columnId == 1)
        {
            const bool hasPath = slot.path != juce::File();
            const bool missing = hasPath && !slot.path.isDirectory();
            g.setColour(missing ? warningColour : (hasPath ? palette.text : palette.muted));
            g.setFont(workspace::font(13.0f));
            const auto text = hasPath ? slot.path.getFullPathName() : juce::String("(Double-click or click Add folder...)");
            g.drawText(text, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
        }

        g.setColour(palette.line.withAlpha(0.45f));
        g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
    }

    void cellClicked(int rowNumber, int columnId, const juce::MouseEvent& e) override
    {
        owner.searchFoldersTable.selectRow(rowNumber);
        owner.updateSearchFolderButtons();

        if (e.mods.isPopupMenu() && juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size())))
        {
            const bool hasFolder = owner.searchSlots[static_cast<std::size_t>(rowNumber)].path != juce::File();
            juce::PopupMenu menu;
            menu.addItem(1, "Choose folder...");
            menu.addItem(2, "Remove folder", hasFolder);
            menu.showMenuAsync(juce::PopupMenu::Options(),
                [safe = juce::Component::SafePointer<FileSettingsPanel>(&owner), rowNumber](int choice)
                {
                    if (!safe)
                        return;
                    if (choice == 1)
                        safe->pickSearchFolderForRow(rowNumber);
                    else if (choice == 2)
                        safe->removeSearchFolderAt(rowNumber);
                });
            return;
        }

        if (columnId == 1 && juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size()))
            && owner.searchSlots[static_cast<std::size_t>(rowNumber)].path == juce::File())
        {
            owner.pickSearchFolderForRow(rowNumber);
        }
    }

    void cellDoubleClicked(int rowNumber, int columnId, const juce::MouseEvent&) override
    {
        if (columnId == 1)
            owner.pickSearchFolderForRow(rowNumber);
    }

    void selectedRowsChanged(int /*lastRowSelected*/) override
    {
        owner.updateSearchFolderButtons();
    }

    juce::Component* refreshComponentForCell(int rowNumber, int columnId, bool /*isRowSelected*/,
                                             juce::Component* existingComponentToUpdate) override
    {
        if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size())))
        {
            delete existingComponentToUpdate;
            return nullptr;
        }

        if (columnId == 2)
        {
            auto* label = dynamic_cast<juce::Label*>(existingComponentToUpdate);
            if (label == nullptr)
            {
                delete existingComponentToUpdate;
                label = new juce::Label();
                label->setEditable(false, true, false);
                label->setJustificationType(juce::Justification::centredLeft);
            }
            const auto& palette = workspace::colours(owner);
            const auto& slot = owner.searchSlots[static_cast<std::size_t>(rowNumber)];
            label->setColour(juce::Label::textColourId, slot.browserName.isNotEmpty() ? palette.text : palette.muted);
            label->setText(slot.browserName, juce::dontSendNotification);
            label->onTextChange = [this, rowNumber, label]
            {
                if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size())))
                    return;
                owner.searchSlots[static_cast<std::size_t>(rowNumber)].browserName = label->getText().trim();
                owner.emitSearchFolders();
            };
            return label;
        }

        if (columnId == 3)
        {
            auto* combo = dynamic_cast<juce::ComboBox*>(existingComponentToUpdate);
            if (combo == nullptr)
            {
                delete existingComponentToUpdate;
                combo = new juce::ComboBox();
                combo->addItem("Samples", 1);
                combo->addItem("Presets", 2);
                combo->addItem("Projects", 3);
            }
            const auto& slot = owner.searchSlots[static_cast<std::size_t>(rowNumber)];
            int id = 1;
            if (slot.category == storage::DirectoryCategory::Presets)
                id = 2;
            else if (slot.category == storage::DirectoryCategory::Projects)
                id = 3;
            combo->onChange = nullptr;
            combo->setSelectedId(id, juce::dontSendNotification);
            combo->setEnabled(slot.path != juce::File());
            combo->onChange = [this, rowNumber, combo]
            {
                if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.searchSlots.size())))
                    return;
                auto cat = storage::DirectoryCategory::Samples;
                if (combo->getSelectedId() == 2)
                    cat = storage::DirectoryCategory::Presets;
                else if (combo->getSelectedId() == 3)
                    cat = storage::DirectoryCategory::Projects;
                owner.searchSlots[static_cast<std::size_t>(rowNumber)].category = cat;
                owner.emitSearchFolders();
            };
            return combo;
        }

        delete existingComponentToUpdate;
        return nullptr;
    }

private:
    FileSettingsPanel& owner;
};

class FileSettingsPanel::ExternalToolsModel : public juce::TableListBoxModel
{
public:
    explicit ExternalToolsModel(FileSettingsPanel& ownerPanel) : owner(ownerPanel) {}

    int getNumRows() override { return storage::FileSettings::maxTools; }

    void paintRowBackground(juce::Graphics& g, int rowNumber, int /*width*/, int /*height*/, bool rowIsSelected) override
    {
        const auto& palette = workspace::colours(owner);
        if (rowIsSelected)
            g.fillAll(palette.accent.withAlpha(0.24f));
        else if (rowNumber % 2 == 1)
            g.fillAll(palette.raised.withAlpha(0.35f));
        else
            g.fillAll(palette.panel);
    }

    void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool /*rowIsSelected*/) override
    {
        if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.fileSettings.tools.size())))
            return;

        const auto& palette = workspace::colours(owner);
        const auto& tool = owner.fileSettings.tools[static_cast<std::size_t>(rowNumber)];

        if (columnId == 1)
        {
            const bool hasExe = !tool.isEmpty();
            const bool missing = hasExe && !tool.executable.existsAsFile();
            g.setColour(missing ? warningColour : (hasExe ? palette.text : palette.muted));
            g.setFont(workspace::font(13.0f));
            const auto text = hasExe ? tool.executable.getFullPathName() : juce::String("(Click to choose executable)");
            g.drawText(text, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
        }

        g.setColour(palette.line.withAlpha(0.45f));
        g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
    }

    void cellClicked(int rowNumber, int columnId, const juce::MouseEvent&) override
    {
        owner.externalToolsTable.selectRow(rowNumber);
        owner.updateToolControlsFromSelection();
        if (columnId == 1)
            owner.pickToolExecutableForRow(rowNumber);
    }

    void selectedRowsChanged(int /*lastRowSelected*/) override
    {
        owner.updateToolControlsFromSelection();
    }

    juce::Component* refreshComponentForCell(int rowNumber, int columnId, bool /*isRowSelected*/,
                                             juce::Component* existingComponentToUpdate) override
    {
        if (columnId != 2 || !juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.fileSettings.tools.size())))
        {
            delete existingComponentToUpdate;
            return nullptr;
        }

        auto* label = dynamic_cast<juce::Label*>(existingComponentToUpdate);
        if (label == nullptr)
        {
            delete existingComponentToUpdate;
            label = new juce::Label();
            label->setEditable(false, true, false);
            label->setJustificationType(juce::Justification::centredLeft);
        }
        const auto& palette = workspace::colours(owner);
        const auto& tool = owner.fileSettings.tools[static_cast<std::size_t>(rowNumber)];
        label->setColour(juce::Label::textColourId, tool.name.isNotEmpty() ? palette.text : palette.muted);
        label->setText(tool.name, juce::dontSendNotification);
        label->onTextChange = [this, rowNumber, label]
        {
            if (!juce::isPositiveAndBelow(rowNumber, static_cast<int>(owner.fileSettings.tools.size())))
                return;
            owner.fileSettings.tools[static_cast<std::size_t>(rowNumber)].name = label->getText().trim().substring(0, 200);
            owner.emitFileSettings();
        };
        return label;
    }

private:
    FileSettingsPanel& owner;
};

FileSettingsPanel::FileSettingsPanel(const storage::FileSettings& initialSettings,
                                     const std::vector<storage::ManagedDirectory>& initialFolders,
                                     std::function<juce::File()> currentProjectFileFn)
    : fileSettings(initialSettings),
      getCurrentProjectFile(std::move(currentProjectFileFn))
{
    fileSettings.sanitise();
    loadSlotsFromDirectories(initialFolders);

    addAndMakeVisible(viewport);
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);

    for (auto* title : { &backupTitle, &pluginsTitle, &userDataTitle, &searchFoldersTitle, &externalToolsTitle })
    {
        title->setFont(workspace::font(17.0f, juce::Font::bold));
        content.addAndMakeVisible(*title);
    }

    for (auto* c : std::initializer_list<juce::Component*> {
         &autosaveLabel, &autosaveCombo, &locationLabel, &locationCombo, &maxBackupsLabel, &maxBackupsSlider,
         &openBackupFolderButton, &managePluginsButton, &userDataPathLabel, &browseUserDataButton,
         &resetUserDataButton, &cloudWarningLabel, &addSearchFolderButton, &removeSearchFolderButton,
         &searchFoldersWarningLabel, &searchFoldersTable,
         &externalToolsTable, &launchWithPathButton, &launchWithFileButton, &launchAtStartupButton,
         &defaultEditorButton, &troubleshootingToggle, &resetBrowserCacheButton, &resetSettingsButton })
        content.addAndMakeVisible(*c);

    // Autosave combo
    for (auto mode : { storage::AutosaveMode::never, storage::AutosaveMode::rarely,
                       storage::AutosaveMode::occasionally, storage::AutosaveMode::regularly,
                       storage::AutosaveMode::frequently })
        autosaveCombo.addItem(storage::autosaveModeLabel(mode), static_cast<int>(mode) + 1);
    autosaveCombo.setTitle("Autosave frequency");
    autosaveCombo.onChange = [this]
    {
        if (syncingControls)
            return;
        const int id = autosaveCombo.getSelectedId();
        if (id >= 1 && id <= 5)
        {
            fileSettings.autosave = static_cast<storage::AutosaveMode>(id - 1);
            emitFileSettings();
        }
    };

    // Location combo
    for (auto loc : { storage::BackupLocation::globalFolder, storage::BackupLocation::projectFolderIfAvailable })
        locationCombo.addItem(storage::backupLocationLabel(loc), static_cast<int>(loc) + 1);
    locationCombo.setTitle("Backup location");
    locationCombo.onChange = [this]
    {
        if (syncingControls)
            return;
        const int id = locationCombo.getSelectedId();
        if (id >= 1 && id <= 2)
        {
            fileSettings.location = static_cast<storage::BackupLocation>(id - 1);
            emitFileSettings();
        }
    };

    // Maximum backups slider
    maxBackupsSlider.setSliderStyle(juce::Slider::IncDecButtons);
    maxBackupsSlider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 58, 26);
    maxBackupsSlider.setRange(storage::FileSettings::minBackups, storage::FileSettings::maxBackupsLimit, 1.0);
    maxBackupsSlider.setIncDecButtonsMode(juce::Slider::incDecButtonsDraggable_Vertical);
    maxBackupsSlider.setTitle("Maximum backups");
    maxBackupsSlider.onValueChange = [this]
    {
        if (syncingControls)
            return;
        fileSettings.maxBackups = juce::jlimit(storage::FileSettings::minBackups,
                                               storage::FileSettings::maxBackupsLimit,
                                               static_cast<int>(std::lround(maxBackupsSlider.getValue())));
        emitFileSettings();
    };

    openBackupFolderButton.onClick = [this]
    {
        const auto projFile = getCurrentProjectFile ? getCurrentProjectFile() : juce::File();
        const auto dir = storage::BackupStore::resolveDirectory(fileSettings, projFile);
        dir.createDirectory();
        dir.startAsProcess();
    };

    managePluginsButton.onClick = [this]
    {
        if (onManagePlugins)
            onManagePlugins();
    };

    userDataPathLabel.setJustificationType(juce::Justification::centredLeft);
    browseUserDataButton.onClick = [this] { browseUserDataFolder(); };
    resetUserDataButton.onClick = [this]
    {
        fileSettings.userDataFolder = {};
        refreshAllControls();
        emitFileSettings();
    };

    cloudWarningLabel.setFont(workspace::font(12.5f));
    searchFoldersWarningLabel.setFont(workspace::font(12.5f));

    // Search folders table
    searchFoldersModel = std::make_unique<SearchFoldersModel>(*this);
    searchFoldersTable.setModel(searchFoldersModel.get());
    searchFoldersTable.setRowHeight(24);
    searchFoldersTable.setOutlineThickness(1);
    searchFoldersTable.getHeader().addColumn("Folder", 1, 340, 180, 600);
    searchFoldersTable.getHeader().addColumn("Browser name", 2, 140, 80, 260);
    searchFoldersTable.getHeader().addColumn("Type", 3, 96, 80, 140);
    searchFoldersTable.getHeader().setStretchToFitActive(true);
    searchFoldersTable.setMultipleSelectionEnabled(false);

    addSearchFolderButton.onClick = [this] { browseAndAddSearchFolder(); };
    removeSearchFolderButton.onClick = [this] { removeSearchFolderAt(searchFoldersTable.getSelectedRow()); };

    // External tools table
    externalToolsModel = std::make_unique<ExternalToolsModel>(*this);
    externalToolsTable.setModel(externalToolsModel.get());
    externalToolsTable.setRowHeight(24);
    externalToolsTable.setOutlineThickness(1);
    externalToolsTable.getHeader().addColumn("File", 1, 300, 160, 500);
    externalToolsTable.getHeader().addColumn("Name", 2, 130, 80, 260);
    externalToolsTable.getHeader().setStretchToFitActive(true);
    externalToolsTable.setMultipleSelectionEnabled(false);
    externalToolsTable.selectRow(0);

    tableKeyListener = std::make_unique<TableDeleteKeyListener>(*this);
    searchFoldersTable.addKeyListener(tableKeyListener.get());
    externalToolsTable.addKeyListener(tableKeyListener.get());

    constexpr int modeRadioGroupId = 4101;
    for (auto* btn : { &launchWithPathButton, &launchWithFileButton, &launchAtStartupButton })
        btn->setRadioGroupId(modeRadioGroupId, juce::dontSendNotification);

    auto applyMode = [this](storage::ExternalLaunchMode mode)
    {
        if (syncingControls)
            return;
        const int row = externalToolsTable.getSelectedRow();
        if (!juce::isPositiveAndBelow(row, static_cast<int>(fileSettings.tools.size())))
            return;
        auto& tool = fileSettings.tools[static_cast<std::size_t>(row)];
        tool.mode = mode;
        if (mode != storage::ExternalLaunchMode::withFile)
            tool.defaultAudioEditor = false;
        updateToolControlsFromSelection();
        emitFileSettings();
    };

    launchWithPathButton.onClick  = [applyMode] { applyMode(storage::ExternalLaunchMode::withPath); };
    launchWithFileButton.onClick  = [applyMode] { applyMode(storage::ExternalLaunchMode::withFile); };
    launchAtStartupButton.onClick = [applyMode] { applyMode(storage::ExternalLaunchMode::atStartup); };

    defaultEditorButton.onClick = [this]
    {
        if (syncingControls)
            return;
        const int row = externalToolsTable.getSelectedRow();
        if (!juce::isPositiveAndBelow(row, static_cast<int>(fileSettings.tools.size())))
            return;
        const bool enabled = defaultEditorButton.getToggleState();
        for (std::size_t i = 0; i < fileSettings.tools.size(); ++i)
            fileSettings.tools[i].defaultAudioEditor = (static_cast<int>(i) == row) && enabled;
        if (enabled)
            fileSettings.tools[static_cast<std::size_t>(row)].mode = storage::ExternalLaunchMode::withFile;
        fileSettings.sanitise();
        updateToolControlsFromSelection();
        emitFileSettings();
    };

    // Troubleshooting accordion
    troubleshootingToggle.onClick = [this]
    {
        troubleshootingOpen = !troubleshootingOpen;
        resetBrowserCacheButton.setVisible(troubleshootingOpen);
        resetSettingsButton.setVisible(troubleshootingOpen);
        troubleshootingToggle.setButtonText(troubleshootingOpen ? "Troubleshooting... (hide)" : "Troubleshooting...");
        layoutContent();
    };
    resetBrowserCacheButton.setVisible(false);
    resetSettingsButton.setVisible(false);

    resetBrowserCacheButton.onClick = [this]
    {
        auto options = juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle("Reset browser cache?")
            .withMessage("Clear cached browser state and thumbnails and rescan all folders?")
            .withButton("Reset cache").withButton("Cancel")
            .withAssociatedComponent(this);
        juce::AlertWindow::showAsync(options, [safe = juce::Component::SafePointer<FileSettingsPanel>(this)](int choice)
        {
            if (safe && choice == 1 && safe->onResetBrowserCache)
                safe->onResetBrowserCache();
        });
    };

    resetSettingsButton.onClick = [this]
    {
        auto options = juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::WarningIcon)
            .withTitle("Reset settings?")
            .withMessage("Restore File, Workspace, and MIDI preferences to their defaults?")
            .withButton("Reset settings").withButton("Cancel")
            .withAssociatedComponent(this);
        juce::AlertWindow::showAsync(options, [safe = juce::Component::SafePointer<FileSettingsPanel>(this)](int choice)
        {
            if (safe && choice == 1 && safe->onResetSettings)
                safe->onResetSettings();
        });
    };

    refreshAllControls();
    lookAndFeelChanged();
}

FileSettingsPanel::~FileSettingsPanel()
{
    searchFoldersTable.removeKeyListener(tableKeyListener.get());
    externalToolsTable.removeKeyListener(tableKeyListener.get());
    searchFoldersTable.setModel(nullptr);
    externalToolsTable.setModel(nullptr);
    fileChooser.reset();
}

void FileSettingsPanel::setState(const storage::FileSettings& settings,
                                 const std::vector<storage::ManagedDirectory>& folders)
{
    fileSettings = settings;
    fileSettings.sanitise();
    loadSlotsFromDirectories(folders);
    refreshAllControls();
}

void FileSettingsPanel::loadSlotsFromDirectories(const std::vector<storage::ManagedDirectory>& folders)
{
    searchSlots = {};
    const std::size_t count = std::min(folders.size(), searchSlots.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        searchSlots[i].path = folders[i].path;
        searchSlots[i].browserName = folders[i].name;
        searchSlots[i].category = folders[i].category;
    }
}

std::vector<storage::ManagedDirectory> FileSettingsPanel::getSearchFolders() const
{
    std::vector<storage::ManagedDirectory> result;
    for (const auto& slot : searchSlots)
    {
        if (slot.path == juce::File())
            continue;
        storage::ManagedDirectory entry;
        entry.path = slot.path;
        entry.category = slot.category;
        entry.name = slot.browserName.trim().isNotEmpty() ? slot.browserName.trim() : slot.path.getFileName();
        result.push_back(std::move(entry));
    }
    return result;
}

void FileSettingsPanel::setSearchFolderSlotsForTest(std::vector<storage::ManagedDirectory> folders)
{
    if (folders.size() > storage::FileSettings::maxSearchFolders)
        folders.resize(storage::FileSettings::maxSearchFolders);
    loadSlotsFromDirectories(folders);
    refreshAllControls();
    emitSearchFolders();
}

void FileSettingsPanel::refreshAllControls()
{
    syncingControls = true;
    autosaveCombo.setSelectedId(static_cast<int>(fileSettings.autosave) + 1, juce::dontSendNotification);
    locationCombo.setSelectedId(static_cast<int>(fileSettings.location) + 1, juce::dontSendNotification);
    maxBackupsSlider.setValue(fileSettings.maxBackups, juce::dontSendNotification);

    const auto resolved = fileSettings.resolvedUserDataFolder();
    userDataPathLabel.setText(resolved.getFullPathName(), juce::dontSendNotification);

    updateUserDataWarning();
    updateSearchFoldersWarning();
    searchFoldersTable.updateContent();
    updateSearchFolderButtons();
    externalToolsTable.updateContent();
    updateToolControlsFromSelection();
    syncingControls = false;
    layoutContent();
}

void FileSettingsPanel::updateUserDataWarning()
{
    const auto resolved = fileSettings.resolvedUserDataFolder();
    const bool cloud = storage::UserDataLayout::isCloudSynced(resolved);
    cloudWarningLabel.setVisible(cloud);
    cloudWarningLabel.setText(cloud
        ? "Warning: OneDrive or cloud-synced folders can lock or delay audio files."
        : juce::String(), juce::dontSendNotification);
}

void FileSettingsPanel::updateSearchFoldersWarning()
{
    int missingCount = 0;
    for (const auto& slot : searchSlots)
        if (slot.path != juce::File() && !slot.path.isDirectory())
            ++missingCount;
    searchFoldersWarningLabel.setVisible(missingCount > 0);
    searchFoldersWarningLabel.setText(missingCount > 0
        ? (juce::String(missingCount) + " configured search folder(s) could not be found on disk.")
        : juce::String(), juce::dontSendNotification);
}

void FileSettingsPanel::updateSearchFolderButtons()
{
    int populated = 0;
    for (const auto& slot : searchSlots)
        if (slot.path != juce::File())
            ++populated;
    addSearchFolderButton.setEnabled(populated < storage::FileSettings::maxSearchFolders);

    const int selected = searchFoldersTable.getSelectedRow();
    const bool canRemove = juce::isPositiveAndBelow(selected, static_cast<int>(searchSlots.size()))
        && searchSlots[static_cast<std::size_t>(selected)].path != juce::File();
    removeSearchFolderButton.setEnabled(canRemove);
}

void FileSettingsPanel::updateToolControlsFromSelection()
{
    const int row = externalToolsTable.getSelectedRow();
    const bool validRow = juce::isPositiveAndBelow(row, static_cast<int>(fileSettings.tools.size()));
    const bool previousSync = syncingControls;
    syncingControls = true;

    for (auto* btn : { &launchWithPathButton, &launchWithFileButton, &launchAtStartupButton, &defaultEditorButton })
        btn->setEnabled(validRow);

    if (validRow)
    {
        const auto& tool = fileSettings.tools[static_cast<std::size_t>(row)];
        launchWithPathButton.setToggleState(tool.mode == storage::ExternalLaunchMode::withPath, juce::dontSendNotification);
        launchWithFileButton.setToggleState(tool.mode == storage::ExternalLaunchMode::withFile, juce::dontSendNotification);
        launchAtStartupButton.setToggleState(tool.mode == storage::ExternalLaunchMode::atStartup, juce::dontSendNotification);
        defaultEditorButton.setToggleState(tool.defaultAudioEditor, juce::dontSendNotification);
        defaultEditorButton.setEnabled(!tool.isEmpty() && tool.mode == storage::ExternalLaunchMode::withFile);
    }

    syncingControls = previousSync;
}

void FileSettingsPanel::emitFileSettings()
{
    fileSettings.sanitise();
    if (onFileSettingsChanged)
        onFileSettingsChanged(fileSettings);
}

void FileSettingsPanel::emitSearchFolders()
{
    updateSearchFoldersWarning();
    layoutContent();
    if (onSearchFoldersChanged)
        onSearchFoldersChanged(getSearchFolders());
}

void FileSettingsPanel::browseUserDataFolder()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Select User Data Folder", fileSettings.resolvedUserDataFolder());
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<FileSettingsPanel>(this)](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto dir = dialog.getResult();
            safe->fileChooser.reset();
            if (dir.isDirectory())
            {
                safe->fileSettings.userDataFolder = dir;
                safe->refreshAllControls();
                safe->emitFileSettings();
            }
        });
}

void FileSettingsPanel::browseAndAddSearchFolder()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Add Browser Search Folder", fileSettings.resolvedUserDataFolder());
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<FileSettingsPanel>(this)](const juce::FileChooser& dialog)
        {
            if (!safe)
                return;
            const auto dir = dialog.getResult();
            safe->fileChooser.reset();
            if (dir.isDirectory())
                safe->addSearchFolder(dir);
        });
}

bool FileSettingsPanel::addSearchFolder(const juce::File& dir,
                                        storage::DirectoryCategory category,
                                        const juce::String& browserName)
{
    if (dir == juce::File() || !dir.isDirectory())
        return false;

    int firstEmpty = -1;
    for (int i = 0; i < static_cast<int>(searchSlots.size()); ++i)
    {
        const auto& existing = searchSlots[static_cast<std::size_t>(i)];
        if (existing.path == dir && existing.category == category)
            return false;
        if (existing.path == juce::File() && firstEmpty < 0)
            firstEmpty = i;
    }
    if (firstEmpty < 0)
        return false;

    auto& slot = searchSlots[static_cast<std::size_t>(firstEmpty)];
    slot.path = dir;
    slot.category = category;
    slot.browserName = browserName.trim().isNotEmpty() ? browserName.trim() : dir.getFileName();

    searchFoldersTable.updateContent();
    searchFoldersTable.selectRow(firstEmpty);
    updateSearchFolderButtons();
    emitSearchFolders();
    return true;
}

bool FileSettingsPanel::removeSearchFolderAt(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(searchSlots.size()))
        || searchSlots[static_cast<std::size_t>(row)].path == juce::File())
        return false;

    searchSlots[static_cast<std::size_t>(row)] = {};

    std::array<SearchSlot, storage::FileSettings::maxSearchFolders> compacted {};
    int writeIdx = 0;
    for (const auto& slot : searchSlots)
        if (slot.path != juce::File())
            compacted[static_cast<std::size_t>(writeIdx++)] = slot;
    searchSlots = std::move(compacted);

    searchFoldersTable.updateContent();
    if (writeIdx > 0)
        searchFoldersTable.selectRow(std::min(row, writeIdx - 1));
    else
        searchFoldersTable.deselectAllRows();

    updateSearchFolderButtons();
    emitSearchFolders();
    return true;
}

void FileSettingsPanel::pickSearchFolderForRow(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(searchSlots.size())))
        return;
    const auto initial = searchSlots[static_cast<std::size_t>(row)].path != juce::File()
        ? searchSlots[static_cast<std::size_t>(row)].path
        : fileSettings.resolvedUserDataFolder();
    fileChooser = std::make_unique<juce::FileChooser>("Select Browser Search Folder", initial);
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<FileSettingsPanel>(this), row](const juce::FileChooser& dialog)
        {
            if (!safe || !juce::isPositiveAndBelow(row, static_cast<int>(safe->searchSlots.size())))
                return;
            const auto dir = dialog.getResult();
            safe->fileChooser.reset();
            if (!dir.isDirectory())
                return;

            auto& slot = safe->searchSlots[static_cast<std::size_t>(row)];
            if (slot.path == juce::File())
            {
                safe->addSearchFolder(dir, slot.category, slot.browserName);
                return;
            }
            for (int i = 0; i < static_cast<int>(safe->searchSlots.size()); ++i)
                if (i != row && safe->searchSlots[static_cast<std::size_t>(i)].path == dir
                    && safe->searchSlots[static_cast<std::size_t>(i)].category == slot.category)
                    return;
            slot.path = dir;
            if (slot.browserName.isEmpty())
                slot.browserName = dir.getFileName();
            safe->searchFoldersTable.updateContent();
            safe->updateSearchFolderButtons();
            safe->emitSearchFolders();
        });
}

void FileSettingsPanel::clearSearchFolderRow(int row)
{
    removeSearchFolderAt(row);
}

void FileSettingsPanel::pickToolExecutableForRow(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(fileSettings.tools.size())))
        return;
    const auto& existing = fileSettings.tools[static_cast<std::size_t>(row)].executable;
    const auto initial = existing != juce::File()
        ? existing
        : juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory);
    fileChooser = std::make_unique<juce::FileChooser>("Select External Tool Executable", initial,
#if JUCE_WINDOWS
        "*.exe;*.bat;*.cmd");
#else
        "*");
#endif
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<FileSettingsPanel>(this), row](const juce::FileChooser& dialog)
        {
            if (!safe || !juce::isPositiveAndBelow(row, static_cast<int>(safe->fileSettings.tools.size())))
                return;
            const auto file = dialog.getResult();
            safe->fileChooser.reset();
            if (file.existsAsFile())
            {
                auto& tool = safe->fileSettings.tools[static_cast<std::size_t>(row)];
                tool.executable = file;
                if (tool.name.isEmpty())
                    tool.name = file.getFileNameWithoutExtension();
                safe->externalToolsTable.updateContent();
                safe->updateToolControlsFromSelection();
                safe->emitFileSettings();
            }
        });
}

void FileSettingsPanel::clearToolRow(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(fileSettings.tools.size())))
        return;
    fileSettings.tools[static_cast<std::size_t>(row)] = {};
    externalToolsTable.updateContent();
    updateToolControlsFromSelection();
    emitFileSettings();
}

void FileSettingsPanel::lookAndFeelChanged()
{
    const auto& palette = workspace::colours(*this);
    for (auto* label : { &backupTitle, &pluginsTitle, &userDataTitle, &searchFoldersTitle, &externalToolsTitle })
        label->setColour(juce::Label::textColourId, palette.text);
    for (auto* label : { &autosaveLabel, &locationLabel, &maxBackupsLabel, &userDataPathLabel })
        label->setColour(juce::Label::textColourId, palette.text);
    cloudWarningLabel.setColour(juce::Label::textColourId, warningColour);
    searchFoldersWarningLabel.setColour(juce::Label::textColourId, warningColour);
    searchFoldersTable.setColour(juce::ListBox::backgroundColourId, palette.panel);
    searchFoldersTable.setColour(juce::ListBox::outlineColourId, palette.line);
    externalToolsTable.setColour(juce::ListBox::backgroundColourId, palette.panel);
    externalToolsTable.setColour(juce::ListBox::outlineColourId, palette.line);
    searchFoldersTable.updateContent();
    externalToolsTable.updateContent();
    searchFoldersTable.repaint();
    externalToolsTable.repaint();
    repaint();
}

void FileSettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(workspace::colours(*this).background);
}

void FileSettingsPanel::resized()
{
    viewport.setBounds(getLocalBounds());
    layoutContent();
}

void FileSettingsPanel::layoutContent()
{
    const int contentWidth = std::max(560, viewport.getWidth() - 18);
    int y = 16;
    const int left = 20;
    const int w = contentWidth - 40;

    // Backup section
    backupTitle.setBounds(left, y, w, 22);
    y += 28;
    autosaveLabel.setBounds(left, y, 80, 26);
    autosaveCombo.setBounds(left + 84, y, w - 84, 26);
    y += 32;
    locationLabel.setBounds(left, y, 80, 26);
    locationCombo.setBounds(left + 84, y, w - 84, 26);
    y += 32;
    maxBackupsLabel.setBounds(left, y, 80, 26);
    maxBackupsSlider.setBounds(left + 84, y, 136, 26);
    openBackupFolderButton.setBounds(left + w - 160, y, 160, 26);
    y += 40;

    // Plugins & User data folder
    pluginsTitle.setBounds(left, y, 180, 22);
    userDataTitle.setBounds(left + 200, y, w - 200, 22);
    y += 26;
    managePluginsButton.setBounds(left, y, 172, 28);
    resetUserDataButton.setBounds(left + 200, y, 72, 28);
    browseUserDataButton.setBounds(left + 278, y, 84, 28);
    userDataPathLabel.setBounds(left + 368, y, std::max(80, w - 368), 28);
    y += 32;
    if (cloudWarningLabel.isVisible())
    {
        cloudWarningLabel.setBounds(left + 200, y, w - 200, 20);
        y += 24;
    }
    y += 10;

    // Browser extra search folders
    searchFoldersTitle.setBounds(left, y, std::max(140, w - 196), 24);
    addSearchFolderButton.setBounds(left + w - 188, y - 1, 102, 26);
    removeSearchFolderButton.setBounds(left + w - 80, y - 1, 80, 26);
    y += 30;
    if (searchFoldersWarningLabel.isVisible())
    {
        searchFoldersWarningLabel.setBounds(left, y, w, 20);
        y += 22;
    }
    searchFoldersTable.setBounds(left, y, w, 190);
    y += 202;

    // External tools
    externalToolsTitle.setBounds(left, y, w, 22);
    y += 26;
    const int radioColW = 160;
    const int toolsTableW = std::max(240, w - radioColW - 12);
    externalToolsTable.setBounds(left, y, toolsTableW, 134);
    const int rx = left + toolsTableW + 12;
    launchWithPathButton.setBounds(rx, y + 4, radioColW, 24);
    launchWithFileButton.setBounds(rx, y + 32, radioColW, 24);
    defaultEditorButton.setBounds(rx + 14, y + 58, radioColW - 14, 24);
    launchAtStartupButton.setBounds(rx, y + 88, radioColW, 24);
    y += 148;

    // Troubleshooting
    troubleshootingToggle.setBounds(left, y, 210, 28);
    y += 34;
    if (troubleshootingOpen)
    {
        resetBrowserCacheButton.setBounds(left, y, 170, 28);
        resetSettingsButton.setBounds(left + 180, y, 150, 28);
        y += 36;
    }

    content.setSize(contentWidth, y + 16);
}

} // namespace musika::ui
