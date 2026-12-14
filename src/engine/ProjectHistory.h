// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 MusikaAudio

#pragma once

#include "Project.h"
#include <cstdint>
#include <deque>
#include <vector>

namespace musika::engine
{
class ProjectHistory
{
public:
    struct HistorySummary
    {
        std::uint64_t id {};
        juce::String label;
        juce::Time timestamp;
        bool isCurrent {};
        bool isRedo {};
    };

    void reset(const Project& project, juce::String label = "Last reset")
    {
        previous.clear();
        next.clear();
        current = { project, ++revision, std::move(label), juce::Time::getCurrentTime() };
        markSaved();
    }

    bool commit(const Project& project, juce::String label = "Edit")
    {
        if (project == current.project)
            return false;
        previous.push_back(std::move(current));
        if (previous.size() > maxUndo)
            previous.pop_front();
        next.clear();
        current = { project, ++revision, std::move(label), juce::Time::getCurrentTime() };
        return true;
    }

    bool canUndo(bool redo = false) const noexcept { return !(redo ? next : previous).empty(); }

    bool restore(Project& project, bool redo)
    {
        auto& from = redo ? next : previous;
        auto& to = redo ? previous : next;
        if (from.empty())
            return false;
        to.push_back(std::move(current));
        current = std::move(from.back());
        from.pop_back();
        project = current.project;
        return true;
    }

    int stepsToRevision(std::uint64_t targetId) const noexcept
    {
        if (targetId == 0 || targetId == current.id)
            return 0;
        for (std::size_t i = 0; i < previous.size(); ++i)
            if (previous[i].id == targetId)
                return -static_cast<int>(previous.size() - i);
        for (std::size_t i = 0; i < next.size(); ++i)
            if (next[i].id == targetId)
                return static_cast<int>(next.size() - i);
        return 0;
    }

    std::vector<HistorySummary> summaries() const
    {
        std::vector<HistorySummary> result;
        result.reserve(previous.size() + 1 + next.size());
        for (const auto& entry : previous)
            result.push_back({ entry.id, entry.label, entry.timestamp, false, false });
        result.push_back({ current.id, current.label, current.timestamp, true, false });
        for (auto it = next.rbegin(); it != next.rend(); ++it)
            result.push_back({ it->id, it->label, it->timestamp, false, true });
        return result;
    }

    bool hasUncommittedChanges(const Project& project) const { return current.project != project; }
    bool dirty(const Project& project) const { return current.id != saved || hasUncommittedChanges(project); }
    std::uint64_t currentRevision() const noexcept { return current.id; }
    void markSaved() noexcept { saved = current.id; }

private:
    struct Entry
    {
        Project project;
        std::uint64_t id {};
        juce::String label;
        juce::Time timestamp;
    };
    static constexpr std::size_t maxUndo = 64;
    Entry current;
    std::deque<Entry> previous, next;
    std::uint64_t revision {}, saved {};
};
}
