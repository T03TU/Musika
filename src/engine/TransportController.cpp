// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "TransportController.h"
#include <algorithm>

namespace musika::engine
{

void TransportController::prepare(double newSampleRate)
{
    sampleRate.store(std::max(1.0, newSampleRate), std::memory_order_release);
}

void TransportController::play()
{
    playing.store(true, std::memory_order_release);
}

void TransportController::stop()
{
    playing.store(false, std::memory_order_release);
    positionInSamples.store(0, std::memory_order_release);
}

void TransportController::togglePlay()
{
    if (isPlaying())
        stop();
    else
        play();
}

void TransportController::setBpm(double newBpm) noexcept
{
    bpm.store(std::clamp(newBpm, 20.0, 999.0), std::memory_order_release);
}

double TransportController::getPositionInBeats() const noexcept
{
    const double sr = sampleRate.load(std::memory_order_acquire);
    const double currentBpm = bpm.load(std::memory_order_acquire);
    const int64_t samples = positionInSamples.load(std::memory_order_acquire);

    if (sr <= 0.0 || currentBpm <= 0.0)
        return 0.0;

    const double seconds = static_cast<double>(samples) / sr;
    return seconds * (currentBpm / 60.0);
}

void TransportController::advance(int numSamples) noexcept
{
    if (playing.load(std::memory_order_acquire) && numSamples > 0)
    {
        positionInSamples.fetch_add(numSamples, std::memory_order_acq_rel);
    }
}

} // namespace musika::engine
