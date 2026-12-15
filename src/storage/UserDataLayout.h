// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_core/juce_core.h>

namespace musika::storage
{

/**
 * Manages the portable User Data root directory (default: Documents/Musika) and detects
 * cloud-synced paths (such as Windows OneDrive Known Folder redirection or cloud-only placeholders).
 */
struct UserDataLayout
{
    static juce::File defaultRoot();

    /** Idempotently creates Audio/Recorded, Audio/Rendered, Projects/Backup, Projects/Templates, and Presets. */
    static juce::Result provision(const juce::File& root);

    /** Case-insensitive path segment heuristic for OneDrive folders. */
    static bool isCloudSyncedPath(const juce::String& path);

    /** True if the path matches OneDrive or, on Windows, carries cloud recall file attributes. */
    static bool isCloudSynced(const juce::File& file);
};

} // namespace musika::storage
