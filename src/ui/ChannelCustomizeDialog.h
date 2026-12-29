// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Project.h"
#include <cstdint>
#include <functional>

namespace musika::ui
{
void showChannelCustomizeDialog(
    juce::Component* parent,
    const engine::SamplerChannel& channel,
    std::function<void(juce::String name, std::uint32_t colourArgb, std::uint16_t iconId)> onApply);

void showLaneColourDialog(
    juce::Component* parent,
    const juce::String& laneName,
    std::uint32_t currentColourArgb,
    std::function<void(std::uint32_t colourArgb)> onApply);
} // namespace musika::ui
