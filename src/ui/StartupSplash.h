// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "WorkspaceTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace musika::ui
{
enum class SplashStage
{
    boot = 0,
    audioEngine,
    workspaceSettings,
    pluginCatalog,
    sampleLibrary,
    workspaceUi,
    routingAndMidi,
    openingProject,
    ready
};

struct SplashMilestone
{
    int percent;
    const char* label;
};

SplashMilestone splashMilestoneFor(SplashStage stage) noexcept;
juce::String splashVersionBadgeText(const juce::String& versionString);
int clampSplashPercent(double value) noexcept;

struct SplashColours
{
    bool isLight { false };
    juce::Colour cardCentre;
    juce::Colour cardEdge;
    juce::Colour cardCorner;
    juce::Colour borderSubtle;
    juce::Colour borderStrong;
    juce::Colour topEdgeStart;
    juce::Colour topEdgeEnd;
    juce::Colour accentStart;
    juce::Colour accentMid;
    juce::Colour accentEnd;
    juce::Colour wave1;
    juce::Colour wave2;
    juce::Colour wave3;
    juce::Colour haloInner;
    juce::Colour haloOuter;
    juce::Colour textPrimary;
    juce::Colour textMuted;
    juce::Colour textDim;
    juce::Colour wordmarkStart;
    juce::Colour wordmarkMid;
    juce::Colour wordmarkEnd;
    juce::Colour badgeBg;
    juce::Colour badgeBorder;
    juce::Colour led;
    juce::Colour ledGlow;
    juce::Colour trackBg;
    juce::Colour trackBorder;
    juce::Colour shadow;
    float cardRadius { 16.0f };
};

SplashColours resolveSplashColours(const workspace::Palette& palette,
                                   float cornerRadius = workspace::ThemeOverrides::defaultCornerRadius) noexcept;

juce::Image recolourSplashIcon(const juce::Image& source, const workspace::Palette& palette);

struct StartupConfig
{
    int themePreset { 0 };
    workspace::ThemeOverrides themeOverrides;
    std::unique_ptr<juce::XmlElement> audioDeviceSetupXml;
};

juce::File defaultWorkspaceXmlFile();
StartupConfig loadStartupConfig(const juce::File& workspaceXmlFile);

class StartupSplashComponent final : public juce::Component,
                                     private juce::Timer
{
public:
    static constexpr int defaultCardWidth = 560;
    static constexpr int defaultCardHeight = 360;

    StartupSplashComponent(int initialPreset,
                           const workspace::ThemeOverrides& initialOverrides,
                           const juce::Image& brandIconImage = {},
                           const juce::String& versionString = {});
    ~StartupSplashComponent() override;

    void setTheme(int preset, const workspace::ThemeOverrides& overrides);
    void setBrandIcon(const juce::Image& brandIconImage);
    void setStage(SplashStage stage, const juce::String& customLabel = {});
    void setProgress(double percent, const juce::String& label = {}, bool isReady = false);
    void setAnimationsEnabled(bool enabled);

    const SplashColours& colours() const noexcept { return splashColours; }
    int targetPercent() const noexcept { return targetPct; }
    double displayedProgress() const noexcept { return displayedPct; }
    juce::String statusLabel() const { return statusText; }
    bool isReadyState() const noexcept { return ready; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildCachedIcon();

    int activePreset { 0 };
    workspace::ThemeOverrides activeOverrides;
    workspace::Palette activePalette;
    SplashColours splashColours;
    juce::Image rawIcon;
    juce::Image themedIcon;
    juce::String versionBadge;
    juce::String statusText;
    int targetPct { 0 };
    double displayedPct { 0.0 };
    double animStartPct { 0.0 };
    double animStartMs { 0.0 };
    double animDurationMs { 180.0 };
    double animPhase { 0.0 };
    double lastTickMs { 0.0 };
    bool ready { false };
    bool animationsEnabled { true };
};

class StartupSplashWindow final : public juce::Component,
                                  private juce::Timer
{
public:
    static constexpr int shadowMargin = 22;

    StartupSplashWindow(int initialPreset,
                        const workspace::ThemeOverrides& initialOverrides,
                        const juce::Image& brandIconImage = {},
                        const juce::String& versionString = {});
    ~StartupSplashWindow() override;

    void show();
    void setStage(SplashStage stage, const juce::String& customLabel = {});
    void setProgress(double percent, const juce::String& label = {}, bool isReady = false);
    void beginFadeOut(std::function<void()> onFinished, int durationMs = 280);
    bool isFadingOut() const noexcept { return fadingOut; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void applyTransform(float opacity, float scale);

    StartupSplashComponent card;
    bool fadingOut { false };
    double fadeStartMs { 0.0 };
    double fadeDurationMs { 280.0 };
    float currentOpacity { 1.0f };
    float currentScale { 1.0f };
    std::function<void()> fadeFinishedCallback;
};
} // namespace musika::ui
