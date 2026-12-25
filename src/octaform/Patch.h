// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Catalog.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <memory>

namespace musika::octaform
{
// Project serialization schema version carrying OCTAFORM patches.
inline constexpr int patchSchemaVersion = 13;

// Dual AHDSR envelope stage parameters.
// Order: Attack -> Hold (before Decay) -> Decay -> Sustain -> Release.
struct AhdsrParams
{
    float attackSec { 0.010f };  // seconds [0.002 .. 1.0]
    float holdSec { 0.040f };    // seconds [0.0 .. 0.5]
    float decaySec { 0.380f };   // seconds [0.03 .. 2.0]
    float sustain { 0.68f };     // normalized level [0.0 .. 1.0] (volume envelope floor 0.05)
    float releaseSec { 0.320f }; // seconds [0.03 .. 2.5]

    bool operator==(const AhdsrParams&) const = default;
};

// Toggleable GM 11 kHz Cutout notch filter.
struct Cutout11kParams
{
    bool enabled { true };
    float centerHz { 11000.0f }; // Hz [2000.0 .. 18000.0]
    float qFactor { 9.5f };      // Q [0.5 .. 20.0]

    bool operator==(const Cutout11kParams&) const = default;
};

// Drum & percussion studio bus parameters.
struct DrumBusParams
{
    float roomMix { 0.28f };       // wet mix [0.0 .. 0.8]
    float overheadWidth { 0.75f }; // stereo pan width [0.0 .. 1.0]
    float tapeGlue { 0.32f };      // parallel tape bus glue mix [0.0 .. 1.0]
    float kitPitchSemi { 0.0f };   // tuning offset in semitones [-12.0 .. +12.0]
    float kitDecayScale { 1.0f };  // decay multiplier [0.25 .. 3.0]
    float snareWire { 1.0f };      // snare wire level multiplier [0.0 .. 2.0]

    bool operator==(const DrumBusParams&) const = default;
};

// Bridged-T 808 Sub synthesizer parameters.
struct Sub808Params
{
    float pitchDropSt { 18.0f };   // initial pitch drop [0.0 .. 36.0 semitones]
    float punchMs { 26.0f };       // pitch-drop time [8.0 .. 60.0 ms]
    float click { 0.22f };         // transient click level [0.0 .. 1.0]
    float decaySec { 1.25f };      // amplitude decay [0.3 .. 2.5 s]
    float drive { 0.18f };         // saturation drive [0.0 .. 1.0]
    float toneHz { 950.0f };       // tone low-pass cutoff [240.0 .. 3200.0 Hz]
    float glideMs { 35.0f };       // slide / portamento time [10.0 .. 180.0 ms]
    float fmGrit { 0.0f };         // FM modulation index [0.0 .. 0.6]
    SatMode satMode { SatMode::clean };
    bool monoCut4ms { true };      // mono voice steal with 4 ms fade-out
    bool subSafeXover90Hz { true }; // parallel 90 Hz crossover keeping sub clean

    bool operator==(const Sub808Params&) const = default;
};

// Master FX rack parameters (serial bus after 11 kHz Cutout).
struct FxParams
{
    // Analog Saturation
    bool satEnabled { true };
    float satDrive { 0.18f };         // normalized [0.0 .. 1.0]
    float satToneHz { 12000.0f };     // Hz [1500.0 .. 18000.0]

    // Stereo Chorus
    bool chorusEnabled { false };
    float chorusRateHz { 0.8f };      // Hz [0.1 .. 4.0]
    float chorusMix { 0.22f };        // wet mix [0.0 .. 0.8]

    // Tempo Echo Delay
    bool delayEnabled { true };
    float delayTimeSec { 0.28f };     // seconds [0.06 .. 0.75]
    float delayFeedback { 0.26f };    // normalized [0.0 .. 0.75]
    float delayMix { 0.12f };         // wet mix [0.0 .. 0.6]

    // Concert Hall Reverb
    bool reverbEnabled { true };
    float reverbMix { 0.24f };        // wet mix [0.0 .. 0.8]

    // Soft Limiter + Master Output
    bool limiterEnabled { true };
    float limiterThresholdDb { -4.0f }; // dBFS [-24.0 .. 0.0]
    float masterGain { 0.78f };       // linear [0.0 .. 1.0]

    bool operator==(const FxParams&) const = default;
};

// Complete immutable/snapshotable OCTAFORM patch state.
// Macro values are normalized [0.0 .. 1.0] (UI displays as 0% .. 100%).
struct Patch
{
    PresetType mode { PresetType::melodic };
    int program { 1 };   // 1-based GM1 program [1 .. 128]; wire byte = program - 1
    int kitIndex { 0 };  // Drum kit index [0 .. 7]
    int subIndex { 0 };  // 808 Sub preset index [0 .. 11]

    std::array<float, macroCount> macros { 0.68f, 0.52f, 0.34f, 0.58f, 0.46f, 0.62f, 0.40f, 0.48f };
    AhdsrParams volEnv { 0.010f, 0.040f, 0.380f, 0.68f, 0.320f };
    AhdsrParams fltEnv { 0.012f, 0.030f, 0.300f, 0.50f, 0.260f };
    Cutout11kParams cutout {};
    DrumBusParams drum {};
    Sub808Params sub808 {};
    FxParams fx {};

    bool sustainPedal { false };
    int baseOctave { 3 }; // UI keyboard octave range [1 .. 5]
    std::uint64_t revision { 0 }; // monotonic revision bumped by compile()

    bool operator==(const Patch& other) const noexcept
    {
        return mode == other.mode
            && program == other.program
            && kitIndex == other.kitIndex
            && subIndex == other.subIndex
            && macros == other.macros
            && volEnv == other.volEnv
            && fltEnv == other.fltEnv
            && cutout == other.cutout
            && drum == other.drum
            && sub808 == other.sub808
            && fx == other.fx
            && sustainPedal == other.sustainPedal
            && baseOctave == other.baseOctave;
    }
};

// Factory patch builders & sanitization (implemented in Patch.cpp).
Patch defaultPatch() noexcept;
Patch factoryPatch(int globalPresetIndex) noexcept;
Patch factoryMelodicPatch(int program1Based) noexcept;
Patch factoryDrumKitPatch(int kitIndex) noexcept;
Patch factorySub808Patch(int subIndex) noexcept;
Patch sanitize(Patch patch) noexcept;

// Mirrors hexion::compile: sanitizes values and bumps revision when changed from previous.
std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous = nullptr);

// Schema v13 JSON-compatible serialization.
// decode() returns nullptr only when data is not a valid object; missing/invalid fields
// fall back to sanitized defaults.
juce::var encode(const Patch& patch);
std::shared_ptr<const Patch> decode(const juce::var& data);
} // namespace musika::octaform
