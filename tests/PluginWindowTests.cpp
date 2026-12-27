// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/EffectParameters.h"
#include "engine/Project.h"
#include "engine/SamplerSettings.h"
#include "hexion/Patch.h"
#include "kinetik/Patch.h"
#include "octaform/Patch.h"
#include "ui/AutomationClipEditor.h"
#include "ui/ChannelSamplerEditor.h"
#include "ui/EffectEditor.h"
#include "ui/HexionEditor.h"
#include "ui/KinetikEditor.h"
#include "ui/OctaformEditor.h"
#include "ui/PluginWindowFrame.h"
#include "ui/WorkspaceTheme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <set>

namespace
{
using namespace musika;
using namespace musika::ui;

class TestPluginFrame final : public PluginWindowFrame
{
public:
    using PluginWindowFrame::PluginWindowFrame;

    void closeButtonPressed() override
    {
        setVisible(false);
    }

    int themeChangeCount { 0 };
    int lastPresetSeen { -1 };

protected:
    void onThemeChanged(const WorkspaceTheme& theme) override
    {
        ++themeChangeCount;
        lastPresetSeen = theme.presetIndex();
    }
};

juce::Button* findButtonByName(juce::Component& root, const juce::String& name)
{
    for (auto* child : root.getChildren())
    {
        if (auto* btn = dynamic_cast<juce::Button*>(child); btn != nullptr && btn->getName() == name)
            return btn;
        if (auto* nested = findButtonByName(*child, name))
            return nested;
    }
    return nullptr;
}

float renderBackgroundLuminanceAndVerifyPaint(juce::Component& comp, int width, int height)
{
    comp.setBounds(0, 0, width, height);
    comp.resized();

    // Render editor background directly to verify theme bg fill luminance.
    juce::Image bgImage(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(bgImage);
        g.fillAll(juce::Colours::magenta);
        comp.paint(g);
    }

    const auto topLeft = bgImage.getPixelAt(1, 1);
    const auto bottomRight = bgImage.getPixelAt(width - 2, height - 2);
    CHECK(topLeft != juce::Colours::magenta);
    CHECK(bottomRight != juce::Colours::magenta);

    // Also render the entire component subtree to verify no child paint() crashes.
    juce::Image fullImage(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(fullImage);
        comp.paintEntireComponent(g, true);
    }

    return 0.5f * (topLeft.getPerceivedBrightness() + bottomRight.getPerceivedBrightness());
}

void verifyEditorThemeSync(const juce::String& label,
                           juce::Component& editor,
                           int width,
                           int height,
                           std::function<void(const WorkspaceTheme&)> applyFn)
{
    INFO("Editor: " << label.toStdString());

    WorkspaceTheme theme;

    // Preset 0: Slate (dark)
    theme.apply(0);
    applyFn(theme);
    const float darkLum = renderBackgroundLuminanceAndVerifyPaint(editor, width, height);
    CHECK(darkLum < 0.5f);

    // Preset 3: FL Carbon (dark)
    theme.apply(3);
    applyFn(theme);
    const float carbonLum = renderBackgroundLuminanceAndVerifyPaint(editor, width, height);
    CHECK(carbonLum < 0.5f);

    // Preset 8: Daylight Studio (light)
    theme.apply(8);
    applyFn(theme);
    const float lightLum = renderBackgroundLuminanceAndVerifyPaint(editor, width, height);
    CHECK(lightLum > 0.5f);
    CHECK(lightLum > darkLum + 0.35f);
}

int addTestAutomationChannel(engine::Project& project)
{
    engine::AutomationClipData data;
    data.lengthTicks = 2 * engine::ticksPerBar;
    data.nodes = {
        { 0, 0.25, 0.0, engine::CurveType::singleCurve },
        { engine::ticksPerBar, 0.85, 0.0, engine::CurveType::singleCurve },
        { 2 * engine::ticksPerBar, 0.4, 0.0, engine::CurveType::singleCurve }
    };
    const int idx = project.addAutomationChannel("TestAuto", std::move(data));
    return project.channels[static_cast<std::size_t>(idx)].id;
}
} // namespace

TEST_CASE("resolvePluginColours handles all 9 presets and custom ThemeOverrides", "[pluginwindow]")
{
    REQUIRE(workspace::presetCount == 9);

    for (int preset = 0; preset < workspace::presetCount; ++preset)
    {
        INFO("Preset " << preset << " (" << workspace::names[static_cast<std::size_t>(preset)] << ")");
        const auto c = workspace::resolvePluginColours(workspace::palettes[static_cast<std::size_t>(preset)]);

        if (preset == 8)
            CHECK(c.isLight);
        else
            CHECK_FALSE(c.isLight);

        // Key semantic roles must be visually distinct (distinct ARGB values).
        const std::set<juce::uint32> uniqueArgb {
            c.bg.getARGB(),
            c.surface.getARGB(),
            c.ink.getARGB(),
            c.border.getARGB(),
            c.onAccent.getARGB()
        };
        CHECK(uniqueArgb.size() == 5);

        // Ensure readable contrast between ink and bg/surface, and between onAccent and accent.
        CHECK(std::abs(c.ink.getPerceivedBrightness() - c.bg.getPerceivedBrightness()) > 0.4f);
        CHECK(std::abs(c.ink.getPerceivedBrightness() - c.surface.getPerceivedBrightness()) > 0.35f);
        CHECK(std::abs(c.onAccent.getPerceivedBrightness() - c.accent.getPerceivedBrightness()) > 0.25f);
    }

    SECTION("Custom accent, background, panel, and contrast overrides propagate cleanly")
    {
        workspace::ThemeOverrides overrides;
        overrides.accent = juce::Colour(0xffea3388);
        overrides.background = juce::Colour(0xff0b0c10);
        overrides.panel = juce::Colour(0xff1c1f28);
        overrides.contrast = 1.35f;

        const auto resolvedPalette = workspace::resolvePalette(0, overrides);
        const auto resolved = workspace::resolvePluginColours(resolvedPalette);

        WorkspaceTheme theme;
        theme.apply(0, overrides);
        const auto fromTheme = theme.pluginColours();

        CHECK_FALSE(resolved.isLight);
        CHECK(resolved.accent == *overrides.accent);
        CHECK(fromTheme.accent == *overrides.accent);
        CHECK(fromTheme.bg == resolved.bg);
        CHECK(fromTheme.surface == resolved.surface);
        CHECK(fromTheme.ink == resolved.ink);
        CHECK(fromTheme.border == resolved.border);
        CHECK(fromTheme.onAccent == resolved.accent.contrasting());

        // Contrast boost pushes background darker than the unadjusted override.
        CHECK(resolved.bg.getPerceivedBrightness() <= overrides.background->getPerceivedBrightness());
        // Panel override propagates without reverting to preset 0 panel.
        CHECK(resolved.surface == *overrides.panel);
        CHECK(resolved.surface != workspace::palettes[0].panel);

        // Switching to a light background override flips isLight cleanly.
        workspace::ThemeOverrides lightOverride;
        lightOverride.background = juce::Colour(0xfff0f2f5);
        const auto lightColours = workspace::resolvePluginColours(workspace::resolvePalette(0, lightOverride));
        CHECK(lightColours.isLight);
    }
}

TEST_CASE("PluginWindowFrame uses custom title bar and toggles attach/detach state", "[pluginwindow]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::Rectangle<int> workspaceBounds { 100, 100, 1200, 700 };
    PluginWindowHost host;
    host.setOwnerWindow(nullptr);
    host.setWorkspaceBoundsProvider([workspaceBounds] { return workspaceBounds; });

    WorkspaceTheme theme;
    theme.apply(0);

    TestPluginFrame frame("Test Plugin", &host, &theme);
    frame.setSize(400, 300);

    CHECK_FALSE(frame.isUsingNativeTitleBar());
    CHECK(frame.getTitleBarHeight() == WorkspaceTheme::pluginTitleBarHeight);
    CHECK(frame.isAttached());
    CHECK(host.attachedCount() == 1);

    auto* detachBtn = findButtonByName(frame, "Detach");
    REQUIRE(detachBtn != nullptr);
    CHECK(detachBtn->getTooltip().startsWith("Detach"));

    frame.toggleAttached();
    CHECK_FALSE(frame.isAttached());
    CHECK(host.attachedCount() == 0);
    CHECK(detachBtn->getTooltip().startsWith("Attach"));

    frame.setAttached(true);
    CHECK(frame.isAttached());
    CHECK(host.attachedCount() == 1);
    CHECK(detachBtn->getTooltip().startsWith("Detach"));

    frame.setAttached(false);
    CHECK_FALSE(frame.isAttached());
    CHECK(detachBtn->getTooltip().startsWith("Attach"));

    frame.toggleAttached();
    CHECK(frame.isAttached());
    CHECK(detachBtn->getTooltip().startsWith("Detach"));

    frame.setVisible(true);
    CHECK(frame.isVisible());
    frame.closeButtonPressed();
    CHECK_FALSE(frame.isVisible());
}

TEST_CASE("PluginWindowHost clamps attached windows, cascades placement, and auto-unregisters", "[pluginwindow]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    const juce::Rectangle<int> workspaceBounds { 100, 100, 1200, 700 };
    PluginWindowHost host;
    host.setOwnerWindow(nullptr);
    host.setWorkspaceBoundsProvider([workspaceBounds] { return workspaceBounds; });

    WorkspaceTheme theme;
    theme.apply(0);

    SECTION("Out-of-bounds clamping respects attached vs detached state")
    {
        TestPluginFrame frame("Clamp Test", &host, &theme);
        frame.placeAttachedInitial(400, 300);

        frame.setTopLeftPosition(-500, -500);
        frame.clampToHostBounds();
        CHECK(frame.getX() >= workspaceBounds.getX());
        CHECK(frame.getY() >= workspaceBounds.getY());
        CHECK(workspaceBounds.contains(frame.getPosition()));

        frame.setTopLeftPosition(5000, 5000);
        frame.clampToHostBounds();
        CHECK(frame.getX() >= workspaceBounds.getX());
        CHECK(frame.getY() >= workspaceBounds.getY());
        CHECK(frame.getRight() <= workspaceBounds.getRight());
        CHECK(frame.getBottom() <= workspaceBounds.getBottom());

        // Detached window must not be clamped back inside workspace bounds.
        frame.setAttached(false);
        frame.setTopLeftPosition(-500, -500);
        frame.clampToHostBounds();
        CHECK(frame.getX() == -500);
        CHECK(frame.getY() == -500);

        frame.setTopLeftPosition(5000, 5000);
        frame.clampToHostBounds();
        CHECK(frame.getX() == 5000);
        CHECK(frame.getY() == 5000);

        // Re-attaching brings the window back inside workspace bounds.
        frame.setAttached(true);
        CHECK(workspaceBounds.contains(frame.getPosition()));
        CHECK(frame.getRight() <= workspaceBounds.getRight());
        CHECK(frame.getBottom() <= workspaceBounds.getBottom());
    }

    SECTION("nextCascadePosition returns staggered positions inside workspace bounds")
    {
        const auto p1 = host.nextCascadePosition(400, 300);
        const auto p2 = host.nextCascadePosition(400, 300);
        const auto p3 = host.nextCascadePosition(400, 300);

        CHECK(p1 != p2);
        CHECK(p2 != p3);
        CHECK(workspaceBounds.contains(p1));
        CHECK(workspaceBounds.contains(p2));
        CHECK(workspaceBounds.contains(p3));
        CHECK(p1.x + 400 <= workspaceBounds.getRight());
        CHECK(p1.y + 300 <= workspaceBounds.getBottom());
        CHECK(p2.x + 400 <= workspaceBounds.getRight());
        CHECK(p2.y + 300 <= workspaceBounds.getBottom());
        CHECK(p3.x + 400 <= workspaceBounds.getRight());
        CHECK(p3.y + 300 <= workspaceBounds.getBottom());
    }

    SECTION("Destroying registered windows auto-unregisters and applyTheme remains safe")
    {
        {
            auto w1 = std::make_unique<TestPluginFrame>("W1", &host, &theme);
            auto w2 = std::make_unique<TestPluginFrame>("W2", &host, &theme);
            CHECK(host.attachedCount() == 2);

            theme.apply(8);
            host.applyTheme(theme);
            CHECK(w1->themeChangeCount == 1);
            CHECK(w1->lastPresetSeen == 8);
            CHECK(w2->themeChangeCount == 1);
            CHECK(w2->lastPresetSeen == 8);

            w1.reset();
            CHECK(host.attachedCount() == 1);

            w2.reset();
            CHECK(host.attachedCount() == 0);
        }

        theme.apply(3);
        host.applyTheme(theme);
        CHECK(host.attachedCount() == 0);
    }
}

TEST_CASE("All 6 native plugin editors sync themes and paint cleanly across dark and light presets", "[pluginwindow]")
{
    juce::ScopedJuceInitialiser_GUI gui;

    SECTION("EffectEditor")
    {
        EffectEditor::State state;
        state.parameters = engine::defaultEffectParameters(engine::ProcessorKind::equalizer, 0.5f);
        state.amount = 0.5f;
        state.mix = 1.0f;
        state.rate = 48000.0;
        state.bpm = 120.0;

        EffectEditor editor(engine::ProcessorKind::equalizer, "Equalizer", "Master", state);
        verifyEditorThemeSync("EffectEditor", editor, 888, 540, [&](const WorkspaceTheme& theme)
        {
            editor.setLookAndFeel(const_cast<WorkspaceTheme*>(&theme));
            editor.applyTheme(theme);
        });
        editor.setLookAndFeel(nullptr);
    }

    SECTION("HexionEditor")
    {
        HexionEditor editor(hexion::compile(hexion::factoryPatch(0)), 48000.0);
        verifyEditorThemeSync("HexionEditor", editor, 920, 620, [&](const WorkspaceTheme& theme)
        {
            editor.applyTheme(theme);
        });
    }

    SECTION("OctaformEditor")
    {
        OctaformEditor editor(octaform::compile(octaform::defaultPatch()), 48000.0);
        verifyEditorThemeSync("OctaformEditor", editor, 1120, 760, [&](const WorkspaceTheme& theme)
        {
            editor.applyTheme(theme);
        });
    }

    SECTION("KinetikEditor")
    {
        KinetikEditor editor(kinetik::compile(kinetik::defaultPatch()), 48000.0);
        verifyEditorThemeSync("KinetikEditor", editor, 1100, 740, [&](const WorkspaceTheme& theme)
        {
            editor.applyTheme(theme);
        });
    }

    SECTION("ChannelSamplerEditor")
    {
        engine::Project project;
        const int chIdx = project.addChannel("Kick", {}, nullptr);
        const int chId = project.channels[static_cast<std::size_t>(chIdx)].id;

        ChannelSamplerEditor editor(chId, "Kick", juce::File{}, nullptr, nullptr,
                                    engine::MixSettings{}, 0, 5, 120.0, engine::SamplerSettings{});
        verifyEditorThemeSync("ChannelSamplerEditor", editor, 720, 520, [&](const WorkspaceTheme& theme)
        {
            editor.applyTheme(theme);
        });
    }

    SECTION("AutomationClipEditor and standalone AutomationClipWindow")
    {
        engine::Project project;
        const int autoChId = addTestAutomationChannel(project);

        AutomationClipEditor editor(autoChId, project);
        verifyEditorThemeSync("AutomationClipEditor", editor, 760, 620, [&](const WorkspaceTheme& theme)
        {
            editor.applyTheme(theme);
        });

        AutomationClipWindow standaloneWindow(autoChId, project);
        CHECK_FALSE(standaloneWindow.isUsingNativeTitleBar());
        CHECK(standaloneWindow.getTitleBarHeight() == WorkspaceTheme::pluginTitleBarHeight);
        standaloneWindow.setSize(760, 620);
        standaloneWindow.setVisible(true);
        standaloneWindow.closeButtonPressed();
        CHECK_FALSE(standaloneWindow.isVisible());
    }
}
