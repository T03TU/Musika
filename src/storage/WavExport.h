// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "../engine/Project.h"
#include <atomic>
#include <stop_token>

namespace musika::storage
{
juce::Result exportSong(const engine::Project&, const juce::File&, int sampleRate,
                        std::stop_token cancel = {}, std::atomic<float>* progress = nullptr);
}
