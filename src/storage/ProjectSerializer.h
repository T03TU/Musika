// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Project.h"

namespace musika::storage
{
class ProjectSerializer
{
public:
    static juce::Result serialiseToMemory(const engine::Project& state, const juce::File& baseDirectory,
                                          juce::MemoryBlock& out);
    static juce::Result saveProject(const juce::File& file, const engine::Project& state);
    static juce::Result loadProject(const juce::File& file, engine::Project& state);
    static std::shared_ptr<const engine::Sample> decodeSample(const juce::File& file,
                                                              juce::int64 maxSamples = 8'000'000);
};
}
