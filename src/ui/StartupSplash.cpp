// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "StartupSplash.h"
#include <algorithm>
#include <cmath>

#ifndef MUSIKA_VERSION
#define MUSIKA_VERSION "0.8.0"
#endif

namespace musika::ui
{
namespace
{
constexpr double twoPi = 6.28318530717958647692;

juce::Colour ensureReadableAccent(juce::Colour accent, bool isLight) noexcept
{
    const float brightness = accent.getPerceivedBrightness();
    if (isLight && brightness > 0.62f)
        return accent.interpolatedWith(juce::Colours::black, (brightness - 0.56f) / std::max(0.001f, brightness));
    if (!isLight && brightness < 0.42f)
        return accent.interpolatedWith(juce::Colours::white, (0.48f - brightness) / std::max(0.001f, 1.0f - brightness));
    return accent;
}

void drawVectorFallbackIcon(juce::Graphics& g, juce::Rectangle<float> bounds, const SplashColours& c)
{
    const float size = bounds.getWidth();
    const float corner = size * (112.0f / 512.0f);

    // Squircle dark/light base
    const auto base = bounds.reduced(size * 0.015f);
    juce::ColourGradient bgGrad(c.isLight ? c.cardCentre : c.cardEdge.brighter(0.07f),
                                base.getCentreX(), base.getCentreY() * 0.92f,
                                c.isLight ? c.cardEdge.darker(0.04f) : c.cardCorner,
                                base.getX(), base.getBottom(), true);
    g.setGradientFill(bgGrad);
    g.fillRoundedRectangle(base, corner);
    g.setColour(c.borderSubtle);
    g.drawRoundedRectangle(base, corner, std::max(1.0f, size * 0.009f));

    // Scale coordinate system from 512x512 reference
    const float sx = size / 512.0f;
    const auto pt = [&](float x, float y) -> juce::Point<float>
    {
        return { bounds.getX() + x * sx, bounds.getY() + y * sx };
    };

    // Outer glowing circular ring
    const float ringRadius = 164.0f * sx;
    const auto ringRect = juce::Rectangle<float>(ringRadius * 2.0f, ringRadius * 2.0f)
                              .withCentre(bounds.getCentre());
    juce::ColourGradient ringGrad(c.accentStart, pt(60.0f, 400.0f).x, pt(60.0f, 400.0f).y,
                                  c.accentEnd, pt(450.0f, 100.0f).x, pt(450.0f, 100.0f).y, false);
    ringGrad.addColour(0.50, c.accentMid);
    g.setGradientFill(ringGrad);
    g.drawEllipse(ringRect, 19.0f * sx);

    // Under-fold depth shadow path for "M" ribbon
    juce::Path foldPath;
    foldPath.startNewSubPath(pt(93.0f, 278.0f));
    foldPath.cubicTo(pt(118.0f, 320.0f), pt(152.0f, 304.0f), pt(174.0f, 248.0f));
    foldPath.cubicTo(pt(192.0f, 202.0f), pt(212.0f, 204.0f), pt(228.0f, 254.0f));
    foldPath.cubicTo(pt(242.0f, 300.0f), pt(250.0f, 316.0f), pt(256.0f, 316.0f));
    foldPath.cubicTo(pt(262.0f, 316.0f), pt(270.0f, 300.0f), pt(284.0f, 254.0f));
    foldPath.cubicTo(pt(300.0f, 204.0f), pt(320.0f, 202.0f), pt(338.0f, 248.0f));
    foldPath.cubicTo(pt(360.0f, 304.0f), pt(394.0f, 320.0f), pt(419.0f, 278.0f));
    g.setColour(c.accentMid.darker(c.isLight ? 0.35f : 0.65f).withAlpha(0.75f));
    g.strokePath(foldPath, juce::PathStrokeType(30.0f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Main front "M" waveform ribbon
    juce::Path ribbonPath;
    ribbonPath.startNewSubPath(pt(93.0f, 262.0f));
    ribbonPath.cubicTo(pt(116.0f, 302.0f), pt(148.0f, 296.0f), pt(172.0f, 232.0f));
    ribbonPath.cubicTo(pt(192.0f, 178.0f), pt(212.0f, 178.0f), pt(232.0f, 234.0f));
    ribbonPath.cubicTo(pt(244.0f, 268.0f), pt(250.0f, 288.0f), pt(256.0f, 288.0f));
    ribbonPath.cubicTo(pt(262.0f, 288.0f), pt(268.0f, 268.0f), pt(280.0f, 234.0f));
    ribbonPath.cubicTo(pt(300.0f, 178.0f), pt(320.0f, 178.0f), pt(340.0f, 232.0f));
    ribbonPath.cubicTo(pt(364.0f, 296.0f), pt(396.0f, 302.0f), pt(419.0f, 262.0f));
    g.setGradientFill(ringGrad);
    g.strokePath(ribbonPath, juce::PathStrokeType(25.0f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Subtle specular crest highlights
    juce::Path crestPath;
    crestPath.startNewSubPath(pt(176.0f, 222.0f));
    crestPath.cubicTo(pt(194.0f, 176.0f), pt(210.0f, 176.0f), pt(226.0f, 220.0f));
    crestPath.startNewSubPath(pt(286.0f, 220.0f));
    crestPath.cubicTo(pt(302.0f, 176.0f), pt(318.0f, 176.0f), pt(336.0f, 222.0f));
    g.setColour(juce::Colours::white.withAlpha(c.isLight ? 0.45f : 0.34f));
    g.strokePath(crestPath, juce::PathStrokeType(5.0f * sx, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawTrackedGradientText(juce::Graphics& g,
                             const juce::String& text,
                             juce::Rectangle<float> area,
                             const juce::Font& font,
                             float trackingEm,
                             juce::Colour startColour,
                             juce::Colour midColour,
                             juce::Colour endColour)
{
    if (text.isEmpty())
        return;

    const float letterSpacing = font.getHeight() * trackingEm;
    const int len = text.length();
    std::vector<float> advances(static_cast<std::size_t>(len), 0.0f);
    float totalWidth = 0.0f;

    juce::GlyphArrangement measure;
    for (int i = 0; i < len; ++i)
    {
        measure.clear();
        measure.addLineOfText(font, text.substring(i, i + 1), 0.0f, 0.0f);
        const float w = measure.getBoundingBox(0, -1, false).getWidth();
        const float step = std::max(w, font.getHeight() * 0.28f);
        advances[static_cast<std::size_t>(i)] = step;
        totalWidth += step + (i + 1 < len ? letterSpacing : 0.0f);
    }

    float x = area.getCentreX() - totalWidth * 0.5f;
    const float baselineY = area.getCentreY() + font.getAscent() * 0.38f;
    const float startX = x;
    const float endX = std::max(startX + 1.0f, startX + totalWidth);

    juce::ColourGradient grad(startColour, startX, area.getY(),
                              endColour, endX, area.getBottom(), false);
    grad.addColour(0.52, midColour);

    g.setFont(font);
    g.setGradientFill(grad);
    for (int i = 0; i < len; ++i)
    {
        const float step = advances[static_cast<std::size_t>(i)];
        g.drawSingleLineText(text.substring(i, i + 1),
                             static_cast<int>(std::round(x)),
                             static_cast<int>(std::round(baselineY)));
        x += step + letterSpacing;
    }
}

void drawTrackedText(juce::Graphics& g,
                     const juce::String& text,
                     juce::Rectangle<float> area,
                     const juce::Font& font,
                     float trackingEm,
                     juce::Colour colour)
{
    drawTrackedGradientText(g, text, area, font, trackingEm, colour, colour, colour);
}
} // namespace

SplashMilestone splashMilestoneFor(SplashStage stage) noexcept
{
    switch (stage)
    {
        case SplashStage::boot:              return { 0,   "Initializing 32-bit float audio engine..." };
        case SplashStage::audioEngine:       return { 14,  "Initializing 32-bit float audio engine..." };
        case SplashStage::workspaceSettings: return { 30,  "Loading workspace theme & preferences..." };
        case SplashStage::pluginCatalog:     return { 46,  "Loading VST3 plugin catalog..." };
        case SplashStage::sampleLibrary:     return { 66,  "Indexing sample library & browser..." };
        case SplashStage::workspaceUi:       return { 84,  "Preparing Channel Rack, Piano Roll & Mixer..." };
        case SplashStage::routingAndMidi:    return { 96,  "Configuring audio routing & MIDI devices..." };
        case SplashStage::openingProject:    return { 99,  "Opening project file..." };
        case SplashStage::ready:             return { 100, "Workspace ready." };
    }
    return { 0, "Initializing..." };
}

juce::String splashVersionBadgeText(const juce::String& versionString)
{
    const auto trimmed = versionString.trim();
    const auto version = trimmed.isNotEmpty() ? trimmed : juce::String(MUSIKA_VERSION);
    return (version.startsWithIgnoreCase("v") ? version : "v" + version)
         + juce::String::fromUTF8(" \xe2\x80\xa2 32-bit float DSP");
}

int clampSplashPercent(double value) noexcept
{
    if (!std::isfinite(value))
        return 0;
    return juce::jlimit(0, 100, static_cast<int>(std::round(value)));
}

SplashColours resolveSplashColours(const workspace::Palette& palette, float cornerRadius) noexcept
{
    SplashColours c;
    c.isLight = palette.background.getPerceivedBrightness() > 0.5f;

    const float safeRadius = std::isfinite(cornerRadius) ? cornerRadius : workspace::ThemeOverrides::defaultCornerRadius;
    c.cardRadius = juce::jlimit(6.0f, 22.0f, 10.0f + safeRadius);

    c.accentStart = ensureReadableAccent(palette.audio, c.isLight);
    c.accentMid   = ensureReadableAccent(palette.accent, c.isLight);
    c.accentEnd   = ensureReadableAccent(palette.signal, c.isLight);

    if (c.isLight)
    {
        c.cardCentre   = palette.raised.interpolatedWith(juce::Colours::white, 0.35f);
        c.cardEdge     = palette.panel.interpolatedWith(palette.background, 0.30f);
        c.cardCorner   = palette.canvas.interpolatedWith(palette.background, 0.55f);
        c.borderSubtle = palette.line.interpolatedWith(c.accentMid, 0.25f).withAlpha(0.75f);
        c.borderStrong = c.accentMid.withAlpha(0.38f);
        c.topEdgeStart = c.accentStart.withAlpha(0.45f);
        c.topEdgeEnd   = c.accentEnd.withAlpha(0.48f);

        c.wave1 = c.accentStart.withAlpha(0.11f);
        c.wave2 = c.accentMid.withAlpha(0.08f);
        c.wave3 = c.accentEnd.withAlpha(0.06f);

        c.haloInner = c.accentMid.withAlpha(0.18f);
        c.haloOuter = c.accentStart.withAlpha(0.08f);

        c.textPrimary = palette.text;
        c.textMuted   = palette.muted;
        c.textDim     = palette.muted.interpolatedWith(palette.panel, 0.28f);

        c.wordmarkStart = palette.text;
        c.wordmarkMid   = palette.text.interpolatedWith(c.accentMid, 0.52f);
        c.wordmarkEnd   = c.accentStart.darker(0.18f);

        c.badgeBg     = c.accentMid.withAlpha(0.09f);
        c.badgeBorder = c.accentMid.withAlpha(0.24f);
        c.led         = c.accentMid;
        c.ledGlow     = c.accentMid.withAlpha(0.35f);
        c.trackBg     = palette.text.withAlpha(0.08f);
        c.trackBorder = c.accentMid.withAlpha(0.16f);
        c.shadow      = juce::Colours::black.withAlpha(0.20f);
    }
    else
    {
        c.cardCentre   = palette.panel.interpolatedWith(palette.accent, 0.08f).brighter(0.09f);
        c.cardEdge     = palette.background.interpolatedWith(palette.panel, 0.35f).darker(0.28f);
        c.cardCorner   = palette.background.darker(0.58f);
        c.borderSubtle = palette.accent.withAlpha(0.18f).interpolatedWith(palette.line, 0.35f);
        c.borderStrong = palette.accent.withAlpha(0.34f);
        c.topEdgeStart = c.accentStart.withAlpha(0.45f);
        c.topEdgeEnd   = c.accentEnd.withAlpha(0.48f);

        c.wave1 = c.accentStart.withAlpha(0.16f);
        c.wave2 = c.accentMid.withAlpha(0.12f);
        c.wave3 = c.accentEnd.withAlpha(0.09f);

        c.haloInner = c.accentMid.withAlpha(0.30f);
        c.haloOuter = c.accentStart.withAlpha(0.14f);

        c.textPrimary = palette.text;
        c.textMuted   = palette.muted;
        c.textDim     = palette.muted.interpolatedWith(palette.panel, 0.36f);

        c.wordmarkStart = palette.text;
        c.wordmarkMid   = c.accentStart.interpolatedWith(palette.text, 0.45f);
        c.wordmarkEnd   = c.accentEnd.interpolatedWith(palette.text, 0.36f);

        c.badgeBg     = c.accentStart.withAlpha(0.08f);
        c.badgeBorder = c.accentMid.withAlpha(0.20f);
        c.led         = c.accentMid;
        c.ledGlow     = c.accentMid.withAlpha(0.55f);
        c.trackBg     = juce::Colours::white.withAlpha(0.07f);
        c.trackBorder = c.accentMid.withAlpha(0.14f);
        c.shadow      = juce::Colours::black.withAlpha(0.62f);
    }

    return c;
}

juce::Image recolourSplashIcon(const juce::Image& source, const workspace::Palette& palette)
{
    if (!source.isValid())
        return {};

    constexpr int iconSize = 224;
    const auto scaled = source.rescaled(iconSize, iconSize, juce::Graphics::highResamplingQuality);
    const bool isLight = palette.background.getPerceivedBrightness() > 0.5f;
    const auto sc = resolveSplashColours(palette);

    const auto baseDark = isLight ? palette.panel.interpolatedWith(palette.canvas, 0.45f)
                                  : palette.background.darker(0.55f);
    const auto baseMid  = isLight ? palette.raised
                                  : palette.panel.interpolatedWith(palette.background, 0.35f);
    const auto crest    = isLight ? sc.accentEnd.darker(0.10f)
                                  : sc.accentEnd.interpolatedWith(juce::Colours::white, 0.22f);

    // Build two directional theme gradients for smooth diagonal cyan->accent->signal feel
    juce::ColourGradient lumA(baseDark, 0.0f, 0.0f, crest, 1.0f, 0.0f, false);
    lumA.addColour(0.10, baseMid);
    lumA.addColour(0.45, sc.accentStart.interpolatedWith(baseMid, isLight ? 0.15f : 0.25f));
    lumA.addColour(0.82, sc.accentMid);

    juce::ColourGradient lumB(baseDark, 0.0f, 0.0f, crest, 1.0f, 0.0f, false);
    lumB.addColour(0.10, baseMid);
    lumB.addColour(0.48, sc.accentMid.interpolatedWith(baseMid, isLight ? 0.10f : 0.20f));
    lumB.addColour(0.84, sc.accentEnd);

    juce::Image output(juce::Image::ARGB, iconSize, iconSize, true);
    const juce::Image::BitmapData inData(scaled, juce::Image::BitmapData::readOnly);
    const juce::Image::BitmapData outData(output, juce::Image::BitmapData::writeOnly);

    const float invSize = 1.0f / static_cast<float>(iconSize - 1);
    for (int y = 0; y < iconSize; ++y)
    {
        for (int x = 0; x < iconSize; ++x)
        {
            const auto px = inData.getPixelColour(x, y);
            // assets/musika.png stores its luminous gradient strongly in green + blue channels
            const float lum = std::max(px.getFloatGreen(), px.getFloatRed() * 0.55f + px.getFloatBlue() * 0.45f);
            const float diag = juce::jlimit(0.0f, 1.0f, (static_cast<float>(x) * invSize) * 0.72f
                                                        + (1.0f - static_cast<float>(y) * invSize) * 0.28f);
            const auto colA = lumA.getColourAtPosition(lum);
            const auto colB = lumB.getColourAtPosition(lum);
            outData.setPixelColour(x, y, colA.interpolatedWith(colB, diag).withMultipliedAlpha(px.getFloatAlpha()));
        }
    }

    return output;
}

juce::File defaultWorkspaceXmlFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Musika")
        .getChildFile("workspace.xml");
}

StartupConfig loadStartupConfig(const juce::File& workspaceXmlFile)
{
    StartupConfig config;
    if (!workspaceXmlFile.existsAsFile())
        return config;

    const auto xml = juce::XmlDocument::parse(workspaceXmlFile);
    if (xml == nullptr || !xml->hasTagName("workspace"))
        return config;

    config.themePreset = juce::jlimit(0, workspace::presetCount - 1, xml->getIntAttribute("theme", 0));

    std::optional<juce::Colour> legacyAccent;
    if (xml->hasAttribute("accent"))
        legacyAccent = workspace::ThemeOverrides::parseHexColour(xml->getStringAttribute("accent"));

    config.themeOverrides = workspace::ThemeOverrides::fromXml(xml->getChildByName("themeOverrides"), legacyAccent);

    if (const auto* audioXml = xml->getChildByName("audio"))
    {
        if (const auto* deviceSetup = audioXml->getChildByName("DEVICESETUP"))
            config.audioDeviceSetupXml = std::make_unique<juce::XmlElement>(*deviceSetup);
    }

    return config;
}

StartupSplashComponent::StartupSplashComponent(int initialPreset,
                                               const workspace::ThemeOverrides& initialOverrides,
                                               const juce::Image& brandIconImage,
                                               const juce::String& versionString)
    : rawIcon(brandIconImage),
      versionBadge(splashVersionBadgeText(versionString)),
      statusText(splashMilestoneFor(SplashStage::boot).label)
{
    setOpaque(false);
    setSize(defaultCardWidth, defaultCardHeight);
    setTheme(initialPreset, initialOverrides);
    lastTickMs = juce::Time::getMillisecondCounterHiRes();
    startTimerHz(60);
}

StartupSplashComponent::~StartupSplashComponent()
{
    stopTimer();
}

void StartupSplashComponent::setTheme(int preset, const workspace::ThemeOverrides& overrides)
{
    activePreset = juce::jlimit(0, workspace::presetCount - 1, preset);
    activeOverrides = overrides;
    activeOverrides.sanitise();
    activePalette = workspace::resolvePalette(activePreset, activeOverrides);
    splashColours = resolveSplashColours(activePalette, activeOverrides.cornerRadius);
    rebuildCachedIcon();
    repaint();
}

void StartupSplashComponent::setBrandIcon(const juce::Image& brandIconImage)
{
    rawIcon = brandIconImage;
    rebuildCachedIcon();
    repaint();
}

void StartupSplashComponent::rebuildCachedIcon()
{
    themedIcon = rawIcon.isValid() ? recolourSplashIcon(rawIcon, activePalette) : juce::Image();
}

void StartupSplashComponent::setStage(SplashStage stage, const juce::String& customLabel)
{
    const auto milestone = splashMilestoneFor(stage);
    setProgress(milestone.percent,
                customLabel.isNotEmpty() ? customLabel : juce::String(milestone.label),
                stage == SplashStage::ready);
}

void StartupSplashComponent::setProgress(double percent, const juce::String& label, bool isReady)
{
    const int clamped = clampSplashPercent(percent);
    if (clamped != targetPct)
    {
        animStartPct = displayedPct;
        targetPct = clamped;
        animStartMs = juce::Time::getMillisecondCounterHiRes();
        animDurationMs = clamped >= 100 ? 180.0 : 210.0;
    }
    if (label.isNotEmpty())
        statusText = label;
    ready = isReady || (clamped >= 100);
    repaint();
}

void StartupSplashComponent::setAnimationsEnabled(bool enabled)
{
    animationsEnabled = enabled;
    if (enabled)
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(60);
    }
    else
    {
        stopTimer();
        displayedPct = static_cast<double>(targetPct);
        repaint();
    }
}

void StartupSplashComponent::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = juce::jlimit(0.0, 0.05, (now - lastTickMs) * 0.001);
    lastTickMs = now;

    animPhase += dt;

    if (std::abs(displayedPct - static_cast<double>(targetPct)) > 0.05)
    {
        const double t = juce::jlimit(0.0, 1.0, (now - animStartMs) / std::max(1.0, animDurationMs));
        const double eased = 1.0 - std::pow(1.0 - t, 3.0);
        displayedPct = animStartPct + (static_cast<double>(targetPct) - animStartPct) * eased;
    }
    else
    {
        displayedPct = static_cast<double>(targetPct);
    }

    repaint();
}

void StartupSplashComponent::resized()
{
}

void StartupSplashComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.isEmpty())
        return;

    const auto& c = splashColours;
    const float radius = c.cardRadius;

    juce::Graphics::ScopedSaveState saveState(g);
    juce::Path clipPath;
    clipPath.addRoundedRectangle(bounds, radius);
    g.reduceClipRegion(clipPath);

    // 1. Studio radial gradient card background
    juce::ColourGradient bgGrad(c.cardCentre, bounds.getCentreX(), bounds.getY() + bounds.getHeight() * 0.30f,
                                c.cardCorner, bounds.getX(), bounds.getBottom(), true);
    bgGrad.addColour(0.62, c.cardEdge);
    g.setGradientFill(bgGrad);
    g.fillRect(bounds);

    // 2. Ambient tapered harmonic sine waves
    struct WaveSpec { float amp; float freq; float speed; juce::Colour colour; float width; };
    const std::array<WaveSpec, 3> waves {{
        { 22.0f, 0.0110f, 1.15f, c.wave1, 1.8f },
        { 15.0f, 0.0175f, 1.65f, c.wave2, 1.3f },
        { 10.0f, 0.0245f, -0.92f, c.wave3, 1.0f }
    }};
    const float cy = bounds.getCentreY();
    const float width = bounds.getWidth();
    for (const auto& w : waves)
    {
        juce::Path wavePath;
        bool started = false;
        for (float x = 0.0f; x <= width + 6.0f; x += 6.0f)
        {
            const float normX = juce::jlimit(0.0f, 1.0f, x / std::max(1.0f, width));
            const float env = std::sin(normX * static_cast<float>(twoPi * 0.5));
            const float y = cy + std::sin(x * w.freq + static_cast<float>(animPhase) * w.speed) * w.amp * env;
            if (!started)
            {
                wavePath.startNewSubPath(x, y);
                started = true;
            }
            else
            {
                wavePath.lineTo(x, y);
            }
        }
        g.setColour(w.colour);
        g.strokePath(wavePath, juce::PathStrokeType(w.width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 3. Top specular edge highlight
    {
        const float insetX = bounds.getWidth() * 0.12f;
        juce::ColourGradient edgeGrad(juce::Colours::transparentBlack, bounds.getX() + insetX, bounds.getY(),
                                      juce::Colours::transparentBlack, bounds.getRight() - insetX, bounds.getY(), false);
        edgeGrad.addColour(0.35, c.topEdgeStart);
        edgeGrad.addColour(0.65, c.topEdgeEnd);
        g.setGradientFill(edgeGrad);
        g.fillRect(bounds.getX() + insetX, bounds.getY(), bounds.getWidth() - insetX * 2.0f, 1.5f);
    }

    // Content layout
    auto content = bounds.reduced(28.0f, 22.0f);

    // 4. Top meta bar: Version badge + pulsing BOOT/READY LED
    auto header = content.removeFromTop(24.0f);
    {
        const auto badgeFont = juce::Font(juce::FontOptions("Consolas", 11.5f, juce::Font::plain));
        g.setFont(badgeFont);
        juce::GlyphArrangement ga;
        ga.addLineOfText(badgeFont, versionBadge, 0.0f, 0.0f);
        const float badgeW = std::min(header.getWidth() * 0.72f, ga.getBoundingBox(0, -1, false).getWidth() + 20.0f);
        const auto badgeRect = header.withWidth(badgeW).withSizeKeepingCentre(badgeW, 22.0f).withX(header.getX());
        g.setColour(c.badgeBg);
        g.fillRoundedRectangle(badgeRect, 11.0f);
        g.setColour(c.badgeBorder);
        g.drawRoundedRectangle(badgeRect, 11.0f, 1.0f);
        g.setColour(c.textMuted);
        g.drawText(versionBadge, badgeRect, juce::Justification::centred, false);

        // LED + status text
        const juce::String ledText = ready ? "READY" : "BOOT";
        const auto ledFont = juce::Font(juce::FontOptions("Consolas", 10.5f, juce::Font::bold));
        g.setFont(ledFont);
        const float ledTextW = ready ? 40.0f : 34.0f;
        const auto ledLabelRect = header.withWidth(ledTextW).withX(header.getRight() - ledTextW);
        g.setColour(ready ? c.led : c.textDim);
        g.drawText(ledText, ledLabelRect, juce::Justification::centredRight, false);

        const float pulse = ready ? 1.0f : (0.65f + 0.35f * std::sin(static_cast<float>(animPhase) * 3.5f));
        const float ledDotSize = ready ? 8.0f : (7.0f + 1.0f * pulse);
        const juce::Point<float> ledCentre(ledLabelRect.getX() - 10.0f, header.getCentreY());

        g.setColour(c.ledGlow.withMultipliedAlpha(pulse));
        g.fillEllipse(juce::Rectangle<float>(16.0f, 16.0f).withCentre(ledCentre));
        g.setColour(c.led.withMultipliedAlpha(ready ? 1.0f : (0.55f + 0.45f * pulse)));
        g.fillEllipse(juce::Rectangle<float>(ledDotSize, ledDotSize).withCentre(ledCentre));
    }

    // 5. Bottom footer: Status label, percentage readout, progress bar
    auto footer = content.removeFromBottom(40.0f);
    {
        auto statusRow = footer.removeFromTop(20.0f);
        const auto pctText = juce::String(clampSplashPercent(displayedPct)) + "%";
        const auto pctFont = juce::Font(juce::FontOptions("Consolas", 13.0f, juce::Font::bold));
        g.setFont(pctFont);
        auto pctRect = statusRow.removeFromRight(46.0f);
        g.setColour(c.textPrimary);
        g.drawText(pctText, pctRect, juce::Justification::centredRight, false);

        g.setFont(workspace::font(12.5f));
        g.setColour(c.textMuted);
        g.drawText(statusText, statusRow.withTrimmedRight(8.0f), juce::Justification::centredLeft, true);

        footer.removeFromTop(6.0f);
        const auto trackRect = footer.removeFromTop(7.0f);
        g.setColour(c.trackBg);
        g.fillRoundedRectangle(trackRect, 3.5f);
        g.setColour(c.trackBorder);
        g.drawRoundedRectangle(trackRect, 3.5f, 1.0f);

        const float frac = juce::jlimit(0.0f, 1.0f, static_cast<float>(displayedPct / 100.0));
        if (frac > 0.002f)
        {
            const float fillW = std::max(trackRect.getHeight(), trackRect.getWidth() * frac);
            const auto fillRect = trackRect.withWidth(fillW);

            juce::Graphics::ScopedSaveState fillClip(g);
            juce::Path fillPath;
            fillPath.addRoundedRectangle(fillRect, 3.5f);
            g.reduceClipRegion(fillPath);

            juce::ColourGradient fillGrad(c.accentStart, trackRect.getX(), trackRect.getCentreY(),
                                          c.accentEnd, trackRect.getRight(), trackRect.getCentreY(), false);
            fillGrad.addColour(0.55, c.accentMid);
            g.setGradientFill(fillGrad);
            g.fillRect(fillRect);

            // Moving specular highlight sweep
            const float shimmerCycle = static_cast<float>(std::fmod(animPhase * 0.68, 1.0));
            const float shimmerW = trackRect.getWidth() * 0.36f;
            const float shimmerX = (trackRect.getX() - shimmerW) + (trackRect.getWidth() + shimmerW * 2.0f) * shimmerCycle;
            juce::ColourGradient shimmerGrad(juce::Colours::transparentWhite, shimmerX, trackRect.getCentreY(),
                                             juce::Colours::transparentWhite, shimmerX + shimmerW, trackRect.getCentreY(), false);
            shimmerGrad.addColour(0.5, juce::Colours::white.withAlpha(c.isLight ? 0.42f : 0.50f));
            g.setGradientFill(shimmerGrad);
            g.fillRect(shimmerX, fillRect.getY(), shimmerW, fillRect.getHeight());
        }
    }

    // 6. Centerpiece icon stage + breathing halo + wordmark + subtitle
    auto center = content;
    constexpr float iconSize = 112.0f;
    const float totalCenterH = iconSize + 18.0f + 34.0f + 18.0f;
    const float startY = center.getCentreY() - totalCenterH * 0.5f - 2.0f;
    const auto iconRect = juce::Rectangle<float>(iconSize, iconSize)
                              .withCentre({ center.getCentreX(), startY + iconSize * 0.5f });

    // Breathing halo glow behind icon
    {
        const float breath = 0.5f + 0.5f * std::sin(static_cast<float>(animPhase) * static_cast<float>(twoPi / 3.2));
        const float haloRadius = iconSize * (0.68f + 0.10f * breath);
        const auto haloRect = juce::Rectangle<float>(haloRadius * 2.0f, haloRadius * 2.0f)
                                  .withCentre(iconRect.getCentre());
        juce::ColourGradient haloGrad(c.haloInner.withMultipliedAlpha(0.70f + 0.30f * breath),
                                      iconRect.getCentreX(), iconRect.getCentreY(),
                                      juce::Colours::transparentBlack,
                                      haloRect.getX(), iconRect.getCentreY(), true);
        haloGrad.addColour(0.52, c.haloOuter.withMultipliedAlpha(0.70f + 0.30f * breath));
        g.setGradientFill(haloGrad);
        g.fillEllipse(haloRect);
    }

    // Soft drop shadow beneath icon squircle
    const float iconCorner = iconSize * (112.0f / 512.0f);
    g.setColour(c.shadow.withMultipliedAlpha(c.isLight ? 0.55f : 0.72f));
    g.fillRoundedRectangle(iconRect.translated(0.0f, 6.0f).expanded(1.0f), iconCorner);

    // Draw themed PNG icon or pure vector fallback
    {
        juce::Graphics::ScopedSaveState iconClip(g);
        juce::Path iconMask;
        iconMask.addRoundedRectangle(iconRect, iconCorner);
        g.reduceClipRegion(iconMask);

        if (themedIcon.isValid())
        {
            g.drawImage(themedIcon, iconRect, juce::RectanglePlacement::centred | juce::RectanglePlacement::stretchToFit);
        }
        else
        {
            drawVectorFallbackIcon(g, iconRect, c);
        }

        // Subtle rotating ring shimmer arc
        const float ringRadius = iconSize * (164.0f / 512.0f);
        const float angle = static_cast<float>(std::fmod(animPhase * (twoPi / 3.4), twoPi));
        juce::Path shimmerArc;
        shimmerArc.addCentredArc(iconRect.getCentreX(), iconRect.getCentreY(),
                                 ringRadius, ringRadius, 0.0f,
                                 angle, angle + 0.88f, true);
        g.setColour(juce::Colours::white.withAlpha(c.isLight ? 0.42f : 0.38f));
        g.strokePath(shimmerArc, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour(c.borderSubtle);
    g.drawRoundedRectangle(iconRect, iconCorner, 1.0f);

    // Wordmark & subtitle
    const auto wordmarkRect = juce::Rectangle<float>(bounds.getX() + 24.0f, iconRect.getBottom() + 18.0f,
                                                     bounds.getWidth() - 48.0f, 34.0f);
    drawTrackedGradientText(g, "MUSIKA", wordmarkRect,
                            workspace::font(27.0f, juce::Font::bold), 0.30f,
                            c.wordmarkStart, c.wordmarkMid, c.wordmarkEnd);

    const auto subtitleRect = juce::Rectangle<float>(bounds.getX() + 24.0f, wordmarkRect.getBottom() + 1.0f,
                                                     bounds.getWidth() - 48.0f, 18.0f);
    drawTrackedText(g, "DIGITAL AUDIO WORKSTATION", subtitleRect,
                    workspace::font(11.0f, juce::Font::bold), 0.24f, c.textMuted);

    // 7. Outer card hairline border
    g.setColour(c.borderSubtle);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1.0f);
}

StartupSplashWindow::StartupSplashWindow(int initialPreset,
                                         const workspace::ThemeOverrides& initialOverrides,
                                         const juce::Image& brandIconImage,
                                         const juce::String& versionString)
    : card(initialPreset, initialOverrides, brandIconImage, versionString)
{
    setOpaque(false);
    setWantsKeyboardFocus(false);
    setAlwaysOnTop(true);
    addAndMakeVisible(card);

    const int totalW = StartupSplashComponent::defaultCardWidth + shadowMargin * 2;
    const int totalH = StartupSplashComponent::defaultCardHeight + shadowMargin * 2;
    setSize(totalW, totalH);
}

StartupSplashWindow::~StartupSplashWindow()
{
    stopTimer();
    card.setAnimationsEnabled(false);
    if (isOnDesktop())
        removeFromDesktop();
}

void StartupSplashWindow::show()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* primary = displays.getPrimaryDisplay();
    const auto area = primary != nullptr ? primary->userArea : juce::Rectangle<int>(0, 0, 1280, 720);
    const int w = juce::jmin(getWidth(), area.getWidth());
    const int h = juce::jmin(getHeight(), area.getHeight());
    setBounds(area.withSizeKeepingCentre(w, h));

    if (!isOnDesktop())
        addToDesktop(juce::ComponentPeer::windowIsTemporary);

    setVisible(true);
    toFront(false);
    repaint();
    if (auto* peer = getPeer())
        peer->performAnyPendingRepaintsNow();
}

void StartupSplashWindow::setStage(SplashStage stage, const juce::String& customLabel)
{
    card.setStage(stage, customLabel);
    if (auto* peer = getPeer())
        peer->performAnyPendingRepaintsNow();
}

void StartupSplashWindow::setProgress(double percent, const juce::String& label, bool isReady)
{
    card.setProgress(percent, label, isReady);
    if (auto* peer = getPeer())
        peer->performAnyPendingRepaintsNow();
}

void StartupSplashWindow::beginFadeOut(std::function<void()> onFinished, int durationMs)
{
    if (fadingOut)
        return;

    fadingOut = true;
    fadeDurationMs = static_cast<double>(std::max(1, durationMs));
    fadeStartMs = juce::Time::getMillisecondCounterHiRes();
    fadeFinishedCallback = std::move(onFinished);
    startTimerHz(60);
}

void StartupSplashWindow::timerCallback()
{
    if (!fadingOut)
    {
        stopTimer();
        return;
    }

    const double elapsed = juce::Time::getMillisecondCounterHiRes() - fadeStartMs;
    const double t = juce::jlimit(0.0, 1.0, elapsed / fadeDurationMs);
    const double eased = 1.0 - std::pow(1.0 - t, 3.0);
    const float opacity = static_cast<float>(1.0 - eased);
    const float scale = static_cast<float>(1.0 - 0.04 * eased);
    applyTransform(opacity, scale);

    if (t >= 1.0)
    {
        stopTimer();
        setVisible(false);
        auto cb = std::move(fadeFinishedCallback);
        if (cb)
            cb();
    }
}

void StartupSplashWindow::applyTransform(float opacity, float scale)
{
    currentOpacity = opacity;
    currentScale = scale;
    setAlpha(opacity);
    const auto centre = card.getLocalBounds().toFloat().getCentre();
    card.setTransform(juce::AffineTransform::scale(scale, scale, centre.x, centre.y));
    repaint();
}

void StartupSplashWindow::resized()
{
    card.setBounds(getLocalBounds().reduced(shadowMargin));
}

void StartupSplashWindow::paint(juce::Graphics& g)
{
    const auto cardBounds = card.getBounds().toFloat();
    if (cardBounds.isEmpty())
        return;

    const auto& c = card.colours();
    // Draw soft multi-ring drop shadow inside the transparent padding margin
    constexpr int layers = 6;
    for (int i = layers; i >= 1; --i)
    {
        const float expand = static_cast<float>(i) * 2.1f;
        const float yOff = static_cast<float>(i) * 1.15f;
        const float alpha = (c.isLight ? 0.04f : 0.09f) * static_cast<float>(layers - i + 1) / static_cast<float>(layers);
        g.setColour(juce::Colours::black.withAlpha(alpha * currentOpacity));
        g.fillRoundedRectangle(cardBounds.expanded(expand).translated(0.0f, yOff),
                               c.cardRadius + expand * 0.65f);
    }
}
} // namespace musika::ui
