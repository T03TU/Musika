// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "PluginWindowFrame.h"
#include <algorithm>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace musika::ui
{

namespace
{
bool isComponentMinimised(const juce::Component* component) noexcept
{
    if (component == nullptr)
        return false;

    if (const auto* peer = component->getPeer())
        if (peer->isMinimised())
            return true;

    if (const auto* dw = dynamic_cast<const juce::DocumentWindow*>(component))
        if (dw->isMinimised())
            return true;

    return false;
}
} // namespace

//==============================================================================
// PluginWindowHost

PluginWindowHost::~PluginWindowHost()
{
    if (ownerWindow != nullptr)
    {
        ownerWindow->removeComponentListener(this);
        ownerWindow = nullptr;
    }

    for (auto* w : windows)
        if (w != nullptr)
            w->clearHost();
    windows.clear();
}

void PluginWindowHost::setOwnerWindow(juce::Component* owner)
{
    if (ownerWindow == owner)
        return;

    if (ownerWindow != nullptr)
        ownerWindow->removeComponentListener(this);

    ownerWindow = owner;
    lastOwnerBounds = ownerWindow != nullptr ? ownerWindow->getScreenBounds() : juce::Rectangle<int>{};

    if (ownerWindow != nullptr)
        ownerWindow->addComponentListener(this);

    for (auto* w : windows)
        if (w != nullptr)
            w->applyPlatformOwnership();
}

void PluginWindowHost::setWorkspaceBoundsProvider(std::function<juce::Rectangle<int>()> provider)
{
    workspaceBoundsProvider = std::move(provider);
}

juce::Rectangle<int> PluginWindowHost::workspaceScreenBounds() const
{
    if (workspaceBoundsProvider)
    {
        const auto provided = workspaceBoundsProvider();
        if (!provided.isEmpty())
            return provided;
    }

    if (ownerWindow != nullptr)
    {
        const auto ownerBounds = ownerWindow->getScreenBounds();
        if (!ownerBounds.isEmpty())
            return ownerBounds;
    }

    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        return display->userArea;

    return {};
}

juce::Point<int> PluginWindowHost::nextCascadePosition(int width, int height)
{
    constexpr int stepX = 28;
    constexpr int stepY = 28;
    constexpr int slots = 8;

    const int slot = cascadeIndex % slots;
    ++cascadeIndex;

    const auto ws = workspaceScreenBounds();
    if (ws.isEmpty())
        return { 100 + slot * stepX, 100 + slot * stepY };

    int x = ws.getX() + 32 + slot * stepX;
    int y = ws.getY() + 28 + slot * stepY;

    if (ws.getWidth() > width)
        x = juce::jlimit(ws.getX(), ws.getRight() - width, x);
    else
        x = ws.getX();

    if (ws.getHeight() > height)
        y = juce::jlimit(ws.getY(), ws.getBottom() - height, y);
    else
        y = ws.getY();

    return { x, y };
}

void PluginWindowHost::registerWindow(PluginWindowFrame* window)
{
    if (window == nullptr)
        return;

    if (std::find(windows.begin(), windows.end(), window) == windows.end())
        windows.push_back(window);
}

void PluginWindowHost::unregisterWindow(PluginWindowFrame* window)
{
    windows.erase(std::remove(windows.begin(), windows.end(), window), windows.end());
}

void PluginWindowHost::applyTheme(const WorkspaceTheme& theme)
{
    for (auto* w : windows)
        if (w != nullptr)
            w->applyTheme(theme);
}

void PluginWindowHost::reclampAttachedWindows()
{
    if (ownerWindow != nullptr && (!ownerWindow->isVisible() || isComponentMinimised(ownerWindow)))
        return;

    for (auto* w : windows)
        if (w != nullptr && w->isAttached())
            w->clampToHostBounds();
}

int PluginWindowHost::attachedCount() const noexcept
{
    int count = 0;
    for (const auto* w : windows)
        if (w != nullptr && w->isAttached())
            ++count;
    return count;
}

void PluginWindowHost::componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized)
{
    if (&component != ownerWindow || !ownerWindow->isVisible() || isComponentMinimised(ownerWindow))
        return;

    const auto newBounds = ownerWindow->getScreenBounds();
    const bool hadLastBounds = !lastOwnerBounds.isEmpty();
    const int dx = hadLastBounds ? (newBounds.getX() - lastOwnerBounds.getX()) : 0;
    const int dy = hadLastBounds ? (newBounds.getY() - lastOwnerBounds.getY()) : 0;
    lastOwnerBounds = newBounds;

    if (wasMoved && hadLastBounds && (dx != 0 || dy != 0))
    {
        for (auto* w : windows)
            if (w != nullptr && w->isAttached())
                w->shiftWithHost(dx, dy);
    }

    if (wasResized || wasMoved)
        reclampAttachedWindows();
}

void PluginWindowHost::componentBeingDeleted(juce::Component& component)
{
    if (&component != ownerWindow)
        return;

    ownerWindow->removeComponentListener(this);
    ownerWindow = nullptr;
    lastOwnerBounds = {};

    for (auto* w : windows)
        if (w != nullptr)
            w->clearPlatformOwnership();
}

//==============================================================================
// PluginWindowFrame::DetachButton

PluginWindowFrame::DetachButton::DetachButton()
    : juce::Button("Detach")
{
    setWantsKeyboardFocus(false);
    setAttachedState(true);
}

void PluginWindowFrame::DetachButton::setAttachedState(bool isAttached)
{
    attachedState = isAttached;
    setTooltip(attachedState ? "Detach plugin into separate window"
                             : "Attach plugin inside Musika window");
    repaint();
}

void PluginWindowFrame::DetachButton::paintButton(juce::Graphics& g,
                                                    bool shouldDrawButtonAsHighlighted,
                                                    bool shouldDrawButtonAsDown)
{
    const auto& pal = workspace::colours(*this);
    const auto bounds = getLocalBounds().toFloat();

    // Paint an opaque title-bar backdrop matching WorkspaceTheme::drawDocumentWindowTitleBar
    // so long window titles cannot bleed visibly behind the detach icon.
    g.setGradientFill(juce::ColourGradient(pal.panel, 0.0f, 0.0f,
                                           pal.background, 0.0f, bounds.getHeight(), false));
    g.fillRect(bounds);

    const auto buttonFillArea = bounds.withTrimmedTop(2.0f).withTrimmedBottom(1.0f);
    if (shouldDrawButtonAsDown)
    {
        g.setColour(pal.raised.darker(0.15f));
        g.fillRect(buttonFillArea);
    }
    else if (shouldDrawButtonAsHighlighted)
    {
        g.setColour(pal.raised);
        g.fillRect(buttonFillArea);
    }

    g.setColour(pal.accent);
    g.fillRect(0.0f, 0.0f, bounds.getWidth(), 2.0f);
    g.setColour(pal.line);
    g.fillRect(0.0f, bounds.getHeight() - 1.0f, bounds.getWidth(), 1.0f);

    const auto iconColour = shouldDrawButtonAsHighlighted ? pal.accent
                          : (!attachedState ? pal.accent.withAlpha(0.85f) : pal.muted);
    g.setColour(iconColour);

    const float cx = bounds.getCentreX();
    const float cy = bounds.getCentreY();
    constexpr float stroke = 1.35f;

    // Frame representing the Musika window
    const juce::Rectangle<float> frame(cx - 5.0f, cy - 3.5f, 8.5f, 8.0f);
    juce::Path box;
    if (attachedState)
    {
        // Open top-right corner for pop-out arrow
        box.startNewSubPath(frame.getX() + 3.0f, frame.getY());
        box.lineTo(frame.getX(), frame.getY());
        box.lineTo(frame.getX(), frame.getBottom());
        box.lineTo(frame.getRight(), frame.getBottom());
        box.lineTo(frame.getRight(), frame.getY() + 3.5f);
        g.strokePath(box, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        // Diagonal pop-out arrow (up-right)
        juce::Path arrow;
        arrow.startNewSubPath(cx - 1.2f, cy + 1.0f);
        arrow.lineTo(cx + 5.0f, cy - 5.0f);
        arrow.startNewSubPath(cx + 1.2f, cy - 5.0f);
        arrow.lineTo(cx + 5.0f, cy - 5.0f);
        arrow.lineTo(cx + 5.0f, cy - 1.2f);
        g.strokePath(arrow, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }
    else
    {
        // Open top-right corner for dock-in arrow
        box.startNewSubPath(frame.getX() + 2.5f, frame.getY());
        box.lineTo(frame.getX(), frame.getY());
        box.lineTo(frame.getX(), frame.getBottom());
        box.lineTo(frame.getRight(), frame.getBottom());
        box.lineTo(frame.getRight(), frame.getY() + 3.0f);
        g.strokePath(box, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        // Diagonal dock-in arrow (down-left)
        juce::Path arrow;
        arrow.startNewSubPath(cx + 5.0f, cy - 5.0f);
        arrow.lineTo(cx - 1.0f, cy + 1.0f);
        arrow.startNewSubPath(cx - 1.0f, cy - 2.6f);
        arrow.lineTo(cx - 1.0f, cy + 1.0f);
        arrow.lineTo(cx + 2.6f, cy + 1.0f);
        g.strokePath(arrow, juce::PathStrokeType(stroke, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }
}

//==============================================================================
// PluginWindowFrame

PluginWindowFrame::PluginWindowFrame(const juce::String& title,
                                     PluginWindowHost* windowHost,
                                     const WorkspaceTheme* theme,
                                     int requiredButtons)
    : juce::DocumentWindow(title,
                           theme != nullptr ? theme->colours().background : workspace::palettes.front().background,
                           requiredButtons),
      host(windowHost)
{
    setUsingNativeTitleBar(false);
    setTitleBarHeight(WorkspaceTheme::pluginTitleBarHeight);
    setTitleBarButtonsRequired(requiredButtons, false);
    setDropShadowEnabled(true);

    if (theme != nullptr)
        setLookAndFeel(const_cast<WorkspaceTheme*>(theme));

    detachButton.onClick = [this] { toggleAttached(); };
    detachButton.setAttachedState(attached);
    // Call Component::addAndMakeVisible directly to avoid ResizableWindow's child-component assertion.
    juce::Component::addAndMakeVisible(&detachButton);

    if (host != nullptr)
        host->registerWindow(this);

    applyPlatformOwnership();
    resized();
}

PluginWindowFrame::~PluginWindowFrame()
{
    if (host != nullptr)
    {
        host->unregisterWindow(this);
        host = nullptr;
    }

    clearPlatformOwnership();
    clearContentComponent();
    setLookAndFeel(nullptr);
}

void PluginWindowFrame::setAttached(bool attach)
{
    if (!detachAllowed && !attach)
        return;

    if (attached == attach)
    {
        updateDetachButtonState();
        return;
    }

    const auto currentBounds = getBounds();
    if (attached)
    {
        if (!currentBounds.isEmpty())
            lastAttachedBounds = currentBounds;
    }
    else
    {
        if (!currentBounds.isEmpty())
            lastDetachedBounds = currentBounds;
    }

    attached = attach;
    updateDetachButtonState();
    applyPlatformOwnership();

    if (attached)
    {
        if (!lastAttachedBounds.isEmpty())
            setBounds(lastAttachedBounds);
        clampToHostBounds();
    }
    else
    {
        if (!lastDetachedBounds.isEmpty())
            setBounds(lastDetachedBounds);
    }

    toFront(true);
    repaint();
}

void PluginWindowFrame::toggleAttached()
{
    if (!detachAllowed)
        return;
    setAttached(!attached);
}

void PluginWindowFrame::setDetachAllowed(bool allowed)
{
    if (detachAllowed == allowed)
        return;

    detachAllowed = allowed;
    detachButton.setVisible(detachAllowed);

    if (!detachAllowed && !attached)
        setAttached(true);

    resized();
    repaint();
}

void PluginWindowFrame::clampToHostBounds()
{
    if (clampingBounds || !attached || host == nullptr)
        return;

    if (isComponentMinimised(this))
        return;

    if (const auto* owner = host->owner(); owner != nullptr && (!owner->isVisible() || isComponentMinimised(owner)))
        return;

    const auto ws = host->workspaceScreenBounds();
    if (ws.isEmpty())
        return;

    const auto b = getBounds();
    const int minVisibleX = juce::jmin(ws.getWidth(), juce::jmin(juce::jmax(1, b.getWidth()), 80));
    const int titleH = juce::jmax(1, getTitleBarHeight());

    int x = b.getX();
    int y = b.getY();

    if (b.getWidth() <= ws.getWidth())
        x = juce::jlimit(ws.getX(), ws.getRight() - b.getWidth(), x);
    else
        x = juce::jlimit(ws.getX(), ws.getRight() - minVisibleX, x);

    if (b.getHeight() <= ws.getHeight())
        y = juce::jlimit(ws.getY(), ws.getBottom() - b.getHeight(), y);
    else
        y = juce::jlimit(ws.getY(), juce::jmax(ws.getY(), ws.getBottom() - titleH), y);

    if (x != b.getX() || y != b.getY())
    {
        const juce::ScopedValueSetter<bool> guard(clampingBounds, true);
        setTopLeftPosition(x, y);
    }
}

void PluginWindowFrame::placeAttachedInitial(int width, int height)
{
    const int w = juce::jmax(1, width);
    const int h = juce::jmax(1, height);

    if (host != nullptr && attached)
    {
        const auto pos = host->nextCascadePosition(w, h);
        const juce::ScopedValueSetter<bool> guard(clampingBounds, true);
        setBounds(pos.x, pos.y, w, h);
        lastAttachedBounds = getBounds();
    }
    else
    {
        centreWithSize(w, h);
        if (attached)
            lastAttachedBounds = getBounds();
        else
            lastDetachedBounds = getBounds();
    }

    if (attached && host != nullptr)
        clampToHostBounds();
}

void PluginWindowFrame::applyTheme(const WorkspaceTheme& theme)
{
    setLookAndFeel(const_cast<WorkspaceTheme*>(&theme));
    setBackgroundColour(theme.colours().background);
    onThemeChanged(theme);
    repaint();
    if (auto* content = getContentComponent())
        content->repaint();
}

void PluginWindowFrame::resized()
{
    juce::DocumentWindow::resized();

    const auto titleBar = getTitleBarArea();
    if (titleBar.isEmpty() || !detachAllowed)
    {
        detachButton.setBounds(0, 0, 0, 0);
        return;
    }

    constexpr int detachWidth = 30;
    int leftMostButtonX = titleBar.getRight();

    for (auto* btn : { getMinimiseButton(), getMaximiseButton(), getCloseButton() })
        if (btn != nullptr && btn->isVisible())
            leftMostButtonX = juce::jmin(leftMostButtonX, btn->getX());

    const int x = juce::jmax(titleBar.getX(), leftMostButtonX - detachWidth);
    detachButton.setBounds(x, titleBar.getY(), detachWidth, titleBar.getHeight());
    detachButton.toFront(false);

    if (attached && host != nullptr)
        clampToHostBounds();
}

void PluginWindowFrame::moved()
{
    juce::ResizableWindow::moved();

    if (attached && host != nullptr)
        clampToHostBounds();
}

void PluginWindowFrame::visibilityChanged()
{
    juce::Component::visibilityChanged();
    if (isVisible())
        applyPlatformOwnership();
}

void PluginWindowFrame::parentHierarchyChanged()
{
    juce::DocumentWindow::parentHierarchyChanged();
    applyPlatformOwnership();
}

void PluginWindowFrame::activeWindowStatusChanged()
{
    juce::DocumentWindow::activeWindowStatusChanged();
    repaint();
}

void PluginWindowFrame::paintOverChildren(juce::Graphics& g)
{
    const auto& pal = workspace::colours(*this);
    const auto borderColour = isActiveWindow() ? pal.accent.withAlpha(0.55f) : pal.line;
    g.setColour(borderColour);
    g.drawRect(getLocalBounds(), 1);
}

void PluginWindowFrame::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (detachAllowed && getTitleBarArea().contains(e.x, e.y))
    {
        const auto pt = e.getPosition();
        for (auto* btn : { static_cast<juce::Button*>(&detachButton),
                           getMinimiseButton(),
                           getMaximiseButton(),
                           getCloseButton() })
        {
            if (btn != nullptr && btn->isVisible() && btn->getBounds().contains(pt))
                return;
        }

        toggleAttached();
        return;
    }

    juce::DocumentWindow::mouseDoubleClick(e);
}

void PluginWindowFrame::shiftWithHost(int dx, int dy)
{
    if (!attached || (dx == 0 && dy == 0))
        return;

    {
        const juce::ScopedValueSetter<bool> guard(clampingBounds, true);
        setTopLeftPosition(getX() + dx, getY() + dy);
    }

    clampToHostBounds();
}

void PluginWindowFrame::applyPlatformOwnership()
{
   #if JUCE_WINDOWS
    auto* peer = getPeer();
    if (peer == nullptr)
        return;

    auto* hwnd = static_cast<HWND>(peer->getNativeHandle());
    if (hwnd == nullptr)
        return;

    HWND ownerHwnd = nullptr;
    if (attached && host != nullptr && host->owner() != nullptr)
    {
        if (auto* ownerPeer = host->owner()->getPeer())
            ownerHwnd = static_cast<HWND>(ownerPeer->getNativeHandle());
    }

    const LONG_PTR currentOwner = GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT);
    const LONG_PTR targetOwner = reinterpret_cast<LONG_PTR>(ownerHwnd);
    if (currentOwner != targetOwner)
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, targetOwner);

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    LONG_PTR newExStyle = exStyle;
    if (ownerHwnd != nullptr)
        newExStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    else
        newExStyle |= static_cast<LONG_PTR>(WS_EX_APPWINDOW);

    if (newExStyle != exStyle)
    {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, newExStyle);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
   #endif
}

void PluginWindowFrame::clearPlatformOwnership()
{
   #if JUCE_WINDOWS
    auto* peer = getPeer();
    if (peer == nullptr)
        return;

    auto* hwnd = static_cast<HWND>(peer->getNativeHandle());
    if (hwnd == nullptr)
        return;

    if (GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT) != 0)
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, 0);

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR newExStyle = exStyle | static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    if (newExStyle != exStyle)
    {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, newExStyle);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
   #endif
}

void PluginWindowFrame::updateDetachButtonState()
{
    detachButton.setAttachedState(attached);
}

//==============================================================================
// ExternalPluginWindow

ExternalPluginWindow::ExternalPluginWindow(juce::AudioPluginInstance& pluginInstance,
                                           PluginWindowHost* windowHost,
                                           const WorkspaceTheme* theme)
    : PluginWindowFrame(pluginInstance.getName(),
                        windowHost,
                        theme,
                        juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton),
      plugin(pluginInstance)
{
    if (auto* editor = pluginInstance.createEditorIfNeeded())
    {
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
    }
    else
    {
        setContentOwned(new juce::GenericAudioProcessorEditor(pluginInstance), true);
        setResizable(true, false);
    }

    placeAttachedInitial(getWidth(), getHeight());
    setVisible(true);
}

ExternalPluginWindow::~ExternalPluginWindow()
{
    clearContentComponent();
}

void ExternalPluginWindow::closeButtonPressed()
{
    setVisible(false);
}

void ExternalPluginWindow::childBoundsChanged(juce::Component* child)
{
    PluginWindowFrame::childBoundsChanged(child);

    if (syncingChildBounds || child == nullptr || child != getContentComponent()
        || child->getWidth() <= 0 || child->getHeight() <= 0)
        return;

    const juce::ScopedValueSetter<bool> guard(syncingChildBounds, true);
    setContentComponentSize(child->getWidth(), child->getHeight());
    clampToHostBounds();
}

} // namespace musika::ui
