// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <atomic>
#include <cstdint>

namespace musika::engine
{

enum class PlaybackMode
{
    Pattern,
    Song
};

/**
 * Sample-accurate transport controller for Musika.
 * Thread-safe for audio thread reads/advances and UI thread controls.
 */
class TransportController
{
public:
    TransportController() = default;

    void prepare(double sampleRate);

    void play();
    void stop();
    void togglePlay();

    bool isPlaying() const noexcept { return playing.load(std::memory_order_acquire); }

    void setBpm(double newBpm) noexcept;
    double getBpm() const noexcept { return bpm.load(std::memory_order_acquire); }

    void setPlaybackMode(PlaybackMode mode) noexcept { playbackMode.store(mode, std::memory_order_release); }
    PlaybackMode getPlaybackMode() const noexcept { return playbackMode.load(std::memory_order_acquire); }

    void setPositionInSamples(int64_t samplePos) noexcept { positionInSamples.store(samplePos, std::memory_order_release); }
    int64_t getPositionInSamples() const noexcept { return positionInSamples.load(std::memory_order_acquire); }

    double getPositionInBeats() const noexcept;
    double getSampleRate() const noexcept { return sampleRate.load(std::memory_order_acquire); }

    /** Advances the playhead by numSamples if playing. Called on the audio thread. */
    void advance(int numSamples) noexcept;

private:
    std::atomic<bool> playing { false };
    std::atomic<double> bpm { 130.0 };
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<int64_t> positionInSamples { 0 };
    std::atomic<PlaybackMode> playbackMode { PlaybackMode::Pattern };
};

} // namespace musika::engine
