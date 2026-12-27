// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "WorkspaceTheme.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

namespace musika::ui
{

class PluginWindowFrame;

/**
 * Coordinates attached plugin subwindows with the main Musika window:
 * tracks owner movement/resizing, clamps attached windows inside the
 * workspace area, provides cascading initial placement, and broadcasts
 * theme updates.
 */
class PluginWindowHost : private juce::ComponentListener
{
public:
    PluginWindowHost() = default;
    ~PluginWindowHost() override;

    void setOwnerWindow(juce::Component* owner);
    void setWorkspaceBoundsProvider(std::function<juce::Rectangle<int>()> provider);
    juce::Component* owner() const noexcept { return ownerWindow; }

    juce::Rectangle<int> workspaceScreenBounds() const;
    juce::Point<int> nextCascadePosition(int width, int height);

    void registerWindow(PluginWindowFrame* window);
    void unregisterWindow(PluginWindowFrame* window);

    void applyTheme(const WorkspaceTheme& theme);
    void reclampAttachedWindows();
    int attachedCount() const noexcept;

private:
    void componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized) override;
    void componentBeingDeleted(juce::Component& component) override;

    juce::Component* ownerWindow { nullptr };
    std::function<juce::Rectangle<int>()> workspaceBoundsProvider;
    std::vector<PluginWindowFrame*> windows;
    juce::Rectangle<int> lastOwnerBounds;
    int cascadeIndex { 0 };
};

/**
 * Theme-synced DocumentWindow with a custom title bar and attach/detach support.
 *
 * When attached to a PluginWindowHost, the window moves with the owner window,
 * stays clamped so its title bar remains reachable inside the workspace bounds,
 * and (on Windows) uses GWLP_HWNDPARENT without WS_EX_APPWINDOW so it floats
 * above Musika without adding an extra taskbar button.
 */
class PluginWindowFrame : public juce::DocumentWindow
{
public:
    PluginWindowFrame(const juce::String& title,
                      PluginWindowHost* host,
                      const WorkspaceTheme* theme,
                      int requiredButtons = juce::DocumentWindow::minimiseButton
                                          | juce::DocumentWindow::closeButton);
    ~PluginWindowFrame() override;

    void setAttached(bool attach);
    bool isAttached() const noexcept { return attached; }
    void toggleAttached();

    void setDetachAllowed(bool allowed);
    bool isDetachAllowed() const noexcept { return detachAllowed; }

    void clampToHostBounds();
    void placeAttachedInitial(int width, int height);
    void applyTheme(const WorkspaceTheme& theme);

    void resized() override;
    void moved() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void activeWindowStatusChanged() override;
    void paintOverChildren(juce::Graphics& g) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

protected:
    virtual void onThemeChanged(const WorkspaceTheme&) {}

private:
    friend class PluginWindowHost;

    class DetachButton final : public juce::Button
    {
    public:
        DetachButton();
        void setAttachedState(bool isAttached);
        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                         bool shouldDrawButtonAsDown) override;

    private:
        bool attachedState { true };
    };

    void shiftWithHost(int dx, int dy);
    void clearHost() noexcept { host = nullptr; }
    void applyPlatformOwnership();
    void clearPlatformOwnership();
    void updateDetachButtonState();

    PluginWindowHost* host { nullptr };
    DetachButton detachButton;
    bool attached { true };
    bool detachAllowed { true };
    bool clampingBounds { false };
    juce::Rectangle<int> lastAttachedBounds;
    juce::Rectangle<int> lastDetachedBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginWindowFrame)
};

/**
 * PluginWindowFrame hosting an external VST3 AudioPluginInstance editor
 * (with GenericAudioProcessorEditor fallback).
 */
class ExternalPluginWindow final : public PluginWindowFrame
{
public:
    ExternalPluginWindow(juce::AudioPluginInstance& pluginInstance,
                         PluginWindowHost* host,
                         const WorkspaceTheme* theme);
    ~ExternalPluginWindow() override;

    juce::AudioPluginInstance& getPluginInstance() noexcept { return plugin; }

    void closeButtonPressed() override;
    void childBoundsChanged(juce::Component* child) override;

private:
    juce::AudioPluginInstance& plugin;
    bool syncingChildBounds { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExternalPluginWindow)
};

} // namespace musika::ui
