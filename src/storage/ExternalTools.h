// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "FileSettings.h"
#include <optional>
#include <vector>

namespace musika::storage
{

/**
 * Safe CLI argument construction and detached process spawning for configured external tools
 * (wave editors, batch processors, startup bridges).
 */
struct ExternalTools
{
    /** Builds { executable, [targetDir | targetFile] } depending on slot.mode. */
    static juce::StringArray buildLaunchArguments(const ExternalToolSlot& slot, const juce::File& target = {});

    /** Quotes a single argument following Windows CommandLineToArgvW rules. */
    static juce::String quoteWindowsArgument(const juce::String& arg);

    /** Builds a full Windows command-line string from an argument list. */
    static juce::String buildCommandLine(const juce::StringArray& args);

    /** Spawns slot.executable detached without shell parsing. Returns false if executable is missing. */
    static bool launch(const ExternalToolSlot& slot, const juce::File& target = {});

    /** Returns the first non-empty slot marked defaultAudioEditor, if any. */
    static std::optional<ExternalToolSlot> defaultAudioEditor(const FileSettings& settings);

    /** Returns all non-empty slots whose launch mode matches mode. */
    static std::vector<ExternalToolSlot> toolsForMode(const FileSettings& settings, ExternalLaunchMode mode);
};

} // namespace musika::storage
