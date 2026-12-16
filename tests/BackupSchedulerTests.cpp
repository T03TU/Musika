// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include <catch2/catch_test_macros.hpp>
#include "storage/BackupScheduler.h"

using namespace musika::storage;
using Clock = BackupScheduler::Clock;

namespace
{
Clock::time_point mins(int m)
{
    return Clock::time_point(std::chrono::minutes(m));
}
} // namespace

TEST_CASE("BackupScheduler never mode reminds every 10 minutes and never writes", "[filesettings][storage]")
{
    BackupScheduler sched(AutosaveMode::never);

    CHECK(sched.tick(mins(0), false, true) == BackupDecision::none); // first tick arms
    CHECK(sched.tick(mins(9), false, true) == BackupDecision::none);
    CHECK(sched.tick(mins(10), false, true) == BackupDecision::remind);
    CHECK(sched.tick(mins(19), true, true) == BackupDecision::none);
    CHECK(sched.tick(mins(20), true, true) == BackupDecision::remind);
    CHECK(sched.beforeRiskyOperation(true) == BackupDecision::none);
    CHECK(sched.onTransportStop(true) == BackupDecision::none);
    CHECK_FALSE(sched.hasPendingDeferred());
}

TEST_CASE("BackupScheduler timed modes respect per-mode intervals and clean-project skip", "[filesettings][storage]")
{
    for (const auto [mode, intervalMins] : {
             std::pair { AutosaveMode::rarely, 15 },
             std::pair { AutosaveMode::occasionally, 10 },
             std::pair { AutosaveMode::regularly, 5 } })
    {
        BackupScheduler sched(mode);
        CHECK(sched.tick(mins(0), false, true) == BackupDecision::none);
        CHECK(sched.tick(mins(intervalMins - 1), false, true) == BackupDecision::none);
        // Clean project skips write and restarts interval
        CHECK(sched.tick(mins(intervalMins), false, false) == BackupDecision::none);
        CHECK(sched.tick(mins(intervalMins * 2 - 1), false, true) == BackupDecision::none);
        CHECK(sched.tick(mins(intervalMins * 2), false, true) == BackupDecision::writeBackup);
        CHECK(sched.beforeRiskyOperation(true) == BackupDecision::none);
    }
}

TEST_CASE("BackupScheduler defers while playing and flushes on transport stop", "[filesettings][storage]")
{
    BackupScheduler sched(AutosaveMode::occasionally);
    CHECK(sched.tick(mins(0), true, true) == BackupDecision::none);

    // Timer expires while playing -> deferred
    CHECK(sched.tick(mins(10), true, true) == BackupDecision::none);
    CHECK(sched.hasPendingDeferred());

    // Transport stop flushes deferred backup
    CHECK(sched.onTransportStop(true) == BackupDecision::writeBackup);
    CHECK_FALSE(sched.hasPendingDeferred());
    CHECK(sched.onTransportStop(true) == BackupDecision::none);
}

TEST_CASE("BackupScheduler frequently writes during playback and before risky operations", "[filesettings][storage]")
{
    BackupScheduler sched(AutosaveMode::frequently);
    CHECK(sched.tick(mins(0), true, true) == BackupDecision::none);
    CHECK(sched.tick(mins(5), true, true) == BackupDecision::writeBackup);
    CHECK_FALSE(sched.hasPendingDeferred());

    CHECK(sched.beforeRiskyOperation(false) == BackupDecision::none);
    CHECK(sched.beforeRiskyOperation(true) == BackupDecision::writeBackup);

    // Manual save resets timer
    sched.markBackupWritten(mins(6));
    CHECK(sched.tick(mins(10), false, true) == BackupDecision::none);
    CHECK(sched.tick(mins(11), false, true) == BackupDecision::writeBackup);
}

TEST_CASE("BackupScheduler mode change adjusts armed deadline and clears defer on never", "[filesettings][storage]")
{
    BackupScheduler sched(AutosaveMode::rarely);
    sched.tick(mins(0), true, true);
    sched.tick(mins(15), true, true);
    REQUIRE(sched.hasPendingDeferred());

    sched.configure(AutosaveMode::never);
    CHECK_FALSE(sched.hasPendingDeferred());

    sched.configure(AutosaveMode::regularly);
    // Armed at mins(15) + 5 min = mins(20)
    CHECK(sched.tick(mins(19), false, true) == BackupDecision::none);
    CHECK(sched.tick(mins(20), false, true) == BackupDecision::writeBackup);
}
