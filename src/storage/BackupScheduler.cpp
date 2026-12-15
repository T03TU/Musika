// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#include "BackupScheduler.h"

namespace musika::storage
{

void BackupScheduler::configure(AutosaveMode mode)
{
    if (mode == currentMode)
        return;

    currentMode = mode;
    if (currentMode == AutosaveMode::never)
        pendingDeferred = false;
    if (armedAt)
        deadline = *armedAt + autosaveInterval(currentMode);
}

void BackupScheduler::arm(TimePoint now)
{
    armedAt = now;
    deadline = now + autosaveInterval(currentMode);
}

BackupDecision BackupScheduler::tick(TimePoint now, bool playing, bool dirtySinceBackup)
{
    if (!deadline)
    {
        arm(now);
        return BackupDecision::none;
    }

    // Safety net: a deferred backup whose transport-stop edge was missed is flushed once stopped.
    if (pendingDeferred && !playing)
    {
        pendingDeferred = false;
        if (dirtySinceBackup)
        {
            arm(now);
            return BackupDecision::writeBackup;
        }
    }

    if (now < *deadline)
        return BackupDecision::none;

    arm(now);
    switch (currentMode)
    {
        case AutosaveMode::never:
            return BackupDecision::remind;
        case AutosaveMode::frequently:
            return dirtySinceBackup ? BackupDecision::writeBackup : BackupDecision::none;
        case AutosaveMode::rarely:
        case AutosaveMode::occasionally:
        case AutosaveMode::regularly:
            if (!dirtySinceBackup)
                return BackupDecision::none;
            if (playing)
            {
                pendingDeferred = true;
                return BackupDecision::none;
            }
            return BackupDecision::writeBackup;
    }
    return BackupDecision::none;
}

BackupDecision BackupScheduler::onTransportStop(bool dirtySinceBackup)
{
    if (!pendingDeferred)
        return BackupDecision::none;
    pendingDeferred = false;
    return dirtySinceBackup ? BackupDecision::writeBackup : BackupDecision::none;
}

BackupDecision BackupScheduler::beforeRiskyOperation(bool dirtySinceBackup) const
{
    return currentMode == AutosaveMode::frequently && dirtySinceBackup ? BackupDecision::writeBackup
                                                                       : BackupDecision::none;
}

void BackupScheduler::markBackupWritten(TimePoint now)
{
    pendingDeferred = false;
    arm(now);
}

void BackupScheduler::reset() noexcept
{
    armedAt.reset();
    deadline.reset();
    pendingDeferred = false;
}

} // namespace musika::storage
