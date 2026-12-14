// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <array>
#include <cstdint>

namespace musika::engine
{
struct MidiScale
{
    const char* name;
    std::uint16_t mask;
};

inline constexpr std::array midiScales {
    MidiScale { "Chromatic", 0xfff }, MidiScale { "Major", 0xab5 }, MidiScale { "Natural minor", 0x5ad },
    MidiScale { "Harmonic minor", 0x9ad }, MidiScale { "Melodic minor", 0xaad },
    MidiScale { "Dorian", 0x6ad }, MidiScale { "Phrygian", 0x5ab }, MidiScale { "Lydian", 0xad5 },
    MidiScale { "Mixolydian", 0x6b5 }, MidiScale { "Major pentatonic", 0x295 },
    MidiScale { "Minor pentatonic", 0x4a9 }, MidiScale { "Blues", 0x4e9 }
};

inline constexpr bool inMidiScale(int pitch, int root, std::uint16_t scale) noexcept
{
    return (scale & (1u << ((pitch - root + 12) % 12))) != 0;
}

inline constexpr int snapMidiPitch(int pitch, int root, std::uint16_t scale) noexcept
{
    for (int distance = 0; distance < 12; ++distance)
    {
        if (pitch - distance >= 0 && inMidiScale(pitch - distance, root, scale))
            return pitch - distance;
        if (pitch + distance <= 127 && inMidiScale(pitch + distance, root, scale))
            return pitch + distance;
    }
    return pitch;
}

inline constexpr int midiScaleDegree(int degree, std::uint16_t scale) noexcept
{
    int semitones = 0;
    while (degree > 0)
    {
        ++semitones;
        if (inMidiScale(semitones, 0, scale))
            --degree;
    }
    return semitones;
}
}
