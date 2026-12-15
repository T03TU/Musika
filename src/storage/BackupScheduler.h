// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "FileSettings.h"
#include <chrono>
#include <optional>

namespace musika::storage
{

enum class BackupDecision
{
    none,
    remind,
    writeBackup
};

/**
 * Pure autosave state machine. No timers or threads: the caller supplies the current
 * steady_clock time on every tick (message-thread timer) so tests can use a fake clock.
 *
 * Behaviour:
 *  - never:                          interval expiry → remind (every 10 min); never writes.
 *  - rarely/occasionally/regularly:  expiry while stopped → writeBackup if dirty;
 *                                    expiry while playing and dirty → defer, writeBackup on transport stop.
 *  - frequently:                     expiry → writeBackup if dirty (even while playing);
 *                                    beforeRiskyOperation → writeBackup if dirty.
 *  Not dirty on expiry → none, but the interval restarts.
 *  The first tick only arms the timer (nothing fires at startup).
 */
class BackupScheduler
{
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    BackupScheduler() = default;
    explicit BackupScheduler(AutosaveMode initialMode) : currentMode(initialMode) {}

    /** Changes mode. An armed timer is re-armed as armedAt + newInterval; switching to never drops a deferred backup. */
    void configure(AutosaveMode mode);
    AutosaveMode mode() const noexcept { return currentMode; }

    BackupDecision tick(TimePoint now, bool playing, bool dirtySinceBackup);

    /** Flushes a deferred backup (non-frequently timed modes). */
    BackupDecision onTransportStop(bool dirtySinceBackup);

    /** Only frequently → writeBackup when dirty. */
    BackupDecision beforeRiskyOperation(bool dirtySinceBackup) const;

    /** Restarts the interval and clears any deferred backup. Also call after a manual save. */
    void markBackupWritten(TimePoint now);

    bool hasPendingDeferred() const noexcept { return pendingDeferred; }
    bool isArmed() const noexcept { return deadline.has_value(); }
    std::optional<TimePoint> nextDeadline() const noexcept { return deadline; }

    /** Forgets the timer so the next tick re-arms (e.g. after opening another project). */
    void reset() noexcept;

private:
    void arm(TimePoint now);

    AutosaveMode currentMode { AutosaveMode::occasionally };
    std::optional<TimePoint> armedAt;
    std::optional<TimePoint> deadline;
    bool pendingDeferred { false };
};

} // namespace musika::storage
