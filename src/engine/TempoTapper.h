// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include <cstddef>
#include <vector>

namespace musika::engine
{

struct TempoTapStats
{
    int totalTaps { 0 };
    double detectedBpm { 130.0 };
    double lastDeltaMs { 0.0 };
    double meanDeltaMs { 0.0 };
    double jitterStdDevMs { 0.0 };
    std::vector<double> recentIntervalsMs; // up to 10 samples
    double msUntilReset { 0.0 };
    bool hasValidEstimate { false };
};

/**
 * FL Studio Ctrl+F5 Tempo Tapper engine.
 * Computes rolling mean BPM over up to 10 inter-tap intervals with 2500 ms auto-reset.
 */
class TempoTapper
{
public:
    static constexpr double timeoutMs = 2500.0;
    static constexpr double minTapDeltaMs = 40.0;
    static constexpr std::size_t maxIntervals = 10;

    explicit TempoTapper(double initialBpm = 130.0, double minBpm = 20.0, double maxBpm = 999.0);

    TempoTapStats tap(double timestampMs);
    TempoTapStats tapNow();
    void reset() noexcept;
    bool checkTimeout(double timestampMs) noexcept;
    double roundDetectedBpm() noexcept;

    void setApplyAuto(bool enabled) noexcept { applyAuto = enabled; }
    bool isApplyAuto() const noexcept { return applyAuto; }

    void setMuted(bool enabled) noexcept { muted = enabled; }
    bool isMuted() const noexcept { return muted; }

    void setSyncPhase(bool enabled) noexcept { syncPhase = enabled; }
    bool isSyncPhase() const noexcept { return syncPhase; }

    void setDetectedBpm(double bpm) noexcept;
    double getDetectedBpm() const noexcept { return detectedBpm; }

    TempoTapStats stats(double nowMs) const noexcept;
    static double monotonicMs() noexcept;

private:
    double clampBpm(double bpm) const noexcept;

    double minBpmValue;
    double maxBpmValue;
    double detectedBpm;
    double lastTapMs { -1.0 };
    int totalTaps { 0 };
    std::vector<double> intervals;
    bool applyAuto { true };
    bool muted { false };
    bool syncPhase { false };
};

} // namespace musika::engine
