#include "ui/Workspace.h"
#include "ui/WorkspaceIconButton.h"
#include "ui/FileSettingsPanel.h"
#include "ui/MixerComponent.h"
#include <catch2/catch_test_macros.hpp>

using musika::ui::Pane;
using musika::ui::Workspace;

namespace
{
juce::MouseEvent pointerEvent(juce::Component& component, juce::Point<int> position, int buttons, bool dragged)
{
    const auto pointer = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return { pointer, position.toFloat(), juce::ModifierKeys(buttons), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &component, &component, now, position.toFloat(), now, 1, dragged };
}

template <typename Control, typename Match>
Control* findControl(juce::Component& component, const Match& match)
{
    if (auto* control = dynamic_cast<Control*>(&component); control && match(*control))
        return control;
    for (auto* child : component.getChildren())
        if (auto* control = findControl<Control>(*child, match))
            return control;
    return nullptr;
}

bool showsWithin(const juce::Component& child, const juce::Component& ancestor)
{
    for (auto* item = &child; item != &ancestor; item = item->getParentComponent())
        if (item == nullptr || !item->isVisible())
            return false;
    return true;
}
}

TEST_CASE("Transport icon changes keep the hover and accessibility names in sync")
{
    juce::ScopedJuceInitialiser_GUI gui;
    using musika::ui::WorkspaceIconButton;
    using Icon = WorkspaceIconButton::Icon;

    WorkspaceIconButton play("Play", Icon::play);
    CHECK(play.getTooltip() == "Play");
    play.setPresentation(Icon::pause, "Pause");
    CHECK(play.getTooltip() == "Pause");
    CHECK(play.getTitle() == "Pause");
    play.setPresentation(Icon::play, "Play");
    CHECK(play.getTooltip() == "Play");

    WorkspaceIconButton mode("Pattern mode", Icon::patternMode);
    CHECK(mode.getTooltip() == "Pattern mode");
    mode.setPresentation(Icon::songMode, "Song mode");
    CHECK(mode.getTooltip() == "Song mode");
    CHECK(mode.getTitle() == "Song mode");
    mode.setPresentation(Icon::patternMode, "Pattern mode");
    CHECK(mode.getTooltip() == "Pattern mode");
}

TEST_CASE("The Mixer inspector remains reachable when docking and floating the workspace pane")
{
    juce::ScopedJuceInitialiser_GUI gui;
    musika::engine::Project project;
    auto& slot = project.buses[1].effects.emplace_back();
    slot.kind = musika::engine::ProcessorKind::vst3;
    slot.name = "Test VST3";
    musika::engine::Sequencer sequencer;
    Workspace workspace;
    musika::ui::MixerComponent mixer(project, sequencer);
    workspace.setSize(1000, 720);
    workspace.content(Pane::mixer).addAndMakeVisible(mixer);
    workspace.setContentLayout(Pane::mixer, [&](auto area) { mixer.setBounds(area); });
    workspace.resized();

    const auto button = [&](const juce::String& text)
    {
        return findControl<juce::Button>(mixer, [&](const auto& control) { return control.getButtonText() == text; });
    };
    auto* insert = button("Insert 1");
    auto* back = button("Back to Mixer");
    auto* effects = button("Effects");
    auto* track = button("Track");
    auto* routing = button("Routing");
    auto* invert = button("Invert polarity");
    REQUIRE(insert != nullptr);
    REQUIRE(back != nullptr);
    REQUIRE(effects != nullptr);
    REQUIRE(track != nullptr);
    REQUIRE(routing != nullptr);
    REQUIRE(invert != nullptr);
    CHECK(effects->getTooltip() == "Effects");
    CHECK(track->getTooltip() == "Track");
    CHECK(routing->getTooltip() == "Routing");
    CHECK_FALSE(showsWithin(*back, mixer));
    insert->onClick();
    int edits = 0;
    mixer.onEdit = [&](bool commit) { if (commit) ++edits; };
    auto* wet = findControl<juce::Slider>(mixer, [](const auto& control) { return control.getTitle() == "Slot 1 wet mix"; });
    REQUIRE(wet != nullptr);
    REQUIRE(showsWithin(*wet, mixer));
    wet->onDragStart();
    wet->setValue(40.0, juce::sendNotificationSync);
    wet->setValue(50.0, juce::sendNotificationSync);
    CHECK(slot.mix == 0.5f);
    CHECK(edits == 0);
    wet->onDragEnd();
    CHECK(edits == 1);

    track->onClick();
    CHECK(track->getToggleState());
    CHECK_FALSE(effects->getToggleState());
    REQUIRE(showsWithin(*invert, mixer));
    invert->setToggleState(true, juce::dontSendNotification);
    invert->onClick();
    CHECK(project.buses[1].invertPolarity);
    CHECK_FALSE(project.buses[0].invertPolarity);
    CHECK(edits == 2);

    workspace.floatPane(Pane::mixer);
    workspace.setSize(530, 450);
    CHECK_FALSE(workspace.isDocked(Pane::mixer));
    REQUIRE(showsWithin(*back, mixer));
    CHECK_FALSE(showsWithin(*insert, mixer));
    back->onClick();
    CHECK(showsWithin(*insert, mixer));
    CHECK_FALSE(showsWithin(*track, mixer));
    insert->onClick();
    CHECK(showsWithin(*invert, mixer));
    CHECK(invert->getToggleState());
    routing->onClick();
    CHECK(routing->getToggleState());
    effects->onClick();
    CHECK(effects->getToggleState());
    CHECK(showsWithin(*wet, mixer));
}

TEST_CASE("Workspace keeps editor components alive when docking, floating and closing panes")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Workspace workspace;
    workspace.setSize(1000, 650);
    CHECK(workspace.isOpen(Pane::playlist));
    CHECK(workspace.isDocked(Pane::mixer));
    CHECK(workspace.paneBounds(Pane::playlist).getBottom() < workspace.paneBounds(Pane::mixer).getY());
    CHECK_FALSE(workspace.isOpen(Pane::piano));

    auto* piano = &workspace.content(Pane::piano);
    workspace.show(Pane::piano);
    workspace.show(Pane::rack);
    CHECK(workspace.active() == Pane::rack);
    CHECK(workspace.isOpen(Pane::piano));
    CHECK_FALSE(workspace.isDocked(Pane::rack));

    workspace.dock(Pane::piano, Workspace::Edge::right, Pane::playlist);
    workspace.dock(Pane::rack, Workspace::Edge::left);
    CHECK(workspace.active() == Pane::rack);
    CHECK(workspace.paneBounds(Pane::rack).getRight() < workspace.paneBounds(Pane::playlist).getX());
    CHECK(workspace.paneBounds(Pane::playlist).getRight() < workspace.paneBounds(Pane::piano).getX());
    CHECK(workspace.paneBounds(Pane::piano).getBottom() < workspace.paneBounds(Pane::mixer).getY());

    workspace.close(Pane::piano);
    CHECK_FALSE(workspace.isOpen(Pane::piano));
    CHECK(workspace.paneBounds(Pane::playlist).getRight() == workspace.getWidth());
    workspace.show(Pane::piano);
    CHECK(workspace.isDocked(Pane::piano));
    CHECK(&workspace.content(Pane::piano) == piano);

    workspace.floatPane(Pane::piano);
    CHECK_FALSE(workspace.isDocked(Pane::piano));
    CHECK(workspace.paneBounds(Pane::playlist).getRight() == workspace.getWidth());
    workspace.setSize(520, 300);
    for (const auto pane : Workspace::panes)
        CHECK(workspace.getLocalBounds().contains(workspace.paneBounds(pane)));
}

TEST_CASE("Workspace restores dock placement and visibility and rejects invalid settings")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Workspace original;
    original.setSize(1050, 650);
    original.dock(Pane::rack, Workspace::Edge::top, Pane::playlist);
    original.show(Pane::piano);
    original.close(Pane::mixer);
    auto saved = original.save();

    Workspace restored;
    restored.setSize(1050, 650);
    REQUIRE(restored.restore(*saved));
    for (const auto pane : Workspace::panes)
    {
        CHECK(restored.isOpen(pane) == original.isOpen(pane));
        CHECK(restored.isDocked(pane) == original.isDocked(pane));
        if (restored.isOpen(pane))
            CHECK(restored.paneBounds(pane) == original.paneBounds(pane));
    }
    CHECK(restored.active() == original.active());
    CHECK(restored.save()->toString() == saved->toString());

    saved->getChildByName("split")->setAttribute("ratio", 1.4);
    CHECK_FALSE(restored.restore(*saved));
    CHECK(restored.isDocked(Pane::rack));
    CHECK_FALSE(restored.isOpen(Pane::mixer));
    restored.reset();
    CHECK_FALSE(restored.isOpen(Pane::rack));
    CHECK(restored.isOpen(Pane::mixer));
}

TEST_CASE("Maximising and switching panes preserves their dock and floating layouts")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Workspace workspace;
    workspace.setSize(1000, 650);
    workspace.show(Pane::piano);
    auto& piano = *workspace.content(Pane::piano).getParentComponent();
    auto& playlist = *workspace.content(Pane::playlist).getParentComponent();
    const auto floatingBounds = piano.getBounds();
    const auto dockedBounds = playlist.getBounds();

    workspace.toggleMaximise();
    REQUIRE(workspace.isMaximised());
    CHECK(piano.getBounds() == workspace.getLocalBounds());
    CHECK_FALSE(playlist.isVisible());
    CHECK(workspace.isDocked(Pane::playlist));

    workspace.show(Pane::playlist);
    CHECK(playlist.isVisible());
    CHECK_FALSE(piano.isVisible());
    CHECK(playlist.getBounds() == workspace.getLocalBounds());

    workspace.toggleMaximise();
    CHECK_FALSE(workspace.isMaximised());
    CHECK(piano.isVisible());
    CHECK(piano.getBounds() == floatingBounds);
    CHECK(playlist.getBounds() == dockedBounds);
}

TEST_CASE("Dragging the workspace title and divider docks, floats and resizes the same pane")
{
    juce::ScopedJuceInitialiser_GUI gui;
    Workspace workspace;
    workspace.setSize(1000, 650);
    workspace.setVisible(true);
    workspace.show(Pane::rack);
    auto& frame = *workspace.content(Pane::rack).getParentComponent();
    const auto dragPane = [&](juce::Point<int> destination)
    {
        constexpr auto left = juce::ModifierKeys::leftButtonModifier;
        frame.mouseDown(pointerEvent(frame, { 60, 12 }, left, false));
        frame.mouseDrag(pointerEvent(frame, frame.getLocalPoint(&workspace, destination), left, true));
        frame.mouseUp(pointerEvent(frame, frame.getLocalPoint(&workspace, destination), 0, true));
    };

    dragPane({ 7, 210 });
    REQUIRE(workspace.isDocked(Pane::rack));
    CHECK(workspace.paneBounds(Pane::rack).getX() == 0);
    CHECK(workspace.paneBounds(Pane::rack).getRight() < workspace.paneBounds(Pane::playlist).getX());

    const auto before = workspace.paneBounds(Pane::rack);
    auto* divider = workspace.getComponentAt(before.getRight() + 2, 100);
    REQUIRE(divider != nullptr);
    REQUIRE(divider != &workspace);
    const auto dividerPoint = divider->getLocalPoint(&workspace, juce::Point<int> { before.getRight() + 65, 100 });
    divider->mouseDrag(pointerEvent(*divider, dividerPoint, juce::ModifierKeys::leftButtonModifier, true));
    CHECK(workspace.paneBounds(Pane::rack).getWidth() > before.getWidth());

    dragPane({ 550, 210 });
    CHECK_FALSE(workspace.isDocked(Pane::rack));
    CHECK(workspace.getLocalBounds().contains(workspace.paneBounds(Pane::rack)));
    CHECK(workspace.content(Pane::rack).getParentComponent() == &frame);
}

TEST_CASE("FileSettingsPanel builds headless, clamps backups 1-999, and emits changes", "[filesettings]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    musika::storage::FileSettings initial;
    musika::ui::FileSettingsPanel panel(initial, {});
    panel.setSize(640, 660);

    std::optional<musika::storage::FileSettings> lastSettings;
    std::optional<std::vector<musika::storage::ManagedDirectory>> lastFolders;
    panel.onFileSettingsChanged = [&](const musika::storage::FileSettings& s) { lastSettings = s; };
    panel.onSearchFoldersChanged = [&](const std::vector<musika::storage::ManagedDirectory>& f) { lastFolders = f; };

    CHECK(panel.getMaxBackupsSlider().getMinimum() == 1.0);
    CHECK(panel.getMaxBackupsSlider().getMaximum() == 999.0);

    panel.getAutosaveCombo().setSelectedId(static_cast<int>(musika::storage::AutosaveMode::frequently) + 1,
                                           juce::sendNotificationSync);
    REQUIRE(lastSettings.has_value());
    CHECK(lastSettings->autosave == musika::storage::AutosaveMode::frequently);

    panel.getMaxBackupsSlider().setValue(5000.0, juce::sendNotificationSync);
    CHECK(lastSettings->maxBackups == 999);

    std::vector<musika::storage::ManagedDirectory> many;
    const auto base = juce::File::getSpecialLocation(juce::File::tempDirectory);
    for (int i = 0; i < 35; ++i)
        many.push_back({ "Slot " + juce::String(i), base.getChildFile("S" + juce::String(i)),
                         musika::storage::DirectoryCategory::Samples });
    panel.setSearchFolderSlotsForTest(std::move(many));
    REQUIRE(lastFolders.has_value());
    CHECK(lastFolders->size() == musika::storage::FileSettings::maxSearchFolders);
}

TEST_CASE("FileSettingsPanel adds, compacts, and removes extra browser folders", "[filesettings]")
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("MusikaPanelFolders_" + juce::String(juce::Time::getHighResolutionTicks()));
    tempRoot.createDirectory();

    const auto d1 = tempRoot.getChildFile("Drums");
    const auto d2 = tempRoot.getChildFile("Synths");
    const auto d3 = tempRoot.getChildFile("FX");
    d1.createDirectory();
    d2.createDirectory();
    d3.createDirectory();

    musika::ui::FileSettingsPanel panel(musika::storage::FileSettings{}, {});
    panel.setSize(640, 660);

    std::vector<musika::storage::ManagedDirectory> emitted;
    int emitCount = 0;
    panel.onSearchFoldersChanged = [&](const std::vector<musika::storage::ManagedDirectory>& folders)
    {
        emitted = folders;
        ++emitCount;
    };

    CHECK(panel.getAddSearchFolderButton().isEnabled());
    CHECK_FALSE(panel.getRemoveSearchFolderButton().isEnabled());

    REQUIRE(panel.addSearchFolder(d1, musika::storage::DirectoryCategory::Samples, "01_Drums"));
    REQUIRE(panel.addSearchFolder(d2, musika::storage::DirectoryCategory::Presets));
    REQUIRE(panel.addSearchFolder(d3, musika::storage::DirectoryCategory::Projects, "Songs"));
    CHECK_FALSE(panel.addSearchFolder(d1, musika::storage::DirectoryCategory::Samples)); // duplicate rejected
    CHECK(emitCount == 3);
    REQUIRE(emitted.size() == 3);
    CHECK(emitted[0].name == "01_Drums");
    CHECK(emitted[1].name == "Synths"); // leaf fallback
    CHECK(panel.getRemoveSearchFolderButton().isEnabled()); // newly added row is selected

    // Remove middle item (row 1) -> compacts remaining items
    REQUIRE(panel.removeSearchFolderAt(1));
    REQUIRE(emitted.size() == 2);
    CHECK(emitted[0].path == d1);
    CHECK(emitted[1].path == d3);
    CHECK(panel.getRemoveSearchFolderButton().isEnabled());

    // Remove remaining two
    REQUIRE(panel.removeSearchFolderAt(0));
    REQUIRE(panel.removeSearchFolderAt(0));
    CHECK(emitted.empty());
    CHECK_FALSE(panel.getRemoveSearchFolderButton().isEnabled());
    CHECK_FALSE(panel.removeSearchFolderAt(0));

    // Fill to 30 and verify Add button disables
    for (int i = 0; i < musika::storage::FileSettings::maxSearchFolders; ++i)
    {
        const auto slotDir = tempRoot.getChildFile("Slot_" + juce::String(i));
        slotDir.createDirectory();
        REQUIRE(panel.addSearchFolder(slotDir));
    }
    CHECK_FALSE(panel.getAddSearchFolderButton().isEnabled());

    tempRoot.deleteRecursively();
}
