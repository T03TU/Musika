// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../storage/DirectoryManager.h"
#include "../storage/FileSettings.h"
#include "WorkspaceTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace musika::ui
{

class FileSettingsPanel : public juce::Component
{
public:
    FileSettingsPanel(const storage::FileSettings& initialSettings,
                      const std::vector<storage::ManagedDirectory>& initialFolders,
                      std::function<juce::File()> currentProjectFileFn = {});
    ~FileSettingsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    void setState(const storage::FileSettings& settings,
                  const std::vector<storage::ManagedDirectory>& folders);

    const storage::FileSettings& getFileSettings() const noexcept { return fileSettings; }
    std::vector<storage::ManagedDirectory> getSearchFolders() const;

    // Test/programmatic accessors
    juce::ComboBox& getAutosaveCombo() noexcept { return autosaveCombo; }
    juce::ComboBox& getLocationCombo() noexcept { return locationCombo; }
    juce::Slider& getMaxBackupsSlider() noexcept { return maxBackupsSlider; }
    juce::TextButton& getAddSearchFolderButton() noexcept { return addSearchFolderButton; }
    juce::TextButton& getRemoveSearchFolderButton() noexcept { return removeSearchFolderButton; }
    juce::TableListBox& getSearchFoldersTable() noexcept { return searchFoldersTable; }
    bool addSearchFolder(const juce::File& dir,
                         storage::DirectoryCategory category = storage::DirectoryCategory::Samples,
                         const juce::String& browserName = {});
    bool removeSearchFolderAt(int row);
    void setSearchFolderSlotsForTest(std::vector<storage::ManagedDirectory> folders);

    std::function<void(const storage::FileSettings&)> onFileSettingsChanged;
    std::function<void(const std::vector<storage::ManagedDirectory>&)> onSearchFoldersChanged;
    std::function<void()> onManagePlugins;
    std::function<void()> onResetBrowserCache;
    std::function<void()> onResetSettings;

private:
    class SearchFoldersModel;
    class ExternalToolsModel;
    class TableDeleteKeyListener;

    struct SearchSlot
    {
        juce::File path;
        juce::String browserName;
        storage::DirectoryCategory category { storage::DirectoryCategory::Samples };
    };

    void loadSlotsFromDirectories(const std::vector<storage::ManagedDirectory>& folders);
    void refreshAllControls();
    void updateUserDataWarning();
    void updateSearchFoldersWarning();
    void updateSearchFolderButtons();
    void updateToolControlsFromSelection();
    void emitFileSettings();
    void emitSearchFolders();
    void browseUserDataFolder();
    void browseAndAddSearchFolder();
    void pickSearchFolderForRow(int row);
    void clearSearchFolderRow(int row);
    void pickToolExecutableForRow(int row);
    void clearToolRow(int row);
    void layoutContent();

    storage::FileSettings fileSettings;
    std::array<SearchSlot, storage::FileSettings::maxSearchFolders> searchSlots {};
    std::function<juce::File()> getCurrentProjectFile;

    WorkspaceTheme theme;
    juce::Viewport viewport;
    juce::Component content;

    // Backup group
    juce::Label backupTitle { {}, "Backup" },
                autosaveLabel { {}, "Autosave" },
                locationLabel { {}, "Location" },
                maxBackupsLabel { {}, "Maximum" };
    juce::ComboBox autosaveCombo, locationCombo;
    juce::Slider maxBackupsSlider;
    juce::TextButton openBackupFolderButton { "Open backup folder" };

    // Plugins group
    juce::Label pluginsTitle { {}, "Plugins" };
    juce::TextButton managePluginsButton { "Manage plugins..." };

    // User data folder group
    juce::Label userDataTitle { {}, "User data folder" },
                userDataPathLabel,
                cloudWarningLabel;
    juce::TextButton browseUserDataButton { "Browse..." },
                     resetUserDataButton { "Reset" };

    // Browser extra search folders group
    juce::Label searchFoldersTitle { {}, "Browser extra search folders" },
                searchFoldersWarningLabel;
    juce::TextButton addSearchFolderButton { "Add folder..." },
                     removeSearchFolderButton { "Remove" };
    std::unique_ptr<SearchFoldersModel> searchFoldersModel;
    std::unique_ptr<TableDeleteKeyListener> tableKeyListener;
    juce::TableListBox searchFoldersTable { {}, nullptr };

    // External tools group
    juce::Label externalToolsTitle { {}, "External tools" };
    std::unique_ptr<ExternalToolsModel> externalToolsModel;
    juce::TableListBox externalToolsTable { {}, nullptr };
    juce::ToggleButton launchWithPathButton { "Launch with path" },
                       launchWithFileButton { "Launch with file" },
                       launchAtStartupButton { "Launch at startup" },
                       defaultEditorButton { "Default editor" };

    // Troubleshooting section
    juce::TextButton troubleshootingToggle { "Troubleshooting..." },
                     resetBrowserCacheButton { "Reset browser cache" },
                     resetSettingsButton { "Reset settings" };
    bool troubleshootingOpen { false };

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool syncingControls { false };
};

} // namespace musika::ui
