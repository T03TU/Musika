// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <array>

namespace musika::ui::chords
{
struct ChordTone
{
    int degree {};
    int semitones {};
};

struct ChordPreset
{
    const char* name;
    std::array<ChordTone, 6> upperTones;
};

inline constexpr ChordTone second { 2, 2 }, minorThird { 3, 3 }, majorThird { 3, 4 }, fourth { 4, 5 },
    flatFifth { 5, 6 }, fifth { 5, 7 }, sharpFifth { 5, 8 }, sixth { 6, 9 },
    diminishedSeventh { 7, 9 }, minorSeventh { 7, 10 }, majorSeventh { 7, 11 },
    flatNinth { 9, 13 }, ninth { 9, 14 }, sharpNinth { 9, 15 },
    eleventh { 11, 17 }, sharpEleventh { 11, 18 }, flatThirteenth { 13, 20 }, thirteenth { 13, 21 };

inline constexpr std::array presets {
    ChordPreset { "Single note", {} },
    ChordPreset { "Major", { majorThird, fifth } },
    ChordPreset { "Minor", { minorThird, fifth } },
    ChordPreset { "Diminished", { minorThird, flatFifth } },
    ChordPreset { "Augmented", { majorThird, sharpFifth } },
    ChordPreset { "Suspended 2nd", { second, fifth } },
    ChordPreset { "Suspended 4th", { fourth, fifth } },
    ChordPreset { "Major 7th", { majorThird, fifth, majorSeventh } },
    ChordPreset { "Minor 7th", { minorThird, fifth, minorSeventh } },
    ChordPreset { "Dominant 7th", { majorThird, fifth, minorSeventh } },
    ChordPreset { "Major 6th", { majorThird, fifth, sixth } },
    ChordPreset { "Minor 6th", { minorThird, fifth, sixth } },
    ChordPreset { "6/9", { majorThird, fifth, sixth, ninth } },
    ChordPreset { "Minor major 7th", { minorThird, fifth, majorSeventh } },
    ChordPreset { "Half-diminished 7th", { minorThird, flatFifth, minorSeventh } },
    ChordPreset { "Diminished 7th", { minorThird, flatFifth, diminishedSeventh } },
    ChordPreset { "Augmented 7th", { majorThird, sharpFifth, minorSeventh } },
    ChordPreset { "7sus4", { fourth, fifth, minorSeventh } },
    ChordPreset { "Add9", { majorThird, fifth, ninth } },
    ChordPreset { "Minor add9", { minorThird, fifth, ninth } },
    ChordPreset { "Major 9th", { majorThird, fifth, majorSeventh, ninth } },
    ChordPreset { "Minor 9th", { minorThird, fifth, minorSeventh, ninth } },
    ChordPreset { "Dominant 9th", { majorThird, fifth, minorSeventh, ninth } },
    ChordPreset { "Major 11th", { majorThird, fifth, majorSeventh, ninth, eleventh } },
    ChordPreset { "Minor 11th", { minorThird, fifth, minorSeventh, ninth, eleventh } },
    ChordPreset { "Dominant 11th", { majorThird, fifth, minorSeventh, ninth, eleventh } },
    ChordPreset { "Major 13th", { majorThird, fifth, majorSeventh, ninth, eleventh, thirteenth } },
    ChordPreset { "Minor 13th", { minorThird, fifth, minorSeventh, ninth, eleventh, thirteenth } },
    ChordPreset { "Dominant 13th", { majorThird, fifth, minorSeventh, ninth, eleventh, thirteenth } },
    ChordPreset { "7(b5)", { majorThird, flatFifth, minorSeventh } },
    ChordPreset { "7(b9)", { majorThird, fifth, minorSeventh, flatNinth } },
    ChordPreset { "7(#9)", { majorThird, fifth, minorSeventh, sharpNinth } },
    ChordPreset { "7(#11)", { majorThird, fifth, minorSeventh, sharpEleventh } },
    ChordPreset { "7(b13)", { majorThird, fifth, minorSeventh, flatThirteenth } }
};

inline juce::String spellTone(int rootPitch, ChordTone tone)
{
    // The grid has no key signature, so black keys use C#, Eb, F#, Ab and Bb as roots.
    constexpr std::array rootLetters { 0, 0, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 };
    constexpr std::array naturalPitches { 0, 2, 4, 5, 7, 9, 11 };
    const int letter = rootLetters[static_cast<std::size_t>(rootPitch % 12)] + tone.degree - 1;
    const auto index = static_cast<std::size_t>(letter % 7);
    const int accidental = rootPitch % 12 + tone.semitones - 12 * (letter / 7) - naturalPitches[index];
    auto name = juce::String::charToString("CDEFGAB"[index]);
    if (accidental != 0)
        name += juce::String::repeatedString(accidental > 0 ? "#" : "b", std::abs(accidental));
    return name;
}
}
