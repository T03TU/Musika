// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <stop_token>
#include <vector>

namespace musika::engine
{
/**
 * Clean-room WSOLA (Waveform Similarity Overlap-Add) offline time-stretcher
 * and pitch-shifter for Stretch / Stretch Pro / e3Generic / e3Mono sampler modes.
 */
juce::AudioBuffer<float> stretchOfflineWsola(const juce::AudioBuffer<float>& input,
                                             double sampleRate,
                                             double timeRatio,
                                             double pitchRatio,
                                             bool monoOptimized,
                                             float formantShift = 0.0f,
                                             std::stop_token stop = {});

/**
 * Transient-aware beat/slice time-stretcher for SliceStretch / SliceMap modes.
 * Uses embedded WAV cueMarkers when present, or detects transient onsets automatically.
 */
juce::AudioBuffer<float> stretchOfflineSlices(const juce::AudioBuffer<float>& input,
                                              double sampleRate,
                                              const std::vector<int>& markers,
                                              double timeRatio,
                                              double pitchRatio,
                                              bool stretchSlices,
                                              std::stop_token stop = {});

/**
 * Automatic transient onset detector returning sorted sample frame indices.
 */
std::vector<int> detectTransientMarkers(const juce::AudioBuffer<float>& input, double sampleRate);

/**
 * 4-point cubic Hermite interpolation helper for sample buffers.
 */
float hermiteReadSample(const float* data, int length, double position) noexcept;

/**
 * Resamples an AudioBuffer using 4-point cubic Hermite interpolation.
 */
juce::AudioBuffer<float> resampleCubicHermite(const juce::AudioBuffer<float>& input,
                                              double sourceRate,
                                              double targetRate,
                                              std::stop_token stop = {});
} // namespace musika::engine
