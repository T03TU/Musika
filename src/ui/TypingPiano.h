// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/MidiScale.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <string_view>

namespace musika::ui
{
struct TypingPianoKey { int code, semitones; };

inline constexpr std::array typingPianoKeys {
    TypingPianoKey { 'Z', 0 }, TypingPianoKey { 'X', 2 }, TypingPianoKey { 'C', 4 }, TypingPianoKey { 'V', 5 },
    TypingPianoKey { 'B', 7 }, TypingPianoKey { 'N', 9 }, TypingPianoKey { 'M', 11 }, TypingPianoKey { ',', 12 },
    TypingPianoKey { '.', 14 }, TypingPianoKey { '/', 16 },
    TypingPianoKey { 'S', 1 }, TypingPianoKey { 'D', 3 }, TypingPianoKey { 'G', 6 }, TypingPianoKey { 'H', 8 },
    TypingPianoKey { 'J', 10 }, TypingPianoKey { 'L', 13 }, TypingPianoKey { ';', 15 },
    TypingPianoKey { 'Q', 12 }, TypingPianoKey { 'W', 14 }, TypingPianoKey { 'E', 16 }, TypingPianoKey { 'R', 17 },
    TypingPianoKey { 'T', 19 }, TypingPianoKey { 'Y', 21 }, TypingPianoKey { 'U', 23 }, TypingPianoKey { 'I', 24 },
    TypingPianoKey { 'O', 26 }, TypingPianoKey { 'P', 28 }, TypingPianoKey { '[', 29 }, TypingPianoKey { ']', 31 },
    TypingPianoKey { '2', 13 }, TypingPianoKey { '3', 15 }, TypingPianoKey { '5', 18 }, TypingPianoKey { '6', 20 },
    TypingPianoKey { '7', 22 }, TypingPianoKey { '9', 25 }, TypingPianoKey { '0', 27 }, TypingPianoKey { '=', 30 },
    TypingPianoKey { '1', -1 }, TypingPianoKey { '4', -1 }, TypingPianoKey { 'A', -1 }, TypingPianoKey { 'F', -1 }
};

enum class TypingLayout { chromatic, scale, majorTriads, minorTriads, pads };

inline std::array<int, 3> typingPitches(const TypingPianoKey& key, int octave, TypingLayout layout,
                                      int root, std::uint16_t scale, bool snap)
{
    if (layout == TypingLayout::pads)
    {
        constexpr std::string_view pads = "1234QWERASDFZXCV";
        const auto pad = pads.find(static_cast<char>(key.code));
        return { pad == pads.npos ? -1 : 36 + static_cast<int>(pad), -1, -1 };
    }
    if (key.semitones < 0)
        return { -1, -1, -1 };
    int pitch = (octave + 1) * 12 + key.semitones;
    if (layout == TypingLayout::scale)
    {
        constexpr std::string_view lower = "ZXCVBNM,./", upper = "QWERTYUIOP[]";
        const auto low = lower.find(static_cast<char>(key.code));
        const auto high = upper.find(static_cast<char>(key.code));
        if (low == lower.npos && high == upper.npos)
            return { -1, -1, -1 };
        pitch = (octave + 1) * 12 + root + (low == lower.npos
            ? 12 + engine::midiScaleDegree(static_cast<int>(high), scale)
            : engine::midiScaleDegree(static_cast<int>(low), scale));
    }
    if (layout == TypingLayout::majorTriads || layout == TypingLayout::minorTriads)
    {
        pitch += root;
        if (pitch <= 120)
            return { pitch, pitch + (layout == TypingLayout::majorTriads ? 4 : 3), pitch + 7 };
        return { -1, -1, -1 };
    }
    if (pitch > 127)
        return { -1, -1, -1 };
    return { snap ? engine::snapMidiPitch(pitch, root, scale) : pitch, -1, -1 };
}
}
