// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "SetupTheme.h"
#include <array>

namespace musika::installer::ui
{

class HubView final : public juce::Component
{
public:
    explicit HubView(WizardHost host);

    void refreshFromHost();
    void setAnimPhase(double phase);

    FooterState getFooterState() const;
    void onBack() {}
    void onNext();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    struct CardInfo
    {
        SetupMode mode;
        juce::String title;
        juce::String subtitle;
        juce::String tag;
        juce::Colour accent;
        juce::Rectangle<float> bounds;
    };

    SetupMode recommendedMode() const;
    void drawCardIcon(juce::Graphics& g, juce::Rectangle<float> r, SetupMode mode, juce::Colour col) const;

    WizardHost host_;
    std::array<CardInfo, 4> cards_;
    int hoveredIndex_ { -1 };
    int focusedIndex_ { 0 };
    double animPhase_ { 0.0 };

    StudioButton checkUpdatesBtn_ { "Check for updates", StudioButton::Variant::secondary };
};

} // namespace musika::installer::ui
