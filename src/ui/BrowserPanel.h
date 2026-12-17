// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "BrowserModel.h"
#include "BrowserThumbnails.h"
#include "../storage/DirectoryManager.h"
#include "../storage/FileSettings.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace musika::ui
{

/**
 * FL Studio 21+-inspired owner-drawn 2D retained-mode Browser panel.
 *
 * Implements the 6-zone architecture:
 *  1. Top saved-view filter tab bar (ALL, PROJECT, PLUGINS, PRESETS, SOUNDS, STARRED)
 *  2. Left-edge 15px micro-scrollbar rail (unobstructed rightward drag-and-drop)
 *  3. Hierarchical VFS + live DAW tree with recessed Current project box & 1px L-guides
 *  4. Variable-height rows (23px standard / 88px plugin GUI thumbnails) with O(log N) culling
 *  5. Reactive bottom metadata inspector + audio waveform scrubber preview
 *  6. Collapsible TAGS drawer + incremental search & folder action footer
 */
class BrowserPanel : public juce::Component,
                     private juce::ChangeListener,
                     private juce::Timer
{
public:
    BrowserPanel(musika::storage::DirectoryManager& dirManager,
                 juce::AudioDeviceManager& deviceManager);
    ~BrowserPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void refreshList();
    void syncDawState(const BrowserTreeBuilder::DawSnapshot& snapshot);
    void recordRecentItem(RecentEntry entry);
    void loadBrowserState(const juce::File& file);
    void saveBrowserState(const juce::File& file) const;
    void resetCaches(const juce::File& file);

    void stopPreview();
    void setOutputGain(float gain) noexcept { previewPlayer.setGain(gain * 0.5f); }

    void setActiveTab(TabId tab);
    TabId getActiveTab() const noexcept { return activeTab; }
    void setSearchQuery(const juce::String& query);
    void setActiveTag(const juce::String& tag);
    bool toggleStarredNode(const juce::String& nodeId);
    bool revealFile(const juce::File& file);

    const BrowserLayoutSolver& getLayout() const noexcept { return layoutSolver; }
    const InspectorMetadata& getSelectedMetadata() const noexcept { return selectedMetadata; }
    juce::String getSelectedNodeId() const noexcept { return selectedNodeId; }
    bool hasRightScrollBar() const noexcept;

    std::function<void(const juce::File&)> onAddSample;
    std::function<void(const juce::File&)> onAddAudioSource;
    std::function<void(const juce::String&)> onAddInstrument;
    std::function<void(const juce::String&)> onAddEffect;
    std::function<void(const juce::File&)> onOpenProject;
    std::function<void(int)> onSelectPattern;
    std::function<void(int)> onDeletePattern;
    std::function<void(int)> onSelectChannel;
    std::function<void(int, int)> onOpenEffect;
    std::function<void(std::uint64_t)> onRestoreHistory;
    std::function<void()> onLibraryChanged;
    std::function<void(const engine::AutomationTarget&)> onCreateAutomationClip;
    std::function<void(int autoChannelId, const engine::AutomationTarget&)> onLinkToAutomationClip;
    std::function<std::vector<std::pair<int, juce::String>>()> listAutomationClips;
    std::function<void(int channelId)> onOpenAutomationEditor;
    std::function<void(const engine::AutomationTarget&)> onDeleteInitializedControl;
    std::function<void()> onClearInitializedControls;
    std::function<storage::FileSettings()> getFileSettings;
    std::function<void(const juce::File&, std::optional<storage::ExternalToolSlot>)> onOpenInExternalEditor;

private:
    class MicroScrollRail;
    class TreeCanvas;
    class TreeViewport;
    class InspectorPane;
    class TagDrawer;

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void rebuildTreeAndLayout();
    void rebuildLayoutOnly();
    void selectNode(const BrowserNode* node, bool autoPreviewAudio);
    void activateNode(const BrowserNode& node);
    void showNodeContextMenu(const BrowserNode* node, juce::Point<int> screenPos);
    void showTabContextMenu(TabId tabId, juce::Component& anchor);
    void showFolderMenu(juce::Component& anchor);
    void promptAddFolder(storage::DirectoryCategory category);
    void previewSample(const juce::File& file, double startFraction = 0.0);
    void seekPreview(double fraction);
    void persistState();
    void updateTabButtonStyles();

    musika::storage::DirectoryManager& directoryManager;
    juce::AudioDeviceManager& audioDeviceManager;

    BrowserTreeBuilder::DawSnapshot dawSnapshot;
    BrowserStateStore stateStore;
    BrowserThumbnails thumbnails;
    std::vector<BrowserNode> treeRoots;
    BrowserLayoutSolver layoutSolver;

    TabId activeTab { TabId::all };
    juce::String selectedNodeId;
    InspectorMetadata selectedMetadata;
    juce::File selectedAudioFile;
    juce::String activeTag;
    bool tagDrawerVisible { false };
    juce::File stateFile;

    // Zone 1: Top tab bar
    std::array<juce::TextButton, static_cast<std::size_t>(TabId::count)> tabButtons;

    // Zone 2, 3, 4: Left micro-scrollbar + virtualized tree viewport
    std::unique_ptr<MicroScrollRail> scrollRail;
    std::unique_ptr<TreeCanvas> treeCanvas;
    std::unique_ptr<TreeViewport> treeViewport;
    juce::Label emptyLabel;

    // Zone 5: Bottom reactive metadata & waveform inspector
    std::unique_ptr<InspectorPane> inspectorPane;

    // Zone 6: Collapsible tag drawer & search/action footer
    std::unique_ptr<TagDrawer> tagDrawer;
    juce::TextButton tagsButton { "TAGS" };
    juce::TextEditor searchBox;
    juce::TextButton clearSearchButton { "x" };
    juce::TextButton folderMenuButton { "+" };

    // Audio preview transport
    juce::AudioFormatManager formatManager;
    juce::TimeSliceThread previewReader { "Musika Preview" };
    juce::AudioTransportSource previewTransport;
    juce::AudioSourcePlayer previewPlayer;
    std::unique_ptr<juce::AudioFormatReaderSource> currentReaderSource;
    juce::File previewingFile;
    std::unique_ptr<juce::FileChooser> fileChooser;
};

} // namespace musika::ui
