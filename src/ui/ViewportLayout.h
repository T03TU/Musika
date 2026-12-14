// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace musika::ui
{
inline void fillViewport(juce::Component& content, const juce::Viewport& view, int minimumWidth, int minimumHeight)
{
    const int bar = view.getScrollBarThickness();
    const int width = view.getWidth(), height = view.getHeight();
    const bool horizontal = minimumWidth > width || (minimumHeight > height && minimumWidth > width - bar);
    const bool vertical = minimumHeight > height - (horizontal ? bar : 0);
    content.setSize(std::max(minimumWidth, width - (vertical ? bar : 0)),
                    std::max(minimumHeight, height - (horizontal ? bar : 0)));
}
}
