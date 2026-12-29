// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "HubView.h"

namespace musika::installer::ui
{

HubView::HubView(WizardHost host)
    : host_(std::move(host))
{
    setWantsKeyboardFocus(true);

    cards_ = {{
        { SetupMode::install,   "Install Musika",      "Fresh installation with built-in synths, VST3 host & optional demo projects.", "FRESH SETUP", Theme::cyan,  {} },
        { SetupMode::update,    "Update Musika",       "Download & verify the latest GitHub release while keeping projects untouched.", "GITHUB SYNC", Theme::lime,  {} },
        { SetupMode::repair,    "Repair Installation", "Verify SHA-256 checksums, restore core files, associations & plugin caches.", "INTEGRITY",   Theme::amber, {} },
        { SetupMode::uninstall, "Uninstall Musika",    "Safely remove program files. Your projects, audio & presets stay protected.", "SAFE REMOVE", Theme::coral, {} }
    }};

    checkUpdatesBtn_.onClick = [this]
    {
        if (host_.onCheckForUpdates)
            host_.onCheckForUpdates();
    };
    addAndMakeVisible(checkUpdatesBtn_);
}

void HubView::refreshFromHost()
{
    const bool checking = host_.isCheckingRelease && host_.isCheckingRelease();
    checkUpdatesBtn_.setEnabled(!checking);
    checkUpdatesBtn_.setButtonText(checking ? "Checking..." : "Check for updates");
    repaint();
}

void HubView::setAnimPhase(double phase)
{
    animPhase_ = phase;
    if (host_.isCheckingRelease && host_.isCheckingRelease())
        repaint();
}

SetupMode HubView::recommendedMode() const
{
    if (!host_.getInstalledState)
        return SetupMode::install;

    const auto& state = host_.getInstalledState();
    if (!state.installed)
        return SetupMode::install;

    if (host_.getLatestRelease)
    {
        if (const auto& rel = host_.getLatestRelease(); rel.has_value())
        {
            if (rel->version > state.parsedVersion())
                return SetupMode::update;
        }
    }
    return SetupMode::repair;
}

FooterState HubView::getFooterState() const
{
    FooterState f;
    f.showBack = false;
    f.showNext = true;
    const auto rec = recommendedMode();
    if (rec == SetupMode::install)
    {
        f.statusText = "Ready for a fresh installation of Musika v" + juce::String(kCurrentVersion);
        f.nextText = "Install Musika";
        f.nextVariant = StudioButton::Variant::primary;
    }
    else if (rec == SetupMode::update)
    {
        const auto ver = host_.getLatestRelease && host_.getLatestRelease().has_value()
                             ? host_.getLatestRelease()->version.toString()
                             : juce::String(kCurrentVersion);
        f.statusText = "Update available on GitHub: v" + ver;
        f.nextText = "Update to v" + ver;
        f.nextVariant = StudioButton::Variant::primary;
    }
    else
    {
        f.statusText = "Musika is installed and up to date. Select any maintenance action.";
        f.nextText = "Repair Installation";
        f.nextVariant = StudioButton::Variant::repair;
    }
    return f;
}

void HubView::onNext()
{
    if (host_.onSwitchMode)
        host_.onSwitchMode(recommendedMode());
}

void HubView::drawCardIcon(juce::Graphics& g, juce::Rectangle<float> r, SetupMode mode, juce::Colour col) const
{
    g.setColour(col.withAlpha(0.14f));
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(col.withAlpha(0.45f));
    g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);

    const auto c = r.getCentre();
    const float s = r.getWidth() * 0.24f;
    juce::Path p;

    if (mode == SetupMode::install)
    {
        // Download arrow into tray
        p.startNewSubPath(c.x, c.y - s);
        p.lineTo(c.x, c.y + s * 0.45f);
        p.startNewSubPath(c.x - s * 0.55f, c.y - s * 0.05f);
        p.lineTo(c.x, c.y + s * 0.5f);
        p.lineTo(c.x + s * 0.55f, c.y - s * 0.05f);
        p.startNewSubPath(c.x - s * 0.85f, c.y + s * 0.9f);
        p.lineTo(c.x + s * 0.85f, c.y + s * 0.9f);
    }
    else if (mode == SetupMode::update)
    {
        // Crisp clockwise refresh arc (0 = 12 o'clock) with tangent arrowhead at exact end tip
        const float rArc = s * 0.80f;
        const float startA = 1.62f; // ~3:05
        const float endA = 6.96f;   // ~1:15 (leaves clean ~54 deg gap)
        p.addCentredArc(c.x, c.y, rArc, rArc, 0.0f, startA, endA, true);

        const float tipX = c.x + rArc * std::sin(endA);
        const float tipY = c.y - rArc * std::cos(endA);
        const float tx = std::cos(endA);   // clockwise tangent
        const float ty = std::sin(endA);
        const float nx = -std::sin(endA);  // inward normal
        const float ny = std::cos(endA);
        const float headLen = s * 0.56f;
        const float headSpread = s * 0.36f;

        juce::Path arrow;
        arrow.startNewSubPath(tipX - tx * headLen + nx * headSpread, tipY - ty * headLen + ny * headSpread);
        arrow.lineTo(tipX, tipY);
        arrow.lineTo(tipX - tx * headLen - nx * headSpread, tipY - ty * headLen - ny * headSpread);
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(1.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath(arrow, juce::PathStrokeType(1.85f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        return;
    }
    else if (mode == SetupMode::repair)
    {
        // Shield with check
        p.startNewSubPath(c.x, c.y - s * 0.98f);
        p.lineTo(c.x + s * 0.85f, c.y - s * 0.56f);
        p.lineTo(c.x + s * 0.72f, c.y + s * 0.30f);
        p.quadraticTo(c.x + s * 0.38f, c.y + s * 0.82f, c.x, c.y + s * 1.0f);
        p.quadraticTo(c.x - s * 0.38f, c.y + s * 0.82f, c.x - s * 0.72f, c.y + s * 0.30f);
        p.lineTo(c.x - s * 0.85f, c.y - s * 0.56f);
        p.closeSubPath();
        g.setColour(col);
        g.strokePath(p, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        Theme::drawCheckIcon(g, r.reduced(r.getWidth() * 0.30f).translated(0.0f, 0.5f), col, 1.9f);
        return;
    }
    else
    {
        // Trash icon
        p.startNewSubPath(c.x - s * 0.82f, c.y - s * 0.55f);
        p.lineTo(c.x + s * 0.82f, c.y - s * 0.55f);
        p.startNewSubPath(c.x - s * 0.34f, c.y - s * 0.86f);
        p.lineTo(c.x + s * 0.34f, c.y - s * 0.86f);
        p.addRoundedRectangle(c.x - s * 0.62f, c.y - s * 0.50f, s * 1.24f, s * 1.42f, 2.0f);
    }

    g.setColour(col);
    g.strokePath(p, juce::PathStrokeType(1.85f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void HubView::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced(26.0f, 20.0f);

    // Header
    auto header = area.removeFromTop(64.0f);
    g.setFont(Theme::uiFont(22.0f, juce::Font::bold));
    g.setColour(Theme::textPrimary);
    g.drawText("Maintenance Hub", header.removeFromTop(30.0f), juce::Justification::centredLeft, false);

    g.setFont(Theme::uiFont(12.5f));
    g.setColour(Theme::textSecondary);
    g.drawText("Install, update, verify integrity, or safely uninstall Musika Studio on Windows x64.",
               header.removeFromTop(20.0f), juce::Justification::centredLeft, true);

    // GitHub status bar row
    auto statusRow = area.removeFromTop(34.0f);
    const bool checking = host_.isCheckingRelease && host_.isCheckingRelease();
    const auto err = host_.getReleaseError ? host_.getReleaseError() : juce::String();
    const auto relOpt = host_.getLatestRelease ? host_.getLatestRelease() : std::optional<ReleaseInfo>{};
    const auto state = host_.getInstalledState ? host_.getInstalledState() : InstalledState{};

    juce::String pillText;
    juce::Colour pillCol = Theme::textSecondary;
    juce::Colour pillBg = Theme::surface;

    if (checking)
    {
        pillText = "Checking github.com/T03TU/Musika...";
        pillCol = Theme::cyan;
        pillBg = Theme::cyanBg;
    }
    else if (err.isNotEmpty())
    {
        pillText = "GitHub: " + err;
        pillCol = Theme::amber;
        pillBg = Theme::amberBg;
    }
    else if (relOpt.has_value())
    {
        if (state.installed && relOpt->version > state.parsedVersion())
        {
            pillText = "Update available: v" + relOpt->version.toString() + " (installed v" + state.version + ")";
            pillCol = Theme::lime;
            pillBg = Theme::successBg;
        }
        else if (state.installed)
        {
            pillText = "Up to date on GitHub: v" + relOpt->version.toString();
            pillCol = Theme::cyan;
            pillBg = Theme::cyanBg;
        }
        else
        {
            pillText = "Latest GitHub release: v" + relOpt->version.toString();
            pillCol = Theme::cyan;
            pillBg = Theme::cyanBg;
        }
    }
    else
    {
        pillText = "Repository: github.com/T03TU/Musika";
    }

    const auto pillRect = statusRow.withTrimmedRight(156.0f).withHeight(28.0f).withCentre({ statusRow.withTrimmedRight(156.0f).getCentreX(), statusRow.getCentreY() });
    Theme::drawPill(g, pillRect, pillText, pillBg, pillCol.withAlpha(0.35f), pillCol, 11.0f, true, pillCol);

    if (checking)
        Theme::drawSpinner(g, juce::Rectangle<float>(16.0f, 16.0f).withCentre({ pillRect.getRight() - 16.0f, pillRect.getCentreY() }), animPhase_, Theme::cyan, 1.8f);

    // 2x2 action cards
    const auto rec = recommendedMode();
    for (int i = 0; i < 4; ++i)
    {
        const auto& card = cards_[static_cast<std::size_t>(i)];
        const bool isHover = (i == hoveredIndex_);
        const bool isRec = (card.mode == rec);
        const bool isFocus = hasKeyboardFocus(true) && (i == focusedIndex_);

        Theme::drawCard(g, card.bounds, isHover || isFocus, isRec, card.accent, 14.0f);

        if (isHover || isFocus)
        {
            juce::ColourGradient glow(card.accent.withAlpha(0.11f), card.bounds.getX(), card.bounds.getY(),
                                      juce::Colours::transparentBlack, card.bounds.getRight(), card.bounds.getBottom(), false);
            g.setGradientFill(glow);
            g.fillRoundedRectangle(card.bounds, 14.0f);
        }

        auto inner = card.bounds.reduced(18.0f, 16.0f);
        auto topRow = inner.removeFromTop(42.0f);
        drawCardIcon(g, topRow.removeFromLeft(40.0f).withHeight(40.0f), card.mode, card.accent);

        if (isRec)
        {
            const auto badge = topRow.removeFromRight(104.0f).withHeight(22.0f);
            Theme::drawPill(g, badge, "RECOMMENDED", card.accent.withAlpha(0.16f),
                            card.accent.withAlpha(0.55f), card.accent, 9.5f);
        }
        else
        {
            const auto badge = topRow.removeFromRight(88.0f).withHeight(22.0f);
            Theme::drawPill(g, badge, card.tag, Theme::elevated, Theme::borderSubtle, Theme::textMuted, 9.2f);
        }

        inner.removeFromTop(12.0f);
        g.setFont(Theme::uiFont(16.0f, juce::Font::bold));
        g.setColour(Theme::textPrimary);
        g.drawText(card.title, inner.removeFromTop(24.0f), juce::Justification::centredLeft, false);

        inner.removeFromTop(4.0f);
        g.setFont(Theme::uiFont(11.8f));
        g.setColour(Theme::textSecondary);
        g.drawFittedText(card.subtitle, inner.removeFromTop(38.0f).toNearestInt(),
                         juce::Justification::topLeft, 3, 0.96f);

        auto ctaRow = inner.removeFromBottom(20.0f);
        g.setFont(Theme::uiFont(11.8f, juce::Font::bold));
        g.setColour(isHover || isRec ? card.accent : Theme::textMuted);
        g.drawText(juce::String::fromUTF8("Open workflow \xe2\x86\x92"), ctaRow,
                   juce::Justification::centredLeft, false);
    }

    // Installed banner note at bottom
    auto footNote = area.removeFromBottom(22.0f);
    g.setFont(Theme::monoFont(10.5f));
    g.setColour(Theme::textMuted);
    if (state.installed)
    {
        const juce::String kind = state.isLegacyNsis ? " [legacy NSIS detected]" : "";
        g.drawText("Detected: v" + state.version + kind + " at " + state.installDir.getFullPathName(),
                   footNote, juce::Justification::centredLeft, true);
    }
    else
    {
        g.drawText("No existing Musika installation detected. Payload embedded: "
                   + juce::String(host_.hasEmbeddedPayload && host_.hasEmbeddedPayload() ? "Yes (offline ready)" : "Maintenance stub (online)"),
                   footNote, juce::Justification::centredLeft, true);
    }
}

void HubView::resized()
{
    auto area = getLocalBounds().reduced(26, 20);
    area.removeFromTop(64);
    auto statusRow = area.removeFromTop(34);
    checkUpdatesBtn_.setBounds(statusRow.removeFromRight(144).withSizeKeepingCentre(144, 28));

    area.removeFromTop(14);
    area.removeFromBottom(26);

    const int gap = 14;
    const int cardW = (area.getWidth() - gap) / 2;
    const int cardH = (area.getHeight() - gap) / 2;

    for (int i = 0; i < 4; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        cards_[static_cast<std::size_t>(i)].bounds = juce::Rectangle<float>(
            static_cast<float>(area.getX() + col * (cardW + gap)),
            static_cast<float>(area.getY() + row * (cardH + gap)),
            static_cast<float>(cardW),
            static_cast<float>(cardH));
    }
}

void HubView::mouseMove(const juce::MouseEvent& e)
{
    int found = -1;
    const auto pt = e.position;
    for (int i = 0; i < 4; ++i)
    {
        if (cards_[static_cast<std::size_t>(i)].bounds.contains(pt))
        {
            found = i;
            break;
        }
    }
    if (found != hoveredIndex_)
    {
        hoveredIndex_ = found;
        setMouseCursor(found >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void HubView::mouseExit(const juce::MouseEvent&)
{
    if (hoveredIndex_ != -1)
    {
        hoveredIndex_ = -1;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void HubView::mouseUp(const juce::MouseEvent& e)
{
    if (!e.mouseWasClicked())
        return;
    for (int i = 0; i < 4; ++i)
    {
        if (cards_[static_cast<std::size_t>(i)].bounds.contains(e.position))
        {
            if (host_.onSwitchMode)
                host_.onSwitchMode(cards_[static_cast<std::size_t>(i)].mode);
            return;
        }
    }
}

bool HubView::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::rightKey) { focusedIndex_ = (focusedIndex_ + 1) % 4; repaint(); return true; }
    if (key == juce::KeyPress::leftKey)  { focusedIndex_ = (focusedIndex_ + 3) % 4; repaint(); return true; }
    if (key == juce::KeyPress::downKey)  { focusedIndex_ = (focusedIndex_ + 2) % 4; repaint(); return true; }
    if (key == juce::KeyPress::upKey)    { focusedIndex_ = (focusedIndex_ + 2) % 4; repaint(); return true; }
    if (key == juce::KeyPress::returnKey)
    {
        if (host_.onSwitchMode)
            host_.onSwitchMode(cards_[static_cast<std::size_t>(focusedIndex_)].mode);
        return true;
    }
    return false;
}

} // namespace musika::installer::ui
