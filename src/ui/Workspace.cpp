// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "Workspace.h"
#include "WorkspaceTheme.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace musika::ui
{
bool Workspace::isInterestedInDragSource(const SourceDetails& drag)
{
    return onAddInstrument && drag.description.toString().startsWith("musika-instrument:");
}

void Workspace::itemDropped(const SourceDetails& drag)
{
    if (isInterestedInDragSource(drag))
        onAddInstrument(drag.description.toString().fromFirstOccurrenceOf("musika-instrument:", false, false));
}

namespace
{
constexpr int titleHeight = 28;
constexpr int dividerSize = 6;
constexpr int minimumWidth = 112;
constexpr int minimumHeight = 64;

bool across(Workspace::Edge edge)
{
    return edge == Workspace::Edge::left || edge == Workspace::Edge::right;
}

bool firstSide(Workspace::Edge edge)
{
    return edge == Workspace::Edge::left || edge == Workspace::Edge::top;
}

int splitPosition(int length, double ratio, int first, int second)
{
    if (first + second > length)
        return length * first / std::max(1, first + second);
    return std::clamp(juce::roundToInt(length * ratio), first, length - second);
}
}

struct Workspace::DockNode
{
    explicit DockNode(Pane editor) : pane(editor) {}
    DockNode(bool across, double fraction, std::unique_ptr<DockNode> a, std::unique_ptr<DockNode> b)
        : horizontal(across), ratio(fraction), first(std::move(a)), second(std::move(b)) {}

    static std::unique_ptr<DockNode>* find(std::unique_ptr<DockNode>& node, Pane editor)
    {
        if (!node)
            return nullptr;
        if (node->pane == editor)
            return &node;
        if (auto* slot = find(node->first, editor))
            return slot;
        return find(node->second, editor);
    }

    static bool remove(std::unique_ptr<DockNode>& node, Pane editor)
    {
        if (!node)
            return false;
        if (node->pane == editor)
        {
            node.reset();
            return true;
        }
        if (remove(node->first, editor) || remove(node->second, editor))
        {
            if (!node->first || !node->second)
            {
                auto remaining = std::move(node->first ? node->first : node->second);
                node = std::move(remaining);
            }
            return true;
        }
        return false;
    }

    bool contains(Pane editor) const
    {
        return pane == editor || (first && (first->contains(editor) || second->contains(editor)));
    }

    std::optional<Pane> pane;
    bool horizontal {};
    double ratio { 0.5 };
    std::unique_ptr<DockNode> first, second;
};

struct Workspace::PaneFrame : juce::Component
{
    struct Grip : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            const auto& colour = workspace::colours(*this).muted;
            g.setColour(colour);
            for (const float inset : { 4.0f, 8.0f, 12.0f })
                g.drawLine(getWidth() - inset, getHeight() - 2.0f, getWidth() - 2.0f, getHeight() - inset);
        }
    };

    PaneFrame(Workspace& host, Pane editor) : owner(host), pane(editor)
    {
        setTitle(name(pane));
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        body.setMouseCursor(juce::MouseCursor::NormalCursor);
        body.addMouseListener(this, true);
        addAndMakeVisible(body);
        grip.setMouseCursor(juce::MouseCursor::BottomRightCornerResizeCursor);
        grip.addMouseListener(this, false);
        addChildComponent(grip);
        title = name(pane);
        menu.setTitle(juce::String(name(pane)) + " pane options");
        menu.setTooltip("Maximise, dock, float, or close this pane");
        menu.onClick = [this] { owner.showPaneMenu(pane, menu); };
        menu.addMouseListener(this, false);
        addAndMakeVisible(menu);
        close.setTitle("Close " + juce::String(name(pane)) + " pane");
        close.setTooltip(close.getTitle());
        close.onClick = [this] { owner.close(pane); };
        addAndMakeVisible(close);
    }

    void resized() override
    {
        auto space = getLocalBounds().reduced(1);
        auto heading = space.removeFromTop(titleHeight);
        close.setBounds(heading.removeFromRight(27).reduced(2, 3));
        menu.setBounds(heading.removeFromRight(29).reduced(2, 3));
        const bool floating = !owner.isDocked(pane) && !owner.isMaximised();
        grip.setVisible(floating);
        if (floating)
        {
            auto bottom = space.removeFromBottom(5);
            grip.setBounds(bottom.withTop(bottom.getBottom() - 15).removeFromRight(15));
        }
        body.setBounds(space.reduced(3, 2));
        layoutBody();
    }

    void layoutBody()
    {
        if (layout)
            layout(body.getLocalBounds());
    }

    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        const bool focused = owner.active() == pane;
        const auto bounds = getLocalBounds();
        g.setColour(palette.canvas);
        g.fillRoundedRectangle(bounds.toFloat(), 6.0f);
        auto heading = bounds.reduced(1).withHeight(titleHeight);
        g.setColour(focused ? palette.raised : palette.panel);
        g.fillRoundedRectangle(heading.toFloat(), 4.0f);
        if (focused)
        {
            g.setColour(palette.accent);
            g.fillRect(heading.getX() + 4, heading.getY() + 7, 2, heading.getHeight() - 14);
        }
        g.setColour(focused ? palette.text : palette.muted);
        g.setFont(workspace::font(13.0f, juce::Font::bold));
        g.drawText(title, heading.withTrimmedLeft(12).withTrimmedRight(58), juce::Justification::centredLeft, true);
        g.setColour(focused ? palette.accent.withAlpha(0.6f) : palette.line);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 6.0f, 1.0f);
    }

    void focusOfChildComponentChanged(FocusChangeType) override
    {
        if (hasKeyboardFocus(true) && isShowing())
            owner.activate(pane);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.activate(pane);
        const bool fromGrip = e.eventComponent == &grip;
        if (owner.isMaximised() || !e.mods.isLeftButtonDown() || (!fromGrip && (e.eventComponent != this || e.y > titleHeight)))
            return;
        moving = true;
        resizing = fromGrip;
        moved = false;
        start = getBounds();
        pointerStart = e.getEventRelativeTo(&owner).getPosition();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!moving || !e.mouseWasDraggedSinceMouseDown())
            return;
        moved = true;
        const auto pointer = e.getEventRelativeTo(&owner).getPosition();
        owner.dragPane(pane, start, pointer - pointerStart, pointer, resizing);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (moving && moved)
            owner.endDrag(pane, resizing);
        moving = false;
    }

    Workspace& owner;
    Pane pane;
    juce::Component body;
    juce::TextButton menu { "..." }, close { juce::String::fromUTF8("\xc3\x97") };
    Grip grip;
    juce::String title;
    std::function<void(Bounds)> layout;
    Bounds start;
    juce::Point<int> pointerStart;
    bool moving {}, resizing {}, moved {};
};

struct Workspace::Divider : juce::Component
{
    explicit Divider(Workspace& host) : owner(host) {}
    void paint(juce::Graphics& g) override
    {
        const auto& palette = workspace::colours(*this);
        g.fillAll(isMouseOverOrDragging() ? palette.accent.withAlpha(0.5f) : palette.line);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        const auto position = e.getEventRelativeTo(&owner).getPosition();
        if (node)
            owner.changeSplit(*this, node->horizontal ? position.x : position.y);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown())
            owner.notifyLayout();
    }

    Workspace& owner;
    DockNode* node {};
    Bounds splitBounds;
};

const char* Workspace::name(Pane pane)
{
    constexpr std::array names { "Channel Rack", "Piano Roll", "Playlist", "Mixer" };
    return names[index(pane)];
}

Workspace::Workspace()
{
    for (const auto pane : panes)
    {
        auto& frame = frames[index(pane)];
        frame = std::make_unique<PaneFrame>(*this, pane);
        addChildComponent(*frame);
    }
    for (auto& divider : dividers)
    {
        divider = std::make_unique<Divider>(*this);
        addChildComponent(*divider);
    }
    reset();
}

Workspace::~Workspace() = default;

juce::Component& Workspace::content(Pane pane) { return frames[index(pane)]->body; }

void Workspace::setContentLayout(Pane pane, std::function<void(Bounds)> layout)
{
    frames[index(pane)]->layout = std::move(layout);
}

void Workspace::setCaption(Pane pane, const juce::String& caption)
{
    auto& frame = *frames[index(pane)];
    if (frame.title != caption)
    {
        frame.title = caption;
        frame.repaint();
    }
}

bool Workspace::isOpen(Pane pane) const { return states[index(pane)].open; }
bool Workspace::isDocked(Pane pane) const { return root && root->contains(pane); }
Workspace::Bounds Workspace::paneBounds(Pane pane) const { return frames[index(pane)]->getBounds(); }

void Workspace::reset(bool showMixer)
{
    maximised = false;
    states = {};
    states[index(Pane::playlist)].open = true;
    states[index(Pane::mixer)].open = showMixer;
    root = std::make_unique<DockNode>(false, 0.64, std::make_unique<DockNode>(Pane::playlist),
                                      std::make_unique<DockNode>(Pane::mixer));
    stacking = panes;
    activePane = Pane::playlist;
    target.reset();
    notifyLayout();
}

void Workspace::show(Pane pane)
{
    const bool wasClosed = !isOpen(pane);
    states[index(pane)].open = true;
    activate(pane);
    if (wasClosed)
        notifyLayout();
    else if (maximised)
        resized();
}

void Workspace::activate(Pane pane)
{
    if (!isOpen(pane) || activePane == pane)
        return;
    const auto it = std::find(stacking.begin(), stacking.end(), pane);
    std::rotate(it, it + 1, stacking.end());
    activePane = pane;
    frames[index(pane)]->toFront(false);
    for (const auto& frame : frames)
        frame->repaint();
    if (onFocusChanged)
        onFocusChanged();
}

void Workspace::selectFallback()
{
    if (activePane && isOpen(*activePane))
        return;
    activePane.reset();
    const auto found = std::find_if(stacking.rbegin(), stacking.rend(), [this](Pane pane) { return isOpen(pane); });
    if (found != stacking.rend())
        activePane = *found;
}

void Workspace::close(Pane pane)
{
    if (activePane == pane)
        maximised = false;
    states[index(pane)].open = false;
    selectFallback();
    notifyLayout();
}

void Workspace::floatPane(Pane pane)
{
    if (maximised)
    {
        maximised = false;
        resized();
    }
    auto& state = states[index(pane)];
    if (state.floating.isEmpty() && isOpen(pane) && isDocked(pane))
        state.floating = paneBounds(pane);
    DockNode::remove(root, pane);
    state.open = true;
    activate(pane);
    notifyLayout();
}

void Workspace::dock(Pane pane, Edge edge, std::optional<Pane> beside)
{
    if (beside == pane)
        return;
    if (maximised)
    {
        maximised = false;
        resized();
    }
    auto& state = states[index(pane)];
    if (isOpen(pane) && !isDocked(pane))
        state.floating = paneBounds(pane);
    DockNode::remove(root, pane);
    auto leaf = std::make_unique<DockNode>(pane);
    auto* slot = beside ? DockNode::find(root, *beside) : nullptr;
    if (!slot)
        slot = &root;
    if (!*slot)
        *slot = std::move(leaf);
    else
    {
        auto previous = std::move(*slot);
        if (firstSide(edge))
            *slot = std::make_unique<DockNode>(across(edge), beside ? 0.5 : 0.34, std::move(leaf), std::move(previous));
        else
            *slot = std::make_unique<DockNode>(across(edge), beside ? 0.5 : 0.66, std::move(previous), std::move(leaf));
    }
    state.open = true;
    activate(pane);
    notifyLayout();
}

void Workspace::toggleMaximise()
{
    if (activePane)
    {
        maximised = !maximised;
        target.reset();
        notifyLayout();
    }
}

void Workspace::notifyLayout()
{
    resized();
    if (onLayoutChanged)
        onLayoutChanged();
}

Workspace::Bounds Workspace::fitFloating(Bounds bounds) const
{
    const int width = std::min(getWidth(), std::max(minimumWidth, bounds.getWidth()));
    const int height = std::min(getHeight(), std::max(minimumHeight, bounds.getHeight()));
    return { std::clamp(bounds.getX(), 0, getWidth() - width), std::clamp(bounds.getY(), 0, getHeight() - height),
             width, height };
}

Workspace::Bounds Workspace::defaultFloating(Pane pane) const
{
    const int width = std::clamp(getWidth() * 2 / 3, 420, 740);
    const int height = pane == Pane::rack ? 290 : std::clamp(getHeight() * 2 / 3, 260, 520);
    return fitFloating({ pane == Pane::piano ? getWidth() - width - 12 : 12, pane == Pane::rack ? 12 : 45,
                         width, height });
}

juce::Point<int> Workspace::minimum(const DockNode* node) const
{
    if (!node)
        return {};
    if (node->pane)
        return isOpen(*node->pane) ? juce::Point { minimumWidth, minimumHeight } : juce::Point<int>();
    const auto first = minimum(node->first.get());
    const auto second = minimum(node->second.get());
    if (first.isOrigin() || second.isOrigin())
        return first + second;
    if (node->horizontal)
        return { first.x + dividerSize + second.x, std::max(first.y, second.y) };
    return { std::max(first.x, second.x), first.y + dividerSize + second.y };
}

void Workspace::arrange(DockNode* node, Bounds area, std::size_t& nextDivider)
{
    if (!node)
        return;
    if (node->pane)
    {
        if (isOpen(*node->pane))
            frames[index(*node->pane)]->setBounds(area);
        return;
    }

    const auto a = minimum(node->first.get());
    const auto b = minimum(node->second.get());
    if (a.isOrigin() || b.isOrigin())
    {
        arrange(a.isOrigin() ? node->second.get() : node->first.get(), area, nextDivider);
        return;
    }

    auto& divider = *dividers[nextDivider++];
    divider.node = node;
    divider.splitBounds = area;
    divider.setMouseCursor(node->horizontal ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
    const int length = node->horizontal ? area.getWidth() : area.getHeight();
    const int space = std::max(0, length - dividerSize);
    const int split = splitPosition(space, node->ratio, node->horizontal ? a.x : a.y, node->horizontal ? b.x : b.y);
    const auto first = node->horizontal ? area.removeFromLeft(split) : area.removeFromTop(split);
    divider.setBounds(node->horizontal ? area.removeFromLeft(dividerSize) : area.removeFromTop(dividerSize));
    divider.setVisible(true);
    arrange(node->first.get(), first, nextDivider);
    arrange(node->second.get(), area, nextDivider);
}

void Workspace::resized()
{
    std::size_t nextDivider = 0;
    if (!maximised)
        arrange(root.get(), getLocalBounds(), nextDivider);
    for (std::size_t i = nextDivider; i < dividers.size(); ++i)
    {
        dividers[i]->setVisible(false);
        dividers[i]->node = nullptr;
    }
    for (const auto pane : stacking)
    {
        auto& frame = *frames[index(pane)];
        const auto& state = states[index(pane)];
        const bool visible = state.open && (!maximised || activePane == pane);
        frame.setVisible(visible);
        if (!visible)
            continue;
        if (maximised)
            frame.setBounds(getLocalBounds());
        else if (!isDocked(pane))
            frame.setBounds(state.floating.isEmpty() ? defaultFloating(pane) : fitFloating(state.floating));
        frame.resized();
        if (isDocked(pane))
            frame.toFront(false);
    }
    for (auto& divider : dividers)
        if (divider->isVisible())
            divider->toFront(false);
    for (const auto pane : stacking)
        if (frames[index(pane)]->isVisible() && !isDocked(pane))
            frames[index(pane)]->toFront(false);
    if (activePane)
        frames[index(*activePane)]->toFront(false);
    repaint();
}

void Workspace::changeSplit(Divider& divider, int position)
{
    auto& split = *divider.node;
    const auto area = divider.splitBounds;
    const int start = split.horizontal ? area.getX() : area.getY();
    const int size = (split.horizontal ? area.getWidth() : area.getHeight()) - dividerSize;
    if (size <= 0)
        return;
    const auto a = minimum(split.first.get());
    const auto b = minimum(split.second.get());
    const int first = split.horizontal ? a.x : a.y;
    const int second = split.horizontal ? b.x : b.y;
    if (first + second <= size)
    {
        split.ratio = static_cast<double>(std::clamp(position - start - dividerSize / 2, first, size - second)) / size;
        resized();
    }
}

void Workspace::showPaneMenu(Pane pane, juce::Component& anchor)
{
    activate(pane);
    juce::PopupMenu menu;
    menu.addItem(7, maximised ? "Restore" : "Maximise");
    menu.addItem(1, "Float", !maximised && isDocked(pane));
    menu.addItem(2, "Dock left", !maximised);
    menu.addItem(3, "Dock right", !maximised);
    menu.addItem(4, "Dock top", !maximised);
    menu.addItem(5, "Dock bottom", !maximised);
    menu.addSeparator();
    menu.addItem(6, "Close");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), [safe = SafePointer(this), pane](int choice)
    {
        if (!safe || !safe->isOpen(pane))
            return;
        constexpr std::array edges { Edge::left, Edge::right, Edge::top, Edge::bottom };
        if (choice == 1)
            safe->floatPane(pane);
        else if (choice >= 2 && choice <= 5)
            safe->dock(pane, edges[static_cast<std::size_t>(choice - 2)]);
        else if (choice == 6)
            safe->close(pane);
        else if (choice == 7)
        {
            safe->activate(pane);
            safe->toggleMaximise();
        }
    });
}

void Workspace::dragPane(Pane pane, Bounds start, juce::Point<int> delta, juce::Point<int> pointer, bool resize)
{
    if (!resize)
        DockNode::remove(root, pane);
    auto bounds = start.translated(delta.x, delta.y);
    if (resize)
        bounds = { start.getX(), start.getY(), std::clamp(start.getWidth() + delta.x, 0, std::max(0, getWidth() - start.getX())),
                   std::clamp(start.getHeight() + delta.y, 0, std::max(0, getHeight() - start.getY())) };
    states[index(pane)].floating = fitFloating(bounds);
    resized();
    target = resize ? std::nullopt : targetAt(pointer);
    repaint();
}

void Workspace::endDrag(Pane pane, bool resize)
{
    const auto drop = std::exchange(target, std::nullopt);
    if (!resize && drop)
        dock(pane, drop->edge, drop->beside);
    else
        notifyLayout();
}

std::optional<Workspace::Target> Workspace::targetAt(juce::Point<int> pointer) const
{
    const auto bounds = getLocalBounds();
    if (!bounds.contains(pointer))
        return {};

    const auto edgeOf = [pointer](Bounds area, int threshold) -> std::optional<Edge>
    {
        const std::array distances { pointer.x - area.getX(), area.getRight() - pointer.x - 1,
                                    pointer.y - area.getY(), area.getBottom() - pointer.y - 1 };
        const auto nearest = std::min_element(distances.begin(), distances.end());
        if (*nearest >= threshold)
            return {};
        return static_cast<Edge>(nearest - distances.begin());
    };
    const auto preview = [](Bounds area, Edge edge, double fraction)
    {
        const int length = across(edge) ? area.getWidth() : area.getHeight();
        const int size = juce::roundToInt(length * fraction);
        switch (edge)
        {
            case Edge::left:   return area.removeFromLeft(size);
            case Edge::right:  return area.removeFromRight(size);
            case Edge::top:    return area.removeFromTop(size);
            case Edge::bottom: return area.removeFromBottom(size);
        }
        return area;
    };

    if (minimum(root.get()).isOrigin())
    {
        if (edgeOf(bounds, 24))
            return Target { Edge::left, {}, bounds };
        return {};
    }
    if (const auto edge = edgeOf(bounds, 16))
        return Target { *edge, {}, preview(bounds, *edge, 0.34) };
    for (const auto pane : panes)
    {
        if (!isOpen(pane) || !isDocked(pane))
            continue;
        const auto area = paneBounds(pane);
        if (area.contains(pointer))
            if (const auto edge = edgeOf(area, std::clamp(std::min(area.getWidth(), area.getHeight()) / 4, 16, 48)))
                return Target { *edge, pane, preview(area, *edge, 0.5) };
    }
    return {};
}

void Workspace::paintOverChildren(juce::Graphics& g)
{
    if (target)
    {
        const auto& accent = workspace::colours(*this).accent;
        const auto bounds = target->preview.toFloat().reduced(2.0f);
        g.setColour(accent.withAlpha(0.24f));
        g.fillRoundedRectangle(bounds, 6.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(bounds, 6.0f, 2.0f);
    }
}

std::unique_ptr<juce::XmlElement> Workspace::save() const
{
    auto xml = std::make_unique<juce::XmlElement>("layout");
    xml->setAttribute("version", 1);
    xml->setAttribute("active", activePane ? static_cast<int>(*activePane) : -1);
    for (const auto pane : stacking)
    {
        auto* element = xml->createNewChildElement("pane");
        const auto& state = states[index(pane)];
        element->setAttribute("id", static_cast<int>(pane));
        element->setAttribute("open", state.open);
        if (!state.floating.isEmpty())
            element->setAttribute("floating", state.floating.toString());
    }
    const auto saveNode = [](auto&& self, juce::XmlElement& parent, const DockNode& node) -> void
    {
        if (node.pane)
            parent.createNewChildElement("dock")->setAttribute("id", static_cast<int>(*node.pane));
        else
        {
            auto* split = parent.createNewChildElement("split");
            split->setAttribute("horizontal", node.horizontal);
            split->setAttribute("ratio", node.ratio);
            self(self, *split, *node.first);
            self(self, *split, *node.second);
        }
    };
    if (root)
        saveNode(saveNode, *xml, *root);
    return xml;
}

bool Workspace::restore(const juce::XmlElement& xml)
{
    if (!xml.hasTagName("layout") || xml.getIntAttribute("version") != 1)
        return false;
    auto nextStacking = panes;
    decltype(states) nextStates {};
    std::array<bool, panes.size()> seen {};
    std::size_t count = 0;
    const juce::XmlElement* dockTree = nullptr;
    for (const auto* child : xml.getChildIterator())
    {
        if (!child->hasTagName("pane"))
        {
            if (dockTree)
                return false;
            dockTree = child;
            continue;
        }
        const int id = child->getIntAttribute("id", -1);
        if (!juce::isPositiveAndBelow(id, static_cast<int>(panes.size())) || seen[static_cast<std::size_t>(id)])
            return false;
        const auto pane = static_cast<Pane>(id);
        seen[index(pane)] = true;
        nextStacking[count++] = pane;
        const auto bounds = Bounds::fromString(child->getStringAttribute("floating"));
        if (child->hasAttribute("floating") && (bounds.isEmpty() || bounds.getWidth() > 8192 || bounds.getHeight() > 8192))
            return false;
        nextStates[index(pane)] = { child->getBoolAttribute("open"), bounds };
    }
    if (count != panes.size())
        return false;

    seen.fill(false);
    const auto loadNode = [&seen](auto&& self, const juce::XmlElement& element, int depth) -> std::unique_ptr<DockNode>
    {
        if (depth >= static_cast<int>(panes.size()))
            return {};
        if (element.hasTagName("dock") && element.getNumChildElements() == 0)
        {
            const int id = element.getIntAttribute("id", -1);
            if (!juce::isPositiveAndBelow(id, static_cast<int>(panes.size())) || seen[static_cast<std::size_t>(id)])
                return {};
            seen[static_cast<std::size_t>(id)] = true;
            return std::make_unique<DockNode>(static_cast<Pane>(id));
        }
        const double ratio = element.getDoubleAttribute("ratio");
        if (!element.hasTagName("split") || element.getNumChildElements() != 2 || !(ratio > 0.0 && ratio < 1.0))
            return {};
        auto first = self(self, *element.getChildElement(0), depth + 1);
        auto second = self(self, *element.getChildElement(1), depth + 1);
        if (!first || !second)
            return {};
        return std::make_unique<DockNode>(element.getBoolAttribute("horizontal"), ratio, std::move(first), std::move(second));
    };
    auto nextRoot = dockTree ? loadNode(loadNode, *dockTree, 0) : nullptr;
    if (dockTree && !nextRoot)
        return false;

    states = nextStates;
    maximised = false;
    root = std::move(nextRoot);
    stacking = nextStacking;
    const int active = xml.getIntAttribute("active", -1);
    activePane = juce::isPositiveAndBelow(active, static_cast<int>(panes.size()))
        ? std::optional(static_cast<Pane>(active)) : std::nullopt;
    selectFallback();
    resized();
    return true;
}
}
