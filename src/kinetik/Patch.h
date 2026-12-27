// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace musika::kinetik
{
// Project serialization schema version carrying KINETIK patches.
inline constexpr int patchSchemaVersion = 14;

inline constexpr int padsPerBank = 16;
inline constexpr int bankCount = 2;
inline constexpr int totalPads = 32;
inline constexpr int factoryKitCount = 3;

enum class PadCategory
{
    kick = 0,
    sub808,
    snare,
    clap,
    closedHat,
    openHat,
    crash,
    ride,
    perc,
    fx,
    tom,
    rim,
    custom
};

enum class MatchConfidence
{
    high = 0,
    medium,
    ambiguous,
    unrecognized
};

enum class VelocityCurve
{
    linear = 0,
    soft,
    hard,
    fixed
};

enum class FilterType
{
    lowPass = 0,
    highPass,
    bandPass
};

struct SampleVariant
{
    juce::String displayName;
    juce::String sourcePath;
    juce::String builtinId;
    juce::String noteLabel;
    PadCategory inferredCategory { PadCategory::custom };
    MatchConfidence confidence { MatchConfidence::high };

    bool operator==(const SampleVariant&) const = default;
};

struct PadSettings
{
    juce::String label;
    PadCategory category { PadCategory::custom };
    int midiNote { 36 };
    int chokeGroup { 0 }; // 0 = none, 1..4 = CH1..CH4
    std::vector<SampleVariant> variants;
    int selectedVariantIndex { 0 };

    float gain { 1.0f };                // linear [0.0 .. 2.0]
    float pan { 0.0f };                 // [-1.0 .. +1.0]
    float tuneSemitones { 0.0f };       // [-24.0 .. +24.0]
    float fineCents { 0.0f };           // [-100.0 .. +100.0]
    float startNorm { 0.0f };           // [0.0 .. 0.99]
    float endNorm { 1.0f };             // [0.01 .. 1.0]
    bool reverse { false };

    float attackMs { 0.5f };            // [0.1 .. 2000.0]
    float holdMs { 0.0f };              // [0.0 .. 2000.0]
    float decayMs { 450.0f };           // [5.0 .. 8000.0]
    float sustain { 0.0f };             // [0.0 .. 1.0]
    float releaseMs { 40.0f };          // [2.0 .. 4000.0]
    bool oneShot { true };

    bool filterEnabled { false };
    FilterType filterType { FilterType::lowPass };
    float filterCutoffHz { 16000.0f };  // [20.0 .. 20000.0]
    float filterReso { 0.1f };          // [0.0 .. 0.95]

    float drive { 0.0f };               // [0.0 .. 1.0]
    float velocitySensitivity { 0.85f }; // [0.0 .. 1.0]
    bool muted { false };
    bool solo { false };
    bool isFallbackDefault { false };

    const SampleVariant* activeVariant() const noexcept
    {
        if (variants.empty())
            return nullptr;
        const int idx = (selectedVariantIndex >= 0 && static_cast<std::size_t>(selectedVariantIndex) < variants.size())
            ? selectedVariantIndex
            : 0;
        return &variants[static_cast<std::size_t>(idx)];
    }

    bool operator==(const PadSettings&) const = default;
};

struct BusSettings
{
    float gain { 0.85f };               // linear [0.0 .. 1.5]
    float pan { 0.0f };                 // [-1.0 .. +1.0]
    float drive { 0.12f };              // [0.0 .. 1.0]
    float toneTilt { 0.0f };            // [-1.0 .. +1.0]
    float glueComp { 0.20f };           // [0.0 .. 1.0]
    float roomMix { 0.18f };            // [0.0 .. 0.8]
    bool limiterEnabled { true };
    float limiterThresholdDb { -2.0f }; // [-24.0 .. 0.0]

    bool operator==(const BusSettings&) const = default;
};

struct ImportIssue
{
    juce::String sourcePath;
    juce::String displayName;
    PadCategory inferredCategory { PadCategory::custom };
    juce::String reason;
    int assignedPadIndex { -1 }; // -1 = unassigned/ignored, 0..31 = mapped pad
    std::vector<PadCategory> candidateCategories;

    bool operator==(const ImportIssue&) const = default;
};

struct Patch
{
    juce::String kitName;
    juce::String sourceFolder;
    bool isCustomPack { false };
    int activeBank { 0 }; // [0 .. bankCount - 1]
    VelocityCurve velocityCurve { VelocityCurve::linear };
    std::array<PadSettings, totalPads> pads {};
    BusSettings bus {};
    std::vector<ImportIssue> unmappedItems;
    std::uint64_t revision { 0 }; // monotonic revision bumped by compile()

    bool operator==(const Patch& other) const noexcept
    {
        return kitName == other.kitName
            && sourceFolder == other.sourceFolder
            && isCustomPack == other.isCustomPack
            && activeBank == other.activeBank
            && velocityCurve == other.velocityCurve
            && pads == other.pads
            && bus == other.bus
            && unmappedItems == other.unmappedItems;
    }
};

// Display helpers
const char* categoryName(PadCategory category) noexcept;
const char* confidenceName(MatchConfidence confidence) noexcept;
// Bottom-to-top MPC key mapping for Bank A/B:
// Pad 0..3 = Z, X, C, V | Pad 4..7 = A, S, D, F | Pad 8..11 = Q, W, E, R | Pad 12..15 = 1, 2, 3, 4
const char* padKeyLabel(int bankPadIdx) noexcept;
juce::String factoryKitName(int index);
float applyVelocityCurve(float vel01, VelocityCurve curve) noexcept;

// Factory patch builders & sanitization
// 0 = "Kinetic Analog", 1 = "Tight Punch", 2 = "Deep Sub"
Patch factoryPatch(int index);
Patch defaultPatch();
Patch sanitize(Patch patch);

// Sanitizes values and bumps revision when content differs from previous.
std::shared_ptr<const Patch> compile(Patch patch, const Patch* previous = nullptr);

// Schema v14 JSON-compatible serialization.
// decode() returns nullptr only when data is not a valid object; missing/invalid fields
// fall back to sanitized defaults.
juce::var encode(const Patch& patch);
std::shared_ptr<const Patch> decode(const juce::var& data);
} // namespace musika::kinetik
