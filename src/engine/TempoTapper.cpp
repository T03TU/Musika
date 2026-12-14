// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "TempoTapper.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

namespace musika::engine
{

TempoTapper::TempoTapper(double initialBpm, double minBpm, double maxBpm)
    : minBpmValue(minBpm),
      maxBpmValue(std::max(minBpm, maxBpm)),
      detectedBpm(clampBpm(initialBpm))
{
    intervals.reserve(maxIntervals);
}

double TempoTapper::monotonicMs() noexcept
{
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now().time_since_epoch();
    return std::chrono::duration<double, std::milli>(now).count();
}

double TempoTapper::clampBpm(double bpm) const noexcept
{
    if (!std::isfinite(bpm))
        return minBpmValue;
    return std::clamp(bpm, minBpmValue, maxBpmValue);
}

void TempoTapper::reset() noexcept
{
    lastTapMs = -1.0;
    totalTaps = 0;
    intervals.clear();
}

bool TempoTapper::checkTimeout(double timestampMs) noexcept
{
    if (lastTapMs >= 0.0 && (timestampMs - lastTapMs) > timeoutMs)
    {
        reset();
        return true;
    }
    return false;
}

TempoTapStats TempoTapper::tap(double timestampMs)
{
    checkTimeout(timestampMs);

    if (lastTapMs >= 0.0)
    {
        const double dtMs = timestampMs - lastTapMs;
        if (dtMs < minTapDeltaMs)
            return stats(timestampMs);

        ++totalTaps;
        if (intervals.size() >= maxIntervals)
            intervals.erase(intervals.begin());
        intervals.push_back(dtMs);

        const double sum = std::accumulate(intervals.begin(), intervals.end(), 0.0);
        const double meanDt = sum / static_cast<double>(intervals.size());
        if (meanDt > 0.0)
            detectedBpm = clampBpm(60000.0 / meanDt);
    }
    else
    {
        totalTaps = 1;
    }

    lastTapMs = timestampMs;
    return stats(timestampMs);
}

TempoTapStats TempoTapper::tapNow()
{
    return tap(monotonicMs());
}

double TempoTapper::roundDetectedBpm() noexcept
{
    detectedBpm = clampBpm(std::round(detectedBpm));
    return detectedBpm;
}

void TempoTapper::setDetectedBpm(double bpm) noexcept
{
    detectedBpm = clampBpm(bpm);
}

TempoTapStats TempoTapper::stats(double nowMs) const noexcept
{
    TempoTapStats result;
    result.totalTaps = totalTaps;
    result.detectedBpm = detectedBpm;
    result.recentIntervalsMs = intervals;
    result.hasValidEstimate = !intervals.empty();

    if (!intervals.empty())
    {
        result.lastDeltaMs = intervals.back();
        const double sum = std::accumulate(intervals.begin(), intervals.end(), 0.0);
        const double mean = sum / static_cast<double>(intervals.size());
        result.meanDeltaMs = mean;

        double variance = 0.0;
        for (const double dt : intervals)
        {
            const double diff = dt - mean;
            variance += diff * diff;
        }
        result.jitterStdDevMs = std::sqrt(variance / static_cast<double>(intervals.size()));
    }

    if (lastTapMs >= 0.0)
    {
        const double elapsed = std::max(0.0, nowMs - lastTapMs);
        result.msUntilReset = std::max(0.0, timeoutMs - elapsed);
    }

    return result;
}

} // namespace musika::engine
