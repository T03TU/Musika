// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Patch.h"
#include <juce_core/juce_core.h>
#include <cstddef>
#include <cstdint>

namespace musika::kinetik
{
inline constexpr int maxScanDepth = 6;
inline constexpr std::size_t maxScannedFiles = 2000;
inline constexpr std::int64_t maxSampleFileBytes = 32LL * 1024LL * 1024LL; // 32 MiB

struct ImportResult
{
    Patch patch;
    int scannedAudio { 0 };
    int skippedLoops { 0 };
    int skippedMeta { 0 };
    int mappedVariants { 0 };
    int issueCount { 0 };
    int missingCorePads { 0 };
    juce::String errorMessage;
    bool ok { false };
};

// Scans a local folder recursively for one-shot drum samples, normalizes filenames,
// infers categories from filename + parent subfolder context, sorts naturally, and
// maps Bank A (0..15) and Bank B (16..31) with built-in fallbacks for empty core slots.
ImportResult importKitFolder(const juce::File& folder, int fallbackKitIndex = 0);

// Reassigns an ImportIssue to targetPadIndex (0..31), appending it as a SampleVariant
// and selecting it (clearing isFallbackDefault). Passing targetPadIndex == -1 marks it ignored.
bool reassignIssueToPad(Patch& patch, std::size_t issueIdx, int targetPadIndex);

// Utility helpers exposed for tests and UI drag-and-drop validation.
bool isSupportedAudioFile(const juce::File& file);
bool isMetaOrLoopPath(const juce::File& file, const juce::File& rootFolder);
juce::String normalizeSampleDisplayName(const juce::String& rawStem);
juce::String extractNoteLabel(const juce::String& name);
int naturalCompareStrings(const juce::String& a, const juce::String& b) noexcept;
} // namespace musika::kinetik
