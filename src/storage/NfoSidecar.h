// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>

namespace musika::storage
{

/**
 * Parsed metadata from an FL Studio-compatible .nfo sidecar descriptor
 * paired with a preset or plugin entry (.fst / .musikapreset / folder).
 */
struct NfoMetadata
{
    juce::String tip;
    juce::File bitmapFile;
    juce::StringArray tags;
    juce::String colorHex;
    int iconIndex { -1 };
    int colorIndex { -1 };
    bool valid { false };
};

/**
 * Parses .nfo sidecar files and locates paired .png GUI thumbnails.
 */
class NfoSidecar
{
public:
    static NfoMetadata parseFile(const juce::File& nfoFile);
    static NfoMetadata parseText(const juce::String& text, const juce::File& baseDirectory);

    /**
     * Resolves sidecar .nfo and .png thumbnail for an asset file (e.g. 3x Osc.fst -> 3x Osc.nfo + 3x Osc.png).
     */
    static NfoMetadata resolveForAsset(const juce::File& assetFile);
};

} // namespace musika::storage

