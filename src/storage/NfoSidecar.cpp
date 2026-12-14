// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "NfoSidecar.h"

namespace musika::storage
{

namespace
{
juce::File resolveBitmapCandidate(const juce::String& bitmapRef, const juce::File& baseDirectory)
{
    const auto trimmed = bitmapRef.trim().unquoted();
    if (trimmed.isEmpty())
        return {};

    if (juce::File::isAbsolutePath(trimmed))
    {
        const juce::File absolute(trimmed);
        return absolute.existsAsFile() ? absolute : juce::File();
    }

    if (baseDirectory.isDirectory())
    {
        const auto direct = baseDirectory.getChildFile(trimmed);
        if (direct.existsAsFile())
            return direct;

        const auto artwork = baseDirectory.getChildFile("Artwork").getChildFile(trimmed);
        if (artwork.existsAsFile())
            return artwork;
    }

    return {};
}

juce::File findFallbackPng(const juce::File& assetFile)
{
    const auto parent = assetFile.getParentDirectory();
    if (!parent.isDirectory())
        return {};

    const auto stemPng = parent.getChildFile(assetFile.getFileNameWithoutExtension() + ".png");
    if (stemPng.existsAsFile())
        return stemPng;

    const auto artworkPng = parent.getChildFile("Artwork").getChildFile(assetFile.getFileNameWithoutExtension() + ".png");
    if (artworkPng.existsAsFile())
        return artworkPng;

    return {};
}
} // namespace

NfoMetadata NfoSidecar::parseFile(const juce::File& nfoFile)
{
    if (!nfoFile.existsAsFile())
        return {};
    return parseText(nfoFile.loadFileAsString(), nfoFile.getParentDirectory());
}

NfoMetadata NfoSidecar::parseText(const juce::String& text, const juce::File& baseDirectory)
{
    NfoMetadata meta;
    juce::StringArray lines;
    lines.addLines(text);

    for (const auto& rawLine : lines)
    {
        const auto line = rawLine.trim();
        if (line.isEmpty() || line.startsWithChar(';') || line.startsWithChar('#') || line.startsWithChar('['))
            continue;

        const int eq = line.indexOfChar('=');
        if (eq <= 0)
            continue;

        const auto key = line.substring(0, eq).trim().toLowerCase();
        const auto value = line.substring(eq + 1).trim();

        if (key == "bitmap" || key == "image" || key == "thumbnail")
        {
            meta.bitmapFile = resolveBitmapCandidate(value, baseDirectory);
            meta.valid = true;
        }
        else if (key == "tip" || key == "description")
        {
            meta.tip = value;
            meta.valid = true;
        }
        else if (key == "tags" || key == "tag")
        {
            juce::StringArray parsedTags;
            parsedTags.addTokens(value, ",;|", "\"");
            parsedTags.trim();
            parsedTags.removeEmptyStrings(true);
            for (const auto& tag : parsedTags)
                meta.tags.addIfNotAlreadyThere(tag);
            meta.valid = true;
        }
        else if (key == "color" || key == "colour")
        {
            meta.colorHex = value;
            meta.valid = true;
        }
        else if (key == "colindex")
        {
            meta.colorIndex = value.getIntValue();
            meta.valid = true;
        }
        else if (key == "iconindex")
        {
            meta.iconIndex = value.getIntValue();
            meta.valid = true;
        }
    }

    return meta;
}

NfoMetadata NfoSidecar::resolveForAsset(const juce::File& assetFile)
{
    if (assetFile == juce::File())
        return {};

    const auto parent = assetFile.getParentDirectory();
    if (!parent.isDirectory())
        return {};

    const auto sidecarNfo = parent.getChildFile(assetFile.getFileNameWithoutExtension() + ".nfo");
    auto meta = parseFile(sidecarNfo);

    if (meta.bitmapFile == juce::File())
        meta.bitmapFile = findFallbackPng(assetFile);

    if (meta.bitmapFile != juce::File())
        meta.valid = true;

    return meta;
}

} // namespace musika::storage

